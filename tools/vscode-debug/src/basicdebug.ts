/**
 * Line breakpoints for BBC BASIC programs.
 *
 * The interpreter has no per-line hook, so a line breakpoint is an ordinary
 * breakpoint in the BASIC ROM at the statement dispatch loop (the byte
 * pattern below), with a condition on BASIC's program pointer. The pointer is
 * &0B/&0C, with the offset into it in &0A. At the first statement of a line
 * the pointer is the line's address plus 3 and the offset is 1; after a `:`
 * the pointer moves on, so only the first statement of a line is a stop.
 * BASIC I, II and III run every statement through this loop, at a different
 * address in each.
 *
 * BASIC IV (and the Master's BASIC) has the same loop split in two: the
 * `LDY &0A` at its head, and the `INC &0A` after it, which the end of a line
 * jumps to with Y already set. The breakpoint goes on the `INC`, which every
 * route passes. There the first statement of a line has the pointer at the
 * line's own address and the offset 4.
 */

import { Client, fields } from "./client.js";

export type Peek = (address: number, length: number) => Promise<Buffer>;

/** `LDY &0A : INC &0A : LDA (&0B),Y : CMP #&20 : BEQ back : CMP #&CF`, then `BCC +14 : TAX : LDA table,X`. */
export const DISPATCH_PATTERN = "A40AE60AB10BC920F0F6C9CF900EAABD";

/** BASIC IV: the same loop, then `BCC +12 : ASL A : TAX`. */
export const DISPATCH_PATTERN_IV = "A40AE60AB10BC920F0F6C9CF900C0AAA";

/** Where a line's first statement leaves the pointer and the offset. */
export type Style = "pointer3" | "line";

const PATTERNS: [string, Style, number][] = [
  [DISPATCH_PATTERN, "pointer3", 0],
  [DISPATCH_PATTERN_IV, "line", 2],
];

export interface Dispatch {
  /** Sideways slot holding BASIC. */
  bank: number;
  /** The address to break at. */
  address: number;
  style: Style;
}

export interface ProgramLine {
  number: number;
  /** Address of the line's first byte, the &0D. */
  address: number;
  length: number;
}

/**
 * Find the dispatch loop in the sideways ROMs, or undefined if no ROM holds
 * it. The slots `machine info` marks as ROM are searched, highest first, or
 * all sixteen when the target does not report them.
 */
export async function findDispatch(client: Client): Promise<Dispatch | undefined> {
  const info = (await client.payload("machine info")).toString("latin1");
  const slots = /^slots=(.*)$/m.exec(info)?.[1];
  for (let bank = 15; bank >= 0; bank--) {
    if (slots !== undefined && slots[bank] !== "R") {
      continue;
    }
    try {
      for (const [pattern, style, skip] of PATTERNS) {
        const reply = await client.command(`find @${bank}:8000 16384 ${pattern}`);
        const hit = /^ok (\d+)\s+(\S+)/.exec(reply);
        if (hit) {
          const offset = parseInt(hit[2], 16) + skip;
          return { bank, address: offset < 0x4000 ? 0x8000 + offset : offset, style };
        }
      }
    } catch {
      // No such bank on this machine.
    }
  }
  return undefined;
}

/** The lines of the tokenised program at PAGE, in order. */
export async function readProgram(client: Client, peek: Peek): Promise<ProgramLine[]> {
  const info = fields(await client.command("basic info"));
  const page = parseInt(info.page ?? "0", 16);
  const top = parseInt(info.top ?? "0", 16);
  const lines: ProgramLine[] = [];
  let at = page;
  while (at >= 0x400 && at + 4 <= top && lines.length < 20000) {
    const head = await peek(at, 4);
    if (head[0] !== 0x0d || head[1] === 0xff || head[3] < 4) {
      break;
    }
    lines.push({ number: (head[1] << 8) | head[2], address: at, length: head[3] });
    at += head[3];
  }
  return lines;
}

/** A byte as a condition literal: the `0x` keeps a leading A to F from reading as a register. */
const hex2 = (n: number): string => `0x${(n & 0xff).toString(16).toUpperCase().padStart(2, "0")}`;

/** The condition that holds when the first statement of `line` is about to run. */
export function lineCondition(line: ProgramLine, style: Style = "pointer3"): string {
  const pointer = style === "line" ? line.address : line.address + 3;
  return `@0A==${style === "line" ? 4 : 1} && @0B==${hex2(pointer)} && @0C==${hex2(pointer >> 8)}`;
}

/** The program line number a source line starts with, or undefined. */
export function lineNumberOf(text: string): number | undefined {
  const m = /^\s*(\d{1,5})(?!\d)/.exec(text);
  return m ? parseInt(m[1], 10) : undefined;
}

/** The program line holding the pointer `pointer`, for naming a stop. */
export function lineAt(lines: ProgramLine[], pointer: number): ProgramLine | undefined {
  return lines.find((l) => pointer >= l.address && pointer < l.address + l.length);
}

export function isBasicSource(path: string): boolean {
  return /\.(bas|bbc)$/i.test(path);
}
