import { Symbols } from "./symbols/index.js";

const REGISTERS = new Set(["A", "X", "Y", "S", "PC", "P", "ROM"]);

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
