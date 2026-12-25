/** A label: a 16-bit CPU address, in a sideways ROM bank when `bank` is set. */
export interface Label {
  name: string;
  addr: number;
  bank?: number;
}

export interface SourceLine {
  file: string;
  line: number;
}

/** Labels and the source line table from any number of symbol files. */
export class Symbols {
  readonly labels: Label[] = [];
  private lineAddrs = new Map<string, Map<number, number[]>>();
  private addrLines = new Map<number, SourceLine>();
  private sorted: Label[] | undefined;
  /** Lines that define a label, for formats without line data. */
  private labelLines = new Map<string, Map<number, number>>();

  addLabel(label: Label): void {
    this.labels.push(label);
    this.sorted = undefined;
  }

  addLine(file: string, line: number, addr: number): void {
    let lines = this.lineAddrs.get(file);
    if (!lines) {
      lines = new Map();
      this.lineAddrs.set(file, lines);
    }
    const list = lines.get(line) ?? [];
    if (!list.includes(addr)) {
      list.push(addr);
      list.sort((a, b) => a - b);
    }
    lines.set(line, list);
    const known = this.addrLines.get(addr);
    if (!known) {
      this.addrLines.set(addr, { file, line });
    }
  }

  /**
   * Treat each line of `text` that starts with `.label` as the address of
   * that label, for assemblers that write no line table (BeebAsm).
   */
  addLabelLines(file: string, text: string): void {
    const byName = new Map<string, number>();
    for (const l of this.labels) {
      byName.set(l.name.replace(/^\./, ""), l.addr);
    }
    const lines = this.labelLines.get(file) ?? new Map<number, number>();
    text.split(/\r?\n/).forEach((row, i) => {
      const m = /^\s*\.([A-Za-z_]\w*)/.exec(row);
      const addr = m ? byName.get(m[1]) : undefined;
      if (addr !== undefined) {
        lines.set(i + 1, addr);
        if (!this.addrLines.has(addr)) {
          this.addrLines.set(addr, { file, line: i + 1 });
        }
      }
    });
    this.labelLines.set(file, lines);
  }

  get hasLabelLines(): boolean {
    return this.labelLines.size > 0;
  }

  merge(other: Symbols): void {
    for (const label of other.labels) {
      this.addLabel(label);
    }
    for (const [file, lines] of other.lineAddrs) {
      for (const [line, addrs] of lines) {
        for (const addr of addrs) {
          this.addLine(file, line, addr);
        }
      }
    }
  }

  byName(name: string): Label | undefined {
    return this.labels.find((l) => l.name === name);
  }

  /** The label at or before addr, with the distance from it. */
  nearest(addr: number): { label: Label; offset: number } | undefined {
    this.sorted ??= [...this.labels].sort((a, b) => a.addr - b.addr);
    let best: Label | undefined;
    for (const label of this.sorted) {
      if (label.addr > addr) {
        break;
      }
      best = label;
    }
    return best ? { label: best, offset: addr - best.addr } : undefined;
  }

  /**
   * Addresses for a source line, or those of the next line that has code when
   * the line itself has none.
   */
  addressesForLine(file: string, line: number): number[] {
    const exact = this.byBaseName(file, this.labelLines)?.get(line);
    if (exact !== undefined) {
      return [exact];
    }
    const lines = this.lineAddrs.get(file) ?? this.byBaseName(file, this.lineAddrs);
    if (!lines) {
      return [];
    }
    let best: number | undefined;
    for (const n of lines.keys()) {
      if (n >= line && (best === undefined || n < best)) {
        best = n;
      }
    }
    return best === undefined ? [] : (lines.get(best) ?? []);
  }

  lineForAddress(addr: number): SourceLine | undefined {
    return this.addrLines.get(addr);
  }

  /** A file known by a build-relative name matches an absolute editor path. */
  private byBaseName<T>(file: string, table: Map<string, T>): T | undefined {
    const direct = table.get(file);
    if (direct) {
      return direct;
    }
    for (const [name, lines] of table) {
      if (file.endsWith("/" + name) || name.endsWith("/" + file)) {
        return lines;
      }
    }
    return undefined;
  }
}

import { isBeebAsm, parseBeebAsm } from "./beebasm.js";
import { parseCc65Debug, parseCc65Labels } from "./cc65.js";
import { parsePlain } from "./plain.js";

/** Read a symbol file's text; the format follows from its content. */
export function parseSymbols(text: string): Symbols {
  if (isBeebAsm(text)) {
    return parseBeebAsm(text);
  }
  if (/^version\s+major=/m.test(text)) {
    return parseCc65Debug(text);
  }
  if (/^al\s+[0-9A-Fa-f]+\s+\./m.test(text)) {
    return parseCc65Labels(text);
  }
  return parsePlain(text);
}
