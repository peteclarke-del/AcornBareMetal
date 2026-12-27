import { Client } from "./client.js";
import { Symbols } from "./symbols/index.js";

export interface ProfileRow {
  addr: number;
  /** The sideways slot for an address in &8000..&BFFF, else undefined. */
  bank?: number;
  count: number;
  /** The nearest label and the offset into it. */
  where: string;
  /** The source line the address belongs to, when the symbols have one. */
  file?: string;
  line?: number;
}

export interface Profile {
  total: number;
  rows: ProfileRow[];
}

/** Parse `profile get`: `total=N`, then `ADDR BANK COUNT` lines (BANK `-` for the flat map). */
export function parseProfile(payload: string): Profile {
  const lines = payload.split("\n").filter((l) => l.trim() !== "");
  const total = lines[0]?.startsWith("total=") ? parseInt(lines[0].slice(6), 10) : 0;
  const rows = lines
    .filter((l) => !l.startsWith("total="))
    .map((l) => {
      const [addr, bank, count] = l.trim().split(/\s+/);
      return {
        addr: parseInt(addr, 16),
        bank: bank === "-" ? undefined : parseInt(bank, 10),
        count: parseInt(count, 10),
        where: "",
      };
    });
  return { total, rows };
}

/** The top `count` addresses with their labels and source lines. */
export async function readProfile(client: Client, symbols: Symbols, count: number): Promise<Profile> {
  const profile = parseProfile((await client.payload(`profile get ${count}`)).toString("latin1"));
  for (const row of profile.rows) {
    const near = symbols.nearest(row.addr);
    row.where = near ? (near.offset === 0 ? near.label.name : `${near.label.name}+${near.offset}`) : "";
    const src = symbols.lineForAddress(row.addr);
    if (src) {
      row.file = src.file;
      row.line = src.line;
    }
  }
  return profile;
}

/** One display line: count, share, address and label. */
export function profileLine(row: ProfileRow, total: number): string {
  const addr = row.addr.toString(16).toUpperCase().padStart(4, "0");
  const pct = total > 0 ? ((100 * row.count) / total).toFixed(1) : "0.0";
  const where = row.bank === undefined ? addr : `${addr}/${row.bank}`;
  return `${String(row.count).padStart(10)} ${pct.padStart(5)}%  ${where}${row.where ? "  " + row.where : ""}`;
}
