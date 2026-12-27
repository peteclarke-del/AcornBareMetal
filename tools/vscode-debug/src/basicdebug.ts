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
 * address in each. BASIC IV (and the Master's BASIC) reaches the first
 * statement of a line another way, so it is not supported.
 */

import { Client, fields } from "./client.js";

export type Peek = (address: number, length: number) => Promise<Buffer>;

/** `LDY &0A : INC &0A : LDA (&0B),Y : CMP #&20 : BEQ back : CMP #&CF`, then `BCC +14 : TAX : LDA table,X`. */
export const DISPATCH_PATTERN = "A40AE60AB10BC920F0F6C9CF900EAABD";

/** The same loop without the tail: BASIC IV has it too, but reaches a line's first statement another way. */
const LOOP_PATTERN = "A40AE60AB10BC920F0F6C9CF";

export interface Dispatch {
  /** Sideways slot holding BASIC. */
  bank: number;
  address: number;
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
  let fourth = false;
  const info = (await client.payload("machine info")).toString("latin1");
  const slots = /^slots=(.*)$/m.exec(info)?.[1];
  for (let bank = 15; bank >= 0; bank--) {
    if (slots !== undefined && slots[bank] !== "R") {
      continue;
    }
    try {
      const reply = await client.command(`find @${bank}:8000 16384 ${DISPATCH_PATTERN}`);
      const hit = /^ok (\d+)\s+(\S+)/.exec(reply);
      if (hit) {
        const offset = parseInt(hit[2], 16);
        return { bank, address: offset < 0x4000 ? 0x8000 + offset : offset };
      }
      const loop = await client.command(`find @${bank}:8000 16384 ${LOOP_PATTERN}`);
      fourth ||= /^ok [1-9]/.test(loop);
    } catch {
      // No such bank on this machine.
    }
  }
  if (fourth) {
    throw new Error("line breakpoints need BASIC I, II or III: BASIC IV is not supported");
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

const hex2 = (n: number): string => (n & 0xff).toString(16).toUpperCase().padStart(2, "0");

/** The condition that holds when the first statement of `line` is about to run. */
export function lineCondition(line: ProgramLine): string {
  const pointer = line.address + 3;
  return `@0A==1 && @0B==${hex2(pointer)} && @0C==${hex2(pointer >> 8)}`;
}

/** The program line number a source line starts with, or undefined. */
export function lineNumberOf(text: string): number | undefined {
  const m = /^\s*(\d{1,5})(?!\d)/.exec(text);
  return m ? parseInt(m[1], 10) : undefined;
}

/** The program line holding the pointer `pointer`, for naming a stop. */
export function lineAt(lines: ProgramLine[], pointer: number): ProgramLine | undefined {
  return lines.find((l) => pointer >= l.address + 3 && pointer < l.address + l.length);
}

export function isBasicSource(path: string): boolean {
  return /\.(bas|bbc)$/i.test(path);
}
