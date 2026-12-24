import { Symbols } from "./index.js";

/**
 * `name = &1900`, `name equ $1900`, `name = 0x1900` and `name = 6400`, one
 * per line, with `;` and `#` comments. A trailing `bank=N` words a label in
 * sideways ROM bank N, as in `entry = &8000 ; bank=4`.
 */
export function parsePlain(text: string): Symbols {
  const out = new Symbols();
  const re = /^\s*\.?([A-Za-z_][\w.]*)\s*(?:=|equ)\s*(&|\$|0x)?([0-9A-Fa-f]+)\s*(?:[;#].*)?$/i;
  for (const row of text.split(/\r?\n/)) {
    const m = re.exec(row);
    if (!m) {
      continue;
    }
    const value = parseInt(m[3], m[2] ? 16 : 10);
    if (value > 0xffff) {
      continue;
    }
    const bank = /\bbank=(\d+)/.exec(row);
    out.addLabel({
      name: m[1],
      addr: value,
      ...(bank ? { bank: parseInt(bank[1], 10) } : {}),
    });
  }
  return out;
}
