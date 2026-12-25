import * as fs from "node:fs";
import * as path from "node:path";
import { crc32 } from "node:zlib";

import { Client, CtlError, fields } from "./client.js";

/** What a `launch` puts on the card and how it starts the machine. */
export interface DeployArguments {
  /** A disc image on this computer, mounted in `drive`. */
  disc?: string;
  /** Other files to send, each to a card path. */
  files?: { local: string; card: string }[];
  /** Drive for `disc`, 0 or 1. */
  drive?: number;
  /** Boot the disc with SHIFT+BREAK. When false, `reset` decides. */
  boot?: boolean;
  /** Reset used when not booting: "power" (default) or "break". */
  reset?: "power" | "break";
}

/** A card path word that may hold spaces. */
export function quote(word: string): string {
  if (word !== "" && !/[ \t"\\]/.test(word)) {
    return word;
  }
  return `"${word.replace(/\\/g, "\\\\").replace(/"/g, '\\"')}"`;
}

/** Send a file unless the card already holds the same bytes. Returns true
 * when it was sent. */
export async function sendFile(
  client: Client,
  data: Buffer,
  card: string,
): Promise<boolean> {
  const crc = crc32(data).toString(16).toUpperCase().padStart(8, "0");
  try {
    const have = fields(await client.command(`crc ${quote(card)}`));
    if (have.crc?.toUpperCase() === crc && Number(have.size) === data.length) {
      return false;
    }
  } catch (error) {
    if (!(error instanceof CtlError) || error.code !== 7) {
      throw error;
    }
  }
  const dir = path.posix.dirname(card);
  if (dir !== ".") {
    let at = "";
    for (const part of dir.split("/")) {
      at = at === "" ? part : `${at}/${part}`;
      await client.command(`mkdir ${quote(at)}`).catch(() => undefined);
    }
  }
  const reply = await client.upload(
    `put ${quote(card)} ${data.length} ${crc}`,
    data,
  );
  if (!reply.startsWith("ok")) {
    throw new Error(`put ${card}: ${reply}`);
  }
  return true;
}

/** Upload, mount and reset. The machine must be paused: nothing runs until
 * the caller resumes it. */
export async function deploy(
  client: Client,
  args: DeployArguments,
  log: (text: string) => void,
): Promise<void> {
  const drive = args.drive ?? 0;
  for (const file of args.files ?? []) {
    const sent = await sendFile(client, fs.readFileSync(file.local), file.card);
    log(`${sent ? "sent" : "unchanged"} ${file.card}\n`);
  }
  if (args.disc !== undefined) {
    const card = `discs/${path.basename(args.disc)}`;
    await client.command(`disc eject ${drive}`);
    const sent = await sendFile(client, fs.readFileSync(args.disc), card);
    log(`${sent ? "sent" : "unchanged"} ${card}\n`);
    await client.command(`disc insert ${drive} ${quote(card)}`);
  }
  const boot = args.boot ?? args.disc !== undefined;
  const kind = boot ? "shift" : (args.reset ?? "power");
  await client.command(`reset ${kind}`);
}
