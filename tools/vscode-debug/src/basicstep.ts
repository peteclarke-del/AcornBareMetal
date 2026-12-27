/**
 * Line stepping and the call stack for BBC BASIC.
 *
 * All four BASIC versions keep their call state in the same places:
 *
 * - `&25` counts the GOSUBs in progress. Their return pointers are in page 5,
 *   low bytes from `&05CC` and high bytes from `&05E6`.
 * - A PROC or FN call moves the running context onto BASIC's own stack
 *   (`&04/&05`, growing down from HIMEM) and leaves one frame at the bottom of
 *   the hardware stack, `&01FC` to `&01FF`: the pointer high and low bytes, the
 *   offset into the call's line, and the marker, the PROC or FN token.
 *   At the top level the hardware stack is empty (S is `&FF`).
 *
 * Between statements that is all there is, so a stop at the dispatch loop can
 * tell where it is. A step is a breakpoint at the dispatch with a condition
 * built from the state at the start, and the machine runs to it natively.
 */

import { Peek, ProgramLine, lineAt } from "./basicdebug.js";

export const PROC_TOKEN = 0xf2;
export const FN_TOKEN = 0xa4;
const GOSUB_LOW = 0x5cc;
const GOSUB_HIGH = 0x5e6;
const GOSUB_MAX = 26;

export interface CallState {
  /** The 6502 stack pointer. */
  s: number;
  /** GOSUBs in progress. */
  gosubs: number;
  /** BASIC's stack pointer. */
  stack: number;
  /** The PROC or FN call in progress, as its four bytes at `&01FC`. */
  frame?: number[];
}

export type StepKind = "in" | "over" | "out";

export async function readCallState(peek: Peek, s: number): Promise<CallState> {
  const zp = await peek(0x04, 2);
  const gosubs = (await peek(0x25, 1))[0];
  const state: CallState = { s, gosubs: Math.min(gosubs, GOSUB_MAX), stack: zp.readUInt16LE(0) };
  if (s < 0xff) {
    const frame = await peek(0x1fc, 4);
    if (frame[3] === PROC_TOKEN || frame[3] === FN_TOKEN) {
      state.frame = [...frame];
    }
  }
  return state;
}

/** The call in progress: where it was made and what kind it is. */
export function callSite(state: CallState): { address: number; kind: "PROC" | "FN" } | undefined {
  const f = state.frame;
  return f ? { address: ((f[0] << 8) | f[1]) + f[2], kind: f[3] === FN_TOKEN ? "FN" : "PROC" } : undefined;
}

/** The pointers GOSUBs return to, the newest first. */
export async function gosubReturns(peek: Peek, count: number): Promise<number[]> {
  const n = Math.min(count, GOSUB_MAX);
  if (n === 0) {
    return [];
  }
  const low = await peek(GOSUB_LOW, n);
  const high = await peek(GOSUB_HIGH, n);
  return Array.from(low, (l, i) => (high[i] << 8) | l).reverse();
}

export interface CallFrame {
  name: string;
  line: ProgramLine;
}

/** The calls in progress as frames, innermost first: GOSUBs, then the PROC or FN. */
export function callFrames(state: CallState, returns: number[], lines: ProgramLine[]): CallFrame[] {
  const out: CallFrame[] = [];
  for (const ptr of returns) {
    const line = lineAt(lines, ptr - 1);
    if (line) {
      out.push({ name: `GOSUB from line ${line.number}`, line });
    }
  }
  const site = callSite(state);
  const line = site && lineAt(lines, site.address - 1);
  if (site && line) {
    out.push({ name: `${site.kind} called from line ${line.number}`, line });
  }
  return out;
}

const hex2 = (n: number): string => `0x${(n & 0xff).toString(16).toUpperCase().padStart(2, "0")}`;

/** Holds at a dispatch whose pointer is outside `line`. */
export function outsideLine(line: ProgramLine): string {
  const lo = line.address;
  const hi = line.address + line.length;
  return (
    `(@0C<${hex2(lo >> 8)} || @0C>${hex2((hi - 1) >> 8)} || ` +
    `(@0C==${hex2(lo >> 8)} && @0B<${hex2(lo)}) || (@0C==${hex2((hi - 1) >> 8)} && @0B>${hex2(hi - 1)}))`
  );
}

/** BASIC's stack pointer is above `at`, or at it when `orEqual`. */
function stackAbove(at: number, orEqual: boolean): string {
  const hi = hex2(at >> 8);
  const lo = hex2(at);
  return `(@05>${hi} || (@05==${hi} && @04${orEqual ? ">=" : ">"}${lo}))`;
}

/** Holds in the PROC or FN context the step started in, or when `same` is false, anywhere else. */
function context(state: CallState, same: boolean): string {
  const join = same ? " && " : " || ";
  const op = same ? "==" : "!=";
  if (!state.frame) {
    return `S${op}0xFF`;
  }
  // The call site identifies the context; the marker adds nothing.
  const bytes = state.frame.slice(0, 3).map((b, i) => `@${(0x1fc + i).toString(16)}${op}${hex2(b)}`);
  return `(${[`S${op}${hex2(state.s)}`, ...bytes].join(join)})`;
}

/**
 * The condition at the dispatch loop that ends a step from the first
 * statement of `line`.
 *
 * - `in` stops at the first statement outside the line, wherever the program
 *   goes: the next line, a GOTO target, a callee, or the line after a return.
 * - `over` is the same but not inside a call made by the line: a callee runs
 *   until it comes back. The same context with a lower BASIC stack is a LOCAL,
 *   not a call; a changed context with a lower stack is a callee, and with a
 *   higher stack a return.
 * - `out` stops at the first statement after the current PROC, FN or GOSUB
 *   returns.
 */
export function stepCondition(kind: StepKind, line: ProgramLine, state: CallState): string {
  return compact(build(kind, line, state));
}

function build(kind: StepKind, line: ProgramLine, state: CallState): string {
  const g = hex2(state.gosubs);
  const above = stackAbove(state.stack, false);
  if (kind === "in") {
    return outsideLine(line);
  }
  if (kind === "out") {
    return `@25<${g} || (@25==${g} && ${context(state, false)} && ${above})`;
  }
  return `${outsideLine(line)} && (@25<${g} || (@25==${g} && (${context(state, true)} || ${above})))`;
}

/** The control port takes a limited number of words, so a condition has no spaces. */
const compact = (condition: string): string => condition.replace(/ /g, "");

/** Whether there is a call to step out of. */
export function inCall(state: CallState): boolean {
  return state.gosubs > 0 || state.frame !== undefined;
}
