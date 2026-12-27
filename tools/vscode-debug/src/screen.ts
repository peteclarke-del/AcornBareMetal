import { Client, CtlError, LinkError, explain, fields } from "./client.js";

export interface ScreenFrame {
  png: Buffer;
  width: number;
  height: number;
  /** How long the capture took, in ms. */
  tookMs: number;
}

export interface ScreenFeedOptions {
  /** Opens a connection of its own, so a capture never queues behind a debug command. */
  connect: () => Promise<Client>;
  onFrame: (frame: ScreenFrame) => void;
  /** Progress and problems for the panel's status line. */
  onStatus: (text: string) => void;
  intervalMs: number;
}

const sleep = (ms: number): Promise<void> => new Promise((r) => setTimeout(r, ms));

/**
 * Captures the emulated screen at a modest rate. The next capture waits for
 * the previous picture to be delivered plus the interval, so a slow link
 * lowers the rate instead of queueing work on the Pi. A paused machine whose
 * field count has not moved is not captured again.
 */
export class ScreenFeed {
  private client: Client | undefined;
  private stopped = true;
  private intervalMs: number;
  private shownFields: string | undefined;

  constructor(private readonly options: ScreenFeedOptions) {
    this.intervalMs = options.intervalMs;
  }

  setInterval(ms: number): void {
    this.intervalMs = ms;
  }

  /** Forget the last picture so the next pass captures even when paused. */
  refresh(): void {
    this.shownFields = undefined;
  }

  start(): void {
    if (this.stopped) {
      this.stopped = false;
      void this.loop();
    }
  }

  stop(): void {
    this.stopped = true;
    this.client?.close();
    this.client = undefined;
  }

  private async loop(): Promise<void> {
    while (!this.stopped) {
      let wait = this.intervalMs;
      try {
        wait = (await this.once()) ?? this.intervalMs;
      } catch (error) {
        wait = this.problem(error);
      }
      await sleep(wait);
    }
  }

  /** One pass; returns the wait before the next, or undefined for the normal one. */
  private async once(): Promise<number | undefined> {
    this.client ??= await this.options.connect();
    const status = fields(await this.client.command("status"));
    if (status.state === "paused" && status.fields === this.shownFields) {
      return Math.max(this.intervalMs, 250);
    }
    const started = Date.now();
    const { data, info } = await this.client.payloadInfo("screen shot frame png");
    if (this.stopped) {
      return undefined;
    }
    this.shownFields = status.fields;
    this.options.onFrame({
      png: data,
      width: parseInt(info.w ?? "0", 10),
      height: parseInt(info.h ?? "0", 10),
      tookMs: Date.now() - started,
    });
    this.options.onStatus("");
    return undefined;
  }

  private problem(error: unknown): number {
    if (error instanceof CtlError && error.code === 6) {
      // Another capture is held, or the menu is open: try again soon.
      this.options.onStatus(`${explain(error)} Waiting.`);
      return 500;
    }
    if (error instanceof LinkError && error.kind === "auth") {
      // Retrying a wrong password would lock this address out of the Pi.
      this.options.onStatus(`${error.message}. The view is stopped: close and open it again to retry.`);
      this.stopped = true;
      return 0;
    }
    if (error instanceof CtlError) {
      this.options.onStatus(explain(error));
      this.stopped = true;
      return 0;
    }
    this.client?.close();
    this.client = undefined;
    this.options.onStatus(error instanceof LinkError ? `${error.message}. Retrying.` : String(error));
    return 2000;
  }
}

/** The characters on the screen, one line per row, over a short connection. */
export async function screenText(connect: () => Promise<Client>): Promise<string> {
  const client = await connect();
  try {
    return (await client.payload("screen text")).toString("latin1");
  } finally {
    client.close();
  }
}
