import { ChildProcess, spawn } from "node:child_process";
import * as fs from "node:fs";
import * as net from "node:net";
import * as os from "node:os";
import * as path from "node:path";
import { PassThrough } from "node:stream";

import { DebugProtocol } from "@vscode/debugprotocol";

import { AcornSession } from "../src/adapter.js";

export const SERVER = path.resolve(__dirname, "../../../../build/ctl-host-server");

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

  async start(password: string): Promise<void> {
    this.port = await freePort();
    this.root = fs.mkdtempSync(path.join(os.tmpdir(), "acorn-ctl-"));
    this.proc = spawn(
      SERVER,
      [String(this.port), this.root, "--password", password],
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
