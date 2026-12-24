import { Symbols } from "./index.js";

/** `key=value,key="text",...` of an ld65 debug record. */
function record(text: string): Record<string, string> {
  const out: Record<string, string> = {};
  const re = /(\w+)=("([^"]*)"|[^,]*)/g;
  for (let m = re.exec(text); m; m = re.exec(text)) {
    out[m[1]] = m[3] ?? m[2];
  }
  return out;
}

function num(text: string | undefined): number {
  return text === undefined ? NaN : Number(text);
}

/**
 * ld65 `--dbgfile`: `sym` records give labels, and `line` records with their
 * spans (a segment and an offset in it) give the source line table.
 */
export function parseCc65Debug(text: string): Symbols {
  const out = new Symbols();
  const files = new Map<number, string>();
  const segs = new Map<number, number>();
  const spans = new Map<number, { seg: number; start: number }>();
  const lines: { file: number; line: number; spans: number[] }[] = [];
  for (const row of text.split(/\r?\n/)) {
    const tab = row.search(/\s/);
    if (tab < 0) {
      continue;
    }
    const kind = row.slice(0, tab);
    const rec = record(row.slice(tab));
    if (kind === "file") {
      files.set(num(rec.id), rec.name);
    } else if (kind === "seg") {
      segs.set(num(rec.id), num(rec.start));
    } else if (kind === "span") {
      spans.set(num(rec.id), { seg: num(rec.seg), start: num(rec.start) });
    } else if (kind === "line") {
      lines.push({
        file: num(rec.file),
        line: num(rec.line),
        spans: (rec.span ?? "").split("+").filter(Boolean).map(Number),
      });
    } else if (kind === "sym" && rec.type === "lab") {
      const addr = num(rec.val);
      if (Number.isFinite(addr) && addr <= 0xffff) {
        out.addLabel({ name: rec.name, addr });
      }
    }
  }
  for (const l of lines) {
    const file = files.get(l.file);
    for (const id of l.spans) {
      const span = spans.get(id);
      const base = span ? segs.get(span.seg) : undefined;
      if (file && span && base !== undefined) {
        out.addLine(file, l.line, base + span.start);
      }
    }
  }
  return out;
}

/** ld65 `-Ln`: `al 00C000 .name`. */
export function parseCc65Labels(text: string): Symbols {
  const out = new Symbols();
  for (const row of text.split(/\r?\n/)) {
    const m = /^al\s+([0-9A-Fa-f]+)\s+\.?(\S+)/.exec(row);
    if (m && parseInt(m[1], 16) <= 0xffff) {
      out.addLabel({ name: m[2], addr: parseInt(m[1], 16) });
    }
  }
  return out;
}
