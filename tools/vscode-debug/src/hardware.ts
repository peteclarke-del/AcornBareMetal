export interface HwRow {
  name: string;
  value: number;
  /** Decoded meaning, when the register has one. */
  note: string;
}

export interface HwGroup {
  title: string;
  rows: HwRow[];
}

const TITLES: Record<string, string> = {
  sysvia: "System VIA (&FE40)",
  uservia: "User VIA (&FE60)",
  crtc: "CRTC 6845",
  ula: "Video ULA",
  paging: "Paging and sideways ROMs",
};

const SLOT_KINDS = ["empty", "ROM", "RAM", "RAM, write-protected", "RAM, AQR"];
const hex = (v: number, d = 2): string => `&${v.toString(16).toUpperCase().padStart(d, "0")}`;

const bits = (value: number, names: string[]): string =>
  names.filter((n, i) => n !== "" && (value >> i) & 1).join(" ");

const IRQ = ["CA2", "CA1", "SR", "CB2", "CB1", "T2", "T1"];

/** What a register's value means, for the registers that have bit fields. */
function describe(group: string, name: string, value: number): string {
  if (name === "ifr" || name === "ier") {
    return bits(value, IRQ);
  }
  if (group === "crtc") {
    const text: Record<string, string> = {
      r1: `${value} characters displayed`,
      r6: `${value} rows displayed`,
      r12: "screen start high",
      r13: "screen start low",
    };
    return text[name] ?? "";
  }
  if (group === "ula" && name === "control") {
    const chars = [10, 20, 40, 80][(value >> 2) & 3];
    return `${value & 2 ? "teletext, " : ""}${chars} characters per line, ${value & 1 ? "flash on" : "flash off"}, ${value & 0x10 ? "fast" : "slow"} CRTC clock`;
  }
  if (group === "ula" && name === "mode") {
    return `mode ${value & 7}`;
  }
  if (group === "paging" && name === "romsel") {
    return `slot ${value & 15}${value & 0x80 ? ", RAM at &8000 (ANDY)" : ""}`;
  }
  if (group === "paging" && name === "acccon") {
    return bits(value, ["shadow display", "shadow CPU", "ANDY", "HAZEL", "", "", "", "IRR"]);
  }
  if (group === "paging" && name === "rompage") {
    return `page ${value & 15}${value & 8 ? " (keyboard/BASIC)" : ""}`;
  }
  if (group === "paging" && /^s\d+$/.test(name)) {
    return SLOT_KINDS[value] ?? "";
  }
  return "";
}

/** Parse the `hw` payload (`group.name=HEX` lines) into titled groups. */
export function parseHardware(payload: string): HwGroup[] {
  const groups = new Map<string, HwGroup>();
  for (const line of payload.split("\n")) {
    const m = /^([a-z]+)\.([a-z0-9]+)=([0-9A-Fa-f]+)$/.exec(line.trim());
    if (!m) {
      continue;
    }
    let group = groups.get(m[1]);
    if (!group) {
      group = { title: TITLES[m[1]] ?? m[1], rows: [] };
      groups.set(m[1], group);
    }
    const value = parseInt(m[3], 16);
    group.rows.push({ name: m[2], value, note: describe(m[1], m[2], value) });
  }
  return [...groups.values()];
}

/** One tree row: the value in hex and what it means. */
export function rowText(row: HwRow): string {
  const digits = /^(t1|t1l|t2|start|addr)$/.test(row.name) && row.value > 0xff ? 4 : 2;
  return row.note ? `${hex(row.value, digits)}  ${row.note}` : hex(row.value, digits);
}
