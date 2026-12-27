import { Symbols } from "./symbols/index.js";

/** V and ADDR are the byte and address of the access a watch condition judges. */
const REGISTERS = new Set(["A", "X", "Y", "S", "PC", "P", "ROM", "V", "ADDR"]);

/**
 * MOS and BASIC workspace, the same on every model. A word item can be
 * shown on its own; inside an expression the low and high bytes are
 * NAME_LO and NAME_HI.
 */
export const WORKSPACE: Record<string, { addr: number; size: 1 | 2 }> = {
  LOMEM: { addr: 0x00, size: 2 },
  VARTOP: { addr: 0x02, size: 2 },
  STACK: { addr: 0x04, size: 2 },
  HIMEM: { addr: 0x06, size: 2 },
  ERL: { addr: 0x08, size: 2 },
  TOP: { addr: 0x12, size: 2 },
  PAGE: { addr: 0x18, size: 1 },
  ESC: { addr: 0xff, size: 1 },
};

/** The workspace item named by the whole text, if it is one. */
export function workspaceName(text: string) {
  return WORKSPACE[text.trim().toUpperCase()];
}

/** An expression the server cannot evaluate, such as an unknown label. */
export class ExprError extends Error {}

const TOKEN =
  /\s+|0[xX][0-9a-fA-F]+|[&$#][0-9a-fA-F]+|\d[0-9a-fA-F]*|[A-Za-z_.][A-Za-z0-9_.]*|&&|\|\||==|!=|<=|>=|[^]/y;

/**
 * Turn an expression written in the editor into the server's grammar: labels
 * become `&ADDR` constants and register names are upper-cased. Numbers keep the
 * server's rules: a bare number is hex, `&`, `$` and `0x` are hex, `#` is
 * decimal.
 */
export function translate(text: string, symbols: Symbols): string {
  let out = "";
  TOKEN.lastIndex = 0;
  while (TOKEN.lastIndex < text.length) {
    const start = TOKEN.lastIndex;
    const match = TOKEN.exec(text);
    if (!match) {
      throw new ExprError(`cannot read the expression at "${text.slice(start)}"`);
    }
    const token = match[0];
    if (/^[A-Za-z_.]/.test(token)) {
      const upper = token.toUpperCase();
      const label = symbols.byName(token);
      if (label) {
        out += `&${label.addr.toString(16).toUpperCase()}`;
      } else if (REGISTERS.has(upper)) {
        out += upper;
      } else if (WORKSPACE[upper]?.size === 1) {
        out += `@${WORKSPACE[upper].addr.toString(16)}`;
      } else if (/_(LO|HI)$/.test(upper) && WORKSPACE[upper.slice(0, -3)]) {
        const w = WORKSPACE[upper.slice(0, -3)];
        out += `@${(w.addr + (upper.endsWith("HI") ? w.size - 1 : 0)).toString(16)}`;
      } else if (WORKSPACE[upper]) {
        throw new ExprError(`${token} is a word: show it alone or use ${token}_lo and ${token}_hi`);
      } else {
        throw new ExprError(`unknown symbol ${token}`);
      }
    } else {
      out += token;
    }
  }
  return out.trim();
}

/** The label named by the whole text, if it is a bare label. */
export function bareLabel(text: string, symbols: Symbols) {
  return symbols.byName(text.trim());
}

/**
 * The command that adds a watch. A target with the `wcond` token judges the
 * condition itself, so the machine does not stop and resume for every
 * access that fails it; otherwise the condition stays with the adapter
 * (`when`), which checks it at each stop.
 */
export function watchCommand(
  base: string,
  condition: string | undefined,
  hasWatchCondition: boolean,
): { line: string; when: string | undefined } {
  if (condition === undefined) {
    return { line: base, when: undefined };
  }
  return hasWatchCondition ? { line: `${base} if ${condition}`, when: undefined } : { line: base, when: condition };
}
