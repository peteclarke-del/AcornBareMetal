import { createHmac } from "node:crypto";
import { EventEmitter } from "node:events";
import * as net from "node:net";

export const DEFAULT_PORT = 6500;

/** The Pi answered `err N text`. */
export class CtlError extends Error {
  constructor(
    readonly code: number,
    text: string,
  ) {
    super(`err ${code} ${text}`.trim());
  }
}

interface Pending {
  wantData: boolean;
  resolve: (value: string | Buffer) => void;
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

  private constructor(private readonly socket: net.Socket) {
    super();
    socket.on("data", (chunk) => {
      this.buf = Buffer.concat([this.buf, chunk]);
      this.pump();
    });
    socket.on("close", () => this.end(new Error("connection closed")));
    socket.on("error", (error) => this.end(error));
  }

  static connect(
    host: string,
    port: number = DEFAULT_PORT,
    password?: string,
  ): Promise<Client> {
    return new Promise((resolve, reject) => {
      const socket = net.createConnection({ host, port });
      socket.setNoDelay(true);
      socket.once("error", reject);
      socket.once("connect", async () => {
        socket.off("error", reject);
        const client = new Client(socket);
        try {
          if (password !== undefined) {
            await client.login(password);
          }
          resolve(client);
        } catch (error) {
          client.close();
          reject(error);
        }
      });
    });
  }

  private end(error: Error): void {
    if (this.closed) {
      return;
    }
    this.closed = true;
    for (const pending of this.queue.splice(0)) {
      pending.reject(error);
    }
    this.body?.pending.reject(error);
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
        pending.resolve(Buffer.from(data));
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
    if (line.startsWith("err ")) {
      const rest = line.slice(4);
      const space = rest.indexOf(" ");
      const code = parseInt(space < 0 ? rest : rest.slice(0, space), 10);
      pending.reject(new CtlError(code, space < 0 ? "" : rest.slice(space + 1)));
    } else if (pending.wantData) {
      const match = /^data (\d+)$/.exec(line);
      if (match) {
        this.body = { size: parseInt(match[1], 10), pending };
      } else {
        pending.reject(new Error(`expected data, got ${line}`));
      }
    } else {
      pending.resolve(line);
    }
  }

  private send(line: string, wantData: boolean): Promise<string | Buffer> {
    if (this.closed) {
      return Promise.reject(new Error("connection closed"));
    }
    if (line.includes("\n")) {
      return Promise.reject(new Error("a command is one line"));
    }
    return new Promise((resolve, reject) => {
      this.queue.push({ wantData, resolve, reject });
      this.socket.write(Buffer.from(line + "\n", "latin1"));
    });
  }

  /** Send a command and return its one-line reply. */
  async command(line: string): Promise<string> {
    return (await this.send(line, false)) as string;
  }

  /** Send a command whose reply is `data N`, N bytes and a newline. */
  async payload(line: string): Promise<Buffer> {
    return (await this.send(line, true)) as Buffer;
  }

  /** Send `line`, then raw bytes, and return the reply to the whole. */
  async upload(line: string, data: Buffer): Promise<string> {
    const reply = this.command(line);
    const first = await reply;
    if (first !== "ok go") {
      return first;
    }
    const done = new Promise<string>((resolve, reject) => {
      this.queue.push({
        wantData: false,
        resolve: (v) => resolve(v as string),
        reject,
      });
    });
    this.socket.write(data);
    return done;
  }

  /** Log in when the server asks for a password. */
  async login(password: string): Promise<void> {
    const nonce = fields(await this.command("hello")).nonce;
    if (nonce === undefined) {
      return;
    }
    const mac = createHmac("sha256", password).update(nonce).digest("hex");
    await this.command(`auth ${mac}`);
  }

  /** Say quit first, so the Pi frees the connection slot at once. */
  close(): void {
    this.socket.end("quit\n");
    setTimeout(() => this.socket.destroy(), 500).unref();
  }
}
