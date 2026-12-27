import { Client } from "./client.js";

/**
 * One connection kept for the short requests (status polls, machine actions,
 * BASIC commands). The Pi serves only a few clients, so these share a link
 * instead of logging in each time. A request that fails because the link
 * dropped finds a new one on the next call.
 */
export class SharedLink {
  private current: Promise<Client> | undefined;

  constructor(private readonly connect: () => Promise<Client>) {}

  /** The shared connection; callers must not close it. */
  get(): Promise<Client> {
    if (this.current === undefined) {
      const attempt = this.connect().then((client) => {
        client.on("close", () => {
          if (this.current === attempt) {
            this.current = undefined;
          }
        });
        return client;
      });
      this.current = attempt;
      attempt.catch(() => {
        if (this.current === attempt) {
          this.current = undefined;
        }
      });
    }
    return this.current;
  }

  /** Run `work` on the shared connection, after earlier work has finished. */
  use<T>(work: (client: Client) => Promise<T>): Promise<T> {
    const run = this.turn.then(async () => work(await this.get()));
    this.turn = run.then(
      () => undefined,
      () => undefined,
    );
    return run;
  }

  private turn: Promise<void> = Promise.resolve();

  /** Close the connection, for a target change or shutdown. */
  async drop(): Promise<void> {
    const pending = this.current;
    this.current = undefined;
    (await pending?.catch(() => undefined))?.close();
  }
}
