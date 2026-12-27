import { Client } from "./client.js";
import { parseLines } from "./disasm.js";
import { Symbols } from "./symbols/index.js";

export interface TraceEntry {
  pc: number;
  a: number;
  x: number;
  y: number;
  s: number;
  p: number;
  rom: number;
  /** The disassembled instruction, when it could be read. */
  text: string;
  /** The nearest label and the offset into it. */
  where: string;
}

const FLAGS = "NV-BDIZC";

/** The processor status as letters, lower case for a clear flag. */
export function flagText(p: number): string {
  return [...FLAGS].map((c, i) => (c === "-" ? "-" : p & (0x80 >> i) ? c : c.toLowerCase())).join("");
}

/** Parse `trace get` lines: `PC A X Y S P ROM` in hex, oldest first. */
export function parseTrace(payload: string): TraceEntry[] {
  return payload
    .split("\n")
    .filter((l) => l.trim() !== "")
    .map((l) => {
      const [pc, a, x, y, s, p, rom] = l.trim().split(/\s+/).map((v) => parseInt(v, 16));
      return { pc, a, x, y, s, p, rom, text: "", where: "" };
    });
}

/** The last `count` executed instructions with their text and labels. */
export async function readTrace(client: Client, symbols: Symbols, count: number): Promise<TraceEntry[]> {
  const entries = parseTrace((await client.payload(`trace get ${count}`)).toString("latin1"));
  const text = new Map<number, string>();
  for (const e of entries) {
    if (!text.has(e.pc)) {
      const lines = parseLines((await client.payload(`dis ${e.pc.toString(16)} 1`)).toString("latin1"));
      text.set(e.pc, lines[0]?.text ?? "??");
    }
    e.text = text.get(e.pc)!;
    const near = symbols.nearest(e.pc);
    e.where = near ? (near.offset === 0 ? near.label.name : `${near.label.name}+${near.offset}`) : "";
  }
  return entries;
}

/** One display line for an entry. */
export function traceLine(e: TraceEntry): string {
  const h = (v: number, d: number): string => v.toString(16).toUpperCase().padStart(d, "0");
  return `${h(e.pc, 4)}  ${e.text.padEnd(14)} A=${h(e.a, 2)} X=${h(e.x, 2)} Y=${h(e.y, 2)} S=${h(e.s, 2)} ${flagText(e.p)}`;
}

/** Turn tracing on, once the caller has said the cost is accepted. */
export const armTrace = (client: Client): Promise<string> => client.command("trace on");
export const disarmTrace = (client: Client): Promise<string> => client.command("trace off");
