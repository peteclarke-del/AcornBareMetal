import { Client, CtlError, fields } from "./client.js";
import { quote } from "./deploy.js";

const sleep = (ms: number): Promise<void> => new Promise((r) => setTimeout(r, ms));

async function resume(client: Client): Promise<void> {
  await client.command("resume").catch((e) => {
    if (!(e instanceof CtlError) || e.code !== 5) {
      throw e;
    }
  });
}

async function pauseNow(client: Client): Promise<boolean> {
  await client.command("pause");
  return (await client.command("wait 500")).includes("state=paused");
}

/**
 * Stop the machine at BASIC's input prompt, leaving it paused, or return
 * false. The prompt is the MOS keyboard poll: five stops 30 ms apart, all at
 * or above &C000 and within &800 bytes of each other. A program that is still
 * running gets one ESC after a second.
 */
export async function stopAtPrompt(client: Client, timeoutMs = 3000): Promise<boolean> {
  const start = Date.now();
  let escaped = false;
  while (Date.now() - start < timeoutMs) {
    const pcs: number[] = [];
    for (let i = 0; i < 5 && (await pauseNow(client)); i++) {
      pcs.push(parseInt((await client.command("regs")).split(" ")[0], 16));
      if (i < 4) {
        await resume(client);
        await sleep(30);
      }
    }
    if (pcs.length === 5 && Math.min(...pcs) >= 0xc000 && Math.max(...pcs) - Math.min(...pcs) < 0x800) {
      return true;
    }
    await resume(client);
    if (!escaped && Date.now() - start > 1000) {
      escaped = true;
      await client.command("key escape 1");
      await sleep(150);
      await client.command("key escape 0");
      await sleep(300);
    } else {
      await sleep(50);
    }
  }
  return false;
}

/**
 * True when BASIC's pointers describe a program: PAGE is above the OS
 * workspace, the first line marker at PAGE is the end of program and TOP
 * follows a program ending in &0D &FF. A game waiting in the same keyboard
 * poll fails this.
 */
async function holdsProgram(client: Client): Promise<boolean> {
  const info = fields(await client.command("basic info"));
  const page = parseInt(info.page, 16);
  const top = parseInt(info.top, 16);
  if (!(page >= 0x400 && top >= page + 2)) {
    return false;
  }
  const at = async (a: number, n: number): Promise<string> =>
    (await client.command(`peek ${a.toString(16)} ${n}`)).trim().toUpperCase();
  return (await at(page, 1)) === "0D" && (await at(top - 2, 2)) === "0DFF";
}

/** Load a listing into BASIC; a running machine is stopped at the prompt for it. */
export async function putBasic(
  client: Client,
  listing: Buffer,
  run: boolean,
): Promise<Record<string, string>> {
  const wasPaused = fields(await client.command("status")).state === "paused";
  if (!wasPaused && !(await stopAtPrompt(client))) {
    throw new CtlError(14, "BASIC is not at its prompt");
  }
  try {
    if (!wasPaused && !(await holdsProgram(client).catch(() => false))) {
      throw new CtlError(14, "BASIC is not at its prompt");
    }
    const reply = await client.upload(`basic put ${listing.length}${run ? " run" : ""}`, listing);
    if (!reply.startsWith("ok")) {
      throw new CtlError(1, reply);
    }
    return fields(reply);
  } finally {
    if (!wasPaused) {
      await resume(client);
    }
  }
}

/** Type a listing in line by line at the keyboard's pace. */
export async function sendBasic(client: Client, listing: string, run: boolean): Promise<void> {
  const lines = listing.split(/\r?\n/).filter((l, i, all) => l !== "" || i < all.length - 1);
  if (run) {
    lines.push("RUN");
  }
  for (const line of lines) {
    for (;;) {
      try {
        await client.command(`basic line ${quote(line)}`);
        break;
      } catch (e) {
        if (!(e instanceof CtlError) || e.code !== 6) {
          throw e;
        }
        await sleep(20);
      }
    }
  }
}

/** Type RUN at BASIC's prompt. */
export async function runProgram(client: Client): Promise<void> {
  await client.command("basic run");
}

/** Type NEW at BASIC's prompt. */
export async function newProgram(client: Client): Promise<void> {
  await client.command("basic new");
}

/** Press and release ESCAPE, which stops a running BASIC program. */
export async function stopProgram(client: Client): Promise<void> {
  await client.command("key escape 1");
  await sleep(100);
  await client.command("key escape 0");
}
