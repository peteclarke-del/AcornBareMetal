import { createHmac } from "node:crypto";
import { EventEmitter } from "node:events";
import * as net from "node:net";

export const DEFAULT_PORT = 6500;

/** The Pi answered `err N text`. */
export class CtlError extends Error {
  constructor(
    readonly code: number,
    readonly text: string,
  ) {
    super(`err ${code} ${text}`.trim());
  }
}

/** The tail of the login queue for each target. */
const gates = new Map<string, Promise<unknown>>();

export type LinkKind = "refused" | "timeout" | "reset" | "closed" | "auth";

/** The link to the target failed; `kind` says how. */
export class LinkError extends Error {
  constructor(
    readonly kind: LinkKind,
    message: string,
  ) {
    super(message);
  }
}

export interface ClientOptions {
  /** Give up connecting after this long. */
  connectTimeoutMs?: number;
  /** Give up on a reply after this long; the link is then dropped. */
  commandTimeoutMs?: number;
  /** Send `ping` after this much silence on an idle link; 0 turns it off. */
  pingMs?: number;
}

/** What a failure means to a person, in a sentence. */
export function explain(error: unknown): string {
  if (error instanceof CtlError && error.code === 6 && /^(busy)?$/.test(error.text)) {
    return "The machine is busy, most likely with its menu open. Close it with Acorn: Close menu, or press F11 on the Pi.";
  }
  return error instanceof Error ? error.message : String(error);
}

/** Run a read-only request again a few times while the target answers busy. */
export async function retryBusy<T>(
  run: () => Promise<T>,
  tries = 3,
  delayMs = 250,
): Promise<T> {
  for (let n = 1; ; n++) {
    try {
      return await run();
    } catch (error) {
      if (!(error instanceof CtlError) || error.code !== 6 || n >= tries) {
        throw error;
      }
      await new Promise((resolve) => setTimeout(resolve, delayMs));
    }
  }
}

/** A `data N ...` reply: the body and the `key=value` words after the size. */
export interface DataReply {
  data: Buffer;
  info: Record<string, string>;
}

interface Pending {
  timer?: NodeJS.Timeout;
  wantData: boolean;
  info?: Record<string, string>;
  resolve: (value: string | DataReply) => void;
  reject: (error: Error) => void;
}

/** `key=value` words of a reply such as `ok model=modelb state=paused`. */
export function fields(reply: string): Record<string, string> {
  const out: Record<string, string> = {};
  for (const word of reply.split(" ")) {
    const at = word.indexOf("=");
    if (at > 0) {
      out[word.slice(0, at)] = word.slice(at + 1);
    }
  }
  return out;
}

/**
 * A connection to the control port. Commands are sent at once and answered in
 * order. Lines starting `! ` are events, sent only after `events on`; they
 * arrive as "event" and never answer a command. A dropped connection ends the
 * session: "close" fires and every waiting command is rejected.
 */
export class Client extends EventEmitter {
  private buf = Buffer.alloc(0);
  private queue: Pending[] = [];
  private body: { size: number; pending: Pending } | undefined;
  private closed = false;
  private pingTimer: NodeJS.Timeout | undefined;
  private readonly commandTimeoutMs: number;
  private readonly pingMs: number;
  readonly where: string;

  private constructor(
    private readonly socket: net.Socket,
    where: string,
    options: ClientOptions,
  ) {
    super();
    this.where = where;
    this.commandTimeoutMs = options.commandTimeoutMs ?? 10000;
    this.pingMs = options.pingMs ?? 10000;
    socket.on("data", (chunk) => {
      this.buf = Buffer.concat([this.buf, chunk]);
      this.pump();
    });
    socket.on("close", () =>
      this.end(new LinkError("closed", `${where} closed the connection`)),
    );
    socket.on("error", (error: NodeJS.ErrnoException) =>
      this.end(
        new LinkError(
          error.code === "ECONNREFUSED" ? "refused" : "reset",
          `${where}: ${error.message}`,
        ),
      ),
    );
    this.armPing();
  }

  /**
   * Connect and log in. Logins to one target run one at a time: the Pi
   * refuses a second connection from an address while another is still
   * unauthenticated.
   */
  static connect(
    host: string,
    port: number = DEFAULT_PORT,
    password?: string,
    options: ClientOptions = {},
  ): Promise<Client> {
    const where = `${host}:${port}`;
    const turn = (gates.get(where) ?? Promise.resolve()).then(() => Client.open(host, port, password, options));
    gates.set(where, turn.catch(() => undefined));
    return turn;
  }

  private static open(
    host: string,
    port: number,
    password: string | undefined,
    options: ClientOptions,
  ): Promise<Client> {
    const where = `${host}:${port}`;
    return new Promise((resolve, reject) => {
      const socket = net.createConnection({ host, port });
      socket.setNoDelay(true);
      const fail = (error: Error): void => {
        clearTimeout(timer);
        socket.destroy();
        reject(error);
      };
      const timer = setTimeout(
        () => fail(new LinkError("timeout", `no answer from ${where}`)),
        options.connectTimeoutMs ?? 5000,
      );
      socket.once("error", (error: NodeJS.ErrnoException) =>
        fail(
          new LinkError(
            error.code === "ECONNREFUSED" ? "refused" : "reset",
            error.code === "ECONNREFUSED"
              ? `${where} refused the connection: is the emulator running?`
              : `${where}: ${error.message}`,
          ),
        ),
      );
      socket.once("connect", async () => {
        clearTimeout(timer);
        socket.removeAllListeners("error");
        const client = new Client(socket, where, options);
        try {
          await client.login(password);
          resolve(client);
        } catch (error) {
          client.close();
          reject(error);
        }
      });
    });
  }

  private armPing(): void {
    clearTimeout(this.pingTimer);
    if (this.pingMs <= 0 || this.closed) {
      return;
    }
    this.pingTimer = setTimeout(() => {
      if (this.queue.length === 0 && !this.body) {
        this.command("ping").catch(() => undefined);
      }
      this.armPing();
    }, this.pingMs);
    this.pingTimer.unref();
  }

  private end(error: Error): void {
    if (this.closed) {
      return;
    }
    this.closed = true;
    clearTimeout(this.pingTimer);
    for (const pending of this.queue.splice(0)) {
      clearTimeout(pending.timer);
      pending.reject(error);
    }
    if (this.body) {
      clearTimeout(this.body.pending.timer);
      this.body.pending.reject(error);
    }
    this.body = undefined;
    this.emit("close", error);
  }

  private pump(): void {
    for (;;) {
      if (this.body) {
        const { size, pending } = this.body;
        if (this.buf.length < size + 1) {
          return;
        }
        const data = this.buf.subarray(0, size);
        this.buf = this.buf.subarray(size + 1);
        this.body = undefined;
        clearTimeout(pending.timer);
        pending.resolve({ data: Buffer.from(data), info: pending.info ?? {} });
        continue;
      }
      const eol = this.buf.indexOf(0x0a);
      if (eol < 0) {
        return;
      }
      const line = this.buf.subarray(0, eol).toString("latin1");
      this.buf = this.buf.subarray(eol + 1);
      if (line.startsWith("! ")) {
        this.emit("event", line);
        continue;
      }
      this.reply(line);
    }
  }

  private reply(line: string): void {
    const pending = this.queue.shift();
    if (!pending) {
      return;
    }
    if (!line.startsWith("err ") && pending.wantData && /^data \d+( .*)?$/.test(line)) {
      // The body follows; the timer keeps running until it is complete.
    } else {
      clearTimeout(pending.timer);
    }
    if (line.startsWith("err ")) {
      const rest = line.slice(4);
      const space = rest.indexOf(" ");
      const code = parseInt(space < 0 ? rest : rest.slice(0, space), 10);
      pending.reject(new CtlError(code, space < 0 ? "" : rest.slice(space + 1)));
    } else if (pending.wantData) {
      const match = /^data (\d+)( .*)?$/.exec(line);
      if (match) {
        pending.info = fields(match[2] ?? "");
        this.body = { size: parseInt(match[1], 10), pending };
      } else {
        pending.reject(new Error(`expected data, got ${line}`));
      }
    } else {
      pending.resolve(line);
    }
  }

  private send(
    line: string,
    wantData: boolean,
    timeoutMs = this.commandTimeoutMs,
  ): Promise<string | DataReply> {
    if (this.closed) {
      return Promise.reject(new LinkError("closed", `${this.where} is not connected`));
    }
    if (line.includes("\n")) {
      return Promise.reject(new Error("a command is one line"));
    }
    return new Promise((resolve, reject) => {
      this.queue.push({ wantData, resolve, reject, timer: this.watch(line, timeoutMs) });
      this.socket.write(Buffer.from(line + "\n", "latin1"));
    });
  }

  /** A reply that never comes leaves the queue out of step: drop the link. */
  private watch(line: string, timeoutMs: number): NodeJS.Timeout | undefined {
    if (timeoutMs <= 0) {
      return undefined;
    }
    return setTimeout(() => {
      const word = line.split(" ")[0];
      this.end(new LinkError("timeout", `${this.where} did not answer "${word}" in ${timeoutMs} ms`));
      this.socket.destroy();
    }, timeoutMs);
  }

  /** Send a command and return its one-line reply. */
  async command(line: string, timeoutMs?: number): Promise<string> {
    return (await this.send(line, false, timeoutMs)) as string;
  }

  /** Send a command whose reply is `data N`, N bytes and a newline. */
  async payload(line: string, timeoutMs?: number): Promise<Buffer> {
    return (await this.payloadInfo(line, timeoutMs)).data;
  }

  /** As `payload`, with the words after the size, such as `w=640 h=512`. */
  async payloadInfo(line: string, timeoutMs?: number): Promise<DataReply> {
    return (await this.send(line, true, timeoutMs)) as DataReply;
  }

  /** Send `line`, then raw bytes, and return the reply to the whole. */
  async upload(line: string, data: Buffer, timeoutMs?: number): Promise<string> {
    const first = await this.command(line, timeoutMs);
    if (first !== "ok go") {
      return first;
    }
    const done = new Promise<string>((resolve, reject) => {
      this.queue.push({
        wantData: false,
        resolve: (v) => resolve(v as string),
        reject,
        timer: this.watch(line, timeoutMs ?? this.commandTimeoutMs + data.length / 20),
      });
    });
    this.socket.write(data);
    return done;
  }

  /**
   * Log in when the server asks for a password. A target that closes the
   * connection here is refusing this address, which it does for a minute
   * after repeated wrong passwords.
   */
  async login(password: string | undefined): Promise<void> {
    let nonce: string | undefined;
    try {
      nonce = fields(await this.command("hello")).nonce;
    } catch (error) {
      if (error instanceof LinkError && error.kind === "closed") {
        throw new LinkError(
          "closed",
          `${this.where} closed the connection at once: the address may be locked out after wrong passwords (it lifts after a minute), or the control port is off`,
        );
      }
      throw error;
    }
    if (nonce === undefined) {
      return;
    }
    if (password === undefined) {
      throw new LinkError(
        "auth",
        `${this.where} needs a password: set a password file or the ACORN_PASSWORD variable`,
      );
    }
    const mac = createHmac("sha256", password).update(nonce).digest("hex");
    try {
      await this.command(`auth ${mac}`);
    } catch (error) {
      if (error instanceof CtlError && error.code === 11) {
        throw new LinkError("auth", `wrong password for ${this.where}`);
      }
      throw error;
    }
  }

  /** Say quit first, so the Pi frees the connection slot at once. */
  close(): void {
    this.socket.end("quit\n");
    setTimeout(() => this.socket.destroy(), 500).unref();
  }
}
