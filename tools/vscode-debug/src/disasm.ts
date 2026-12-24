import { Symbols } from "./symbols/index.js";

export interface Line {
  address: number;
  bytes: string;
  text: string;
  /** The line came from a guessed start and may not be a real instruction. */
  guessed?: boolean;
}

/** Fetch up to `count` instructions starting at an address. */
export type Disassembler = (address: number, count: number) => Promise<Line[]>;

/** Parse the server's `ADDR<TAB>BYTES<TAB>TEXT` lines. */
export function parseLines(payload: string): Line[] {
  return payload
    .split("\n")
    .filter((l) => l.length > 0)
    .map((l) => {
      const [addr, bytes, text] = l.split("\t");
      return { address: parseInt(addr, 16), bytes, text: text ?? "" };
    });
}

/**
 * The `count` instructions that end just before `address`. A 6502 has no
 * backward decode, so start at a known label (or a few bytes back when none
 * fits) and walk forward until an instruction starts exactly at `address`. If
 * no start lands there, the lines come from the closest guess and are marked.
 */
export async function before(
  dis: Disassembler,
  symbols: Symbols,
  address: number,
  count: number,
): Promise<Line[]> {
  const span = count * 3;
  const starts: number[] = [];
  for (const label of symbols.labels) {
    if (label.addr < address && label.addr >= address - span * 4) {
      starts.push(label.addr);
    }
  }
  starts.sort((a, b) => b - a);
  for (let back = span; back < span + 9; back++) {
    starts.push(address - back);
  }
  let guess: Line[] = [];
  for (const start of starts) {
    if (start < 0) {
      continue;
    }
    const lines = await dis(start, Math.min(span + 8, 64));
    const at = lines.findIndex((l) => l.address === address);
    if (at < 0) {
      continue;
    }
    const prior = lines.slice(Math.max(at - count, 0), at);
    if (prior.length === count) {
      return prior;
    }
    if (prior.length > guess.length) {
      guess = prior;
    }
  }
  const pad: Line[] = [];
  for (let i = guess.length; i < count; i++) {
    pad.push({ address: (address - (count - i)) & 0xffff, bytes: "", text: "??", guessed: true });
  }
  return [...pad, ...guess.map((l) => ({ ...l, guessed: true }))];
}
