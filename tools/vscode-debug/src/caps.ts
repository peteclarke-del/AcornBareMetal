import { fields } from "./client.js";

/** What the target says it can do, from the `hello` reply. */
export class Capabilities {
  constructor(
    readonly tokens: ReadonlySet<string>,
    readonly proto: number,
    readonly build: string,
  ) {}

  static parse(hello: string): Capabilities {
    const f = fields(hello);
    const tokens = new Set((f.caps ?? "").split(",").filter((t) => t !== ""));
    return new Capabilities(tokens, parseInt(f.proto ?? "0", 10) || 0, f.build ?? "");
  }

  has(token: string): boolean {
    return this.tokens.has(token);
  }

  /** Empty when `token` is present, else a message naming what is missing. */
  missing(token: string, feature: string): string {
    if (this.has(token)) {
      return "";
    }
    const have = [...this.tokens].join(",") || "none reported";
    return `This target has no ${feature} (it reports caps=${have}).`;
  }
}
