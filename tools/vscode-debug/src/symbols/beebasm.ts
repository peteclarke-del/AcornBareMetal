import { Symbols } from "./index.js";

/** True for BeebAsm's label dict: `[{'name':8192L,...}]`, alone or after a `-d` listing. */
export function isBeebAsm(text: string): boolean {
  return /^\s*\[\{'/m.test(text);
}

/**
 * BeebAsm's `-labels` file, or the last line of a `-d` listing captured to a
 * file: one Python-style dict with decimal addresses and an `L` suffix. Local
 * labels from `-dd` keep their leading dot and scope text. Addresses above
 * &FFFF are skipped; `skipped` lists them.
 */
export function parseBeebAsm(text: string, skipped: string[] = []): Symbols {
  const out = new Symbols();
  const lines = text.split(/\r?\n/).filter((l) => /^\s*\[\{'/.test(l));
  const dict = lines[lines.length - 1] ?? "";
  const re = /'((?:[^'\\]|\\.)*)':(-?\d+)L?/g;
  for (let m = re.exec(dict); m; m = re.exec(dict)) {
    const addr = parseInt(m[2], 10);
    if (addr < 0 || addr > 0xffff) {
      skipped.push(m[1]);
      continue;
    }
    out.addLabel({ name: m[1].replace(/\\(.)/g, "$1"), addr });
  }
  return out;
}
