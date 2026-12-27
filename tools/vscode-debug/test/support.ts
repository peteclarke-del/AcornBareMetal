import { ChildProcess, spawn } from "node:child_process";
import * as fs from "node:fs";
import * as net from "node:net";
import * as os from "node:os";
import * as path from "node:path";
import { PassThrough } from "node:stream";

import { DebugProtocol } from "@vscode/debugprotocol";

import { AcornSession } from "../src/adapter.js";

export const SERVER = path.resolve(__dirname, "../../../../build/ctl-host-server");

const REPO = path.resolve(__dirname, "../../../..");

/** A private ROM or media image from the asset index, or undefined when it is absent. */
export function asset(name: string): string | undefined {
  try {
    const index = JSON.parse(fs.readFileSync(path.join(REPO, "build/asset-index.json"), "utf8"));
    const file = path.join(REPO, index.assets?.[name]?.path ?? "/nonexistent");
    return fs.existsSync(file) ? file : undefined;
  } catch {
    return undefined;
  }
}

export function freePort(): Promise<number> {
  return new Promise((resolve) => {
    const s = net.createServer();
    s.listen(0, "127.0.0.1", () => {
      const port = (s.address() as net.AddressInfo).port;
      s.close(() => resolve(port));
    });
  });
}

async function waitListening(port: number): Promise<void> {
  for (let i = 0; i < 100; i++) {
    const ok = await new Promise<boolean>((resolve) => {
      const s = net.createConnection({ host: "127.0.0.1", port });
      s.once("connect", () => (s.destroy(), resolve(true)));
      s.once("error", () => resolve(false));
    });
    if (ok) {
      return;
    }
    await new Promise((r) => setTimeout(r, 50));
  }
  throw new Error("server did not start");
}

/** The host control server on a free port, with a scratch card folder. */
export class HostServer {
  proc!: ChildProcess;
  port = 0;
  root = "";

  async start(password: string, extra: string[] = []): Promise<void> {
    this.port = await freePort();
    this.root = fs.mkdtempSync(path.join(os.tmpdir(), "acorn-ctl-"));
    this.proc = spawn(
      SERVER,
      [String(this.port), this.root, "--password", password, ...extra],
      { stdio: "ignore" },
    );
    await waitListening(this.port);
  }

  stop(): void {
    this.proc.kill();
    fs.rmSync(this.root, { recursive: true, force: true });
  }
}

type Message = DebugProtocol.ProtocolMessage;

/** A DAP client talking to an `AcornSession` over in-process streams. */
export class DapClient {
  private readonly toSession = new PassThrough();
  private readonly fromSession = new PassThrough();
  private seq = 1;
  private buf = Buffer.alloc(0);
  private readonly waiting = new Map<
    number,
    (r: DebugProtocol.Response) => void
  >();
  readonly events: DebugProtocol.Event[] = [];
  private eventWaiters: (() => void)[] = [];

  constructor(session: AcornSession) {
    session.start(this.toSession, this.fromSession);
    this.fromSession.on("data", (chunk: Buffer) => {
      this.buf = Buffer.concat([this.buf, chunk]);
      this.pump();
    });
  }

  private pump(): void {
    for (;;) {
      const head = this.buf.indexOf("\r\n\r\n");
      if (head < 0) {
        return;
      }
      const length = parseInt(/Content-Length: (\d+)/.exec(this.buf.toString("utf8", 0, head))![1], 10);
      if (this.buf.length < head + 4 + length) {
        return;
      }
      const body = this.buf.subarray(head + 4, head + 4 + length).toString("utf8");
      this.buf = this.buf.subarray(head + 4 + length);
      const message = JSON.parse(body) as Message;
      if (message.type === "response") {
        const r = message as DebugProtocol.Response;
        this.waiting.get(r.request_seq)?.(r);
        this.waiting.delete(r.request_seq);
      } else {
        this.events.push(message as DebugProtocol.Event);
        this.eventWaiters.splice(0).forEach((w) => w());
      }
    }
  }

  /** Send a request and return the successful response body. */
  async request<T = any>(command: string, args?: unknown): Promise<T> {
    const seq = this.seq++;
    const reply = new Promise<DebugProtocol.Response>((resolve) =>
      this.waiting.set(seq, resolve),
    );
    const text = JSON.stringify({ seq, type: "request", command, arguments: args });
    this.toSession.write(`Content-Length: ${Buffer.byteLength(text)}\r\n\r\n${text}`);
    const response = await reply;
    if (!response.success) {
      throw new Error(`${command}: ${response.message}`);
    }
    return response.body as T;
  }

  /** The next event named `name` that has not been taken yet. */
  async event<T = any>(name: string, timeoutMs = 5000): Promise<T> {
    const deadline = Date.now() + timeoutMs;
    for (;;) {
      const at = this.events.findIndex((e) => e.event === name);
      if (at >= 0) {
        return this.events.splice(at, 1)[0].body as T;
      }
      if (Date.now() > deadline) {
        throw new Error(`no ${name} event`);
      }
      await new Promise<void>((resolve) => {
        this.eventWaiters.push(resolve);
        setTimeout(resolve, 50);
      });
    }
  }
}

/**
 * A TCP proxy in front of the host server that injects link faults: silence,
 * resets, a dropped tail, delay, and `err 6 busy` for chosen commands.
 */
export class FaultProxy {
  port = 0;
  silent = false;
  delayMs = 0;
  /** Answer lines matching this with `err 6 busy` instead of forwarding. */
  busy: RegExp | undefined;
  private server!: net.Server;
  private readonly pairs = new Set<net.Socket>();

  async start(target: number): Promise<void> {
    this.server = net.createServer((client) => {
      const up = net.createConnection({ host: "127.0.0.1", port: target });
      this.pairs.add(client);
      this.pairs.add(up);
      const drop = (): void => {
        client.destroy();
        up.destroy();
      };
      client.on("error", drop);
      up.on("error", drop);
      client.on("close", () => up.destroy());
      up.on("close", () => client.destroy());
      let pending = "";
      client.on("data", (chunk) => {
        if (this.silent) {
          return;
        }
        if (!this.busy) {
          this.relay(up, chunk);
          return;
        }
        pending += chunk.toString("latin1");
        for (let eol = pending.indexOf("\n"); eol >= 0; eol = pending.indexOf("\n")) {
          const line = pending.slice(0, eol + 1);
          pending = pending.slice(eol + 1);
          if (this.busy.test(line)) {
            client.write("err 6 busy\n");
          } else {
            this.relay(up, Buffer.from(line, "latin1"));
          }
        }
      });
      up.on("data", (chunk) => {
        if (!this.silent) {
          this.relay(client, chunk);
        }
      });
    });
    await new Promise<void>((resolve) =>
      this.server.listen(0, "127.0.0.1", () => resolve()),
    );
    this.port = (this.server.address() as net.AddressInfo).port;
  }

  private relay(to: net.Socket, chunk: Buffer): void {
    if (this.delayMs > 0) {
      setTimeout(() => to.write(chunk), this.delayMs);
    } else {
      to.write(chunk);
    }
  }

  /** Reset every open connection. */
  reset(): void {
    for (const s of this.pairs) {
      s.destroy();
    }
    this.pairs.clear();
  }

  /** Stop listening: new connections are refused. */
  async refuse(): Promise<void> {
    this.reset();
    await new Promise<void>((resolve) => this.server.close(() => resolve()));
  }

  stop(): void {
    this.reset();
    this.server.close();
  }
}

/** Program a MODE 0 display and leave the host machine running, so a screen shot has a picture. */
export async function showMode0(client: import("../src/client.js").Client): Promise<void> {
  await client.command("pause");
  for (let i = 0; i < 100 && !(await client.command("status")).includes("state=paused"); i++) {
    await new Promise((r) => setTimeout(r, 50));
  }
  const regs = [127, 80, 98, 0x28, 38, 0, 32, 34, 1, 7];
  for (let reg = 0; reg < regs.length; reg++) {
    await client.command(`poke FE00 ${reg.toString(16).padStart(2, "0")}`);
    await client.command(`poke FE01 ${regs[reg].toString(16).padStart(2, "0")}`);
  }
  await client.command("poke FE20 9C");
  await client.command("resume");
  await new Promise((r) => setTimeout(r, 200));
}

/** Type one line at BASIC's prompt and wait until the machine has taken it. */
export async function enterBasic(client: import("../src/client.js").Client, line: string): Promise<void> {
  await client.command(`basic line ${JSON.stringify(line)}`);
  await client.command("wait idle 10000", 15000);
  await new Promise((r) => setTimeout(r, 500));
}
