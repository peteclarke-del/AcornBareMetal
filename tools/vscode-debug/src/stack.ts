import { Symbols } from "./symbols/index.js";

export interface StackRow {
  /** Address in page one of the first byte of the row. */
  address: number;
  /** Bytes the row covers: one, or two for a return address. */
  size: 1 | 2;
  value: string;
  /** The label and offset a return address points into. */
  note?: string;
}

const h = (v: number, d: number): string => v.toString(16).toUpperCase().padStart(d, "0");

/**
 * The live stack, top first. `stack` is page one from &0100; `s` is the stack
 * pointer. A pair of bytes that is a JSR return address (the instruction
 * before it is a JSR) shows as one row, `jsrAt` answering that question for an
 * address.
 */
export async function stackRows(
  stack: Buffer,
  s: number,
  symbols: Symbols,
  jsrAt: (address: number) => Promise<boolean>,
): Promise<StackRow[]> {
  const rows: StackRow[] = [];
  for (let at = s + 1; at < 0x100; ) {
    if (at + 1 < 0x100) {
      const target = (stack[at] | (stack[at + 1] << 8)) + 1;
      if (target >= 3 && target <= 0xffff && (await jsrAt(target - 3))) {
        const near = symbols.nearest(target);
        rows.push({
          address: 0x100 + at,
          size: 2,
          value: `&${h(target, 4)}`,
          note: near ? (near.offset === 0 ? near.label.name : `${near.label.name}+${near.offset}`) : undefined,
        });
        at += 2;
        continue;
      }
    }
    rows.push({ address: 0x100 + at, size: 1, value: `&${h(stack[at], 2)}` });
    at++;
  }
  return rows;
}
