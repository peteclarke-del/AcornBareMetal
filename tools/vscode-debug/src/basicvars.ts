/**
 * Reads BBC BASIC's variables from the machine's memory, for BASIC II and IV.
 *
 * `@%` and `A%` to `Z%` are four-byte integers at &0400 + 4 * (letter - "@").
 * Every other variable is in a linked list in the heap. The list heads are
 * two-byte pointers at &0400 + 2 * (ASCII code of the first letter), and
 * the PROC and FN lists have their heads at &04F6 and &04F8. An entry is
 * a two-byte link to the next, the name without its first letter (the whole
 * name for FN and PROC), a zero byte, then the data: four bytes for an
 * integer, five for a real, a four-byte string block (address, allocated
 * length, length) or an array header. An array header is one byte giving its
 * own size, then two bytes per dimension holding the dimension plus one.
 */

export type Peek = (address: number, length: number) => Promise<Buffer>;

export type BasicKind = "int" | "real" | "string" | "array" | "proc" | "fn";

export interface BasicVariable {
  name: string;
  value: string;
  kind: BasicKind;
  /** Address of the value, or of the array's first element. */
  address: number;
}

const STATIC_BASE = 0x400;
const HEADS_FROM = 0x482;
const HEADS_TO = 0x4f9;
const PROC_HEAD = 0x4f6;
const FN_HEAD = 0x4f8;
const MAX_NAME = 40;

/** A BASIC real: exponent byte, then a sign bit and 31 fraction bits, most significant first. */
export function decodeReal(b: Buffer): number {
  const exponent = b[0];
  if (exponent === 0) {
    return 0;
  }
  const mantissa = ((b[1] & 0x7f) * 0x1000000 + (b[2] << 16) + (b[3] << 8) + b[4]) / 0x80000000;
  const value = (1 + mantissa) * 2 ** (exponent - 0x81);
  return b[1] & 0x80 ? -value : value;
}

/** A real as BASIC prints it with `@%` set to its default: up to 9 digits, no trailing zeros. */
export function formatReal(value: number): string {
  if (Number.isInteger(value) && Math.abs(value) < 1e9) {
    return String(value);
  }
  const text = value.toPrecision(9);
  if (text.includes("e")) {
    const [m, e] = text.split("e");
    return `${m.replace(/\.?0+$/, "")}E${parseInt(e, 10)}`;
  }
  return text.includes(".") ? text.replace(/\.?0+$/, "") : text;
}

const hex4 = (n: number): string => `&${n.toString(16).toUpperCase().padStart(4, "0")}`;

function typeOf(name: string): BasicKind {
  switch (name[name.length - 1]) {
    case "%":
      return "int";
    case "$":
      return "string";
    case "(":
      return "array";
    default:
      return "real";
  }
}

async function stringAt(peek: Peek, block: Buffer): Promise<string> {
  const length = block[3];
  if (length === 0) {
    return '""';
  }
  const text = await peek(block[0] | (block[1] << 8), length);
  return `"${text.toString("latin1").replace(/[^\x20-\x7e]/g, "?")}"`;
}

async function entryValue(
  peek: Peek,
  kind: BasicKind,
  name: string,
  data: number,
  raw: Buffer,
): Promise<{ name: string; value: string }> {
  if (kind === "int") {
    return { name, value: String(raw.readInt32LE(0)) };
  }
  if (kind === "real") {
    return { name, value: formatReal(decodeReal(raw)) };
  }
  if (kind === "string") {
    return { name, value: await stringAt(peek, raw) };
  }
  const header = raw[0];
  const dims = (header - 1) >> 1;
  if (header < 3 || dims > 8) {
    return { name, value: "?" };
  }
  const head = await peek(data + 1, dims * 2);
  const sizes: number[] = [];
  for (let i = 0; i < dims; i++) {
    sizes.push((head[2 * i] | (head[2 * i + 1] << 8)) - 1);
  }
  const count = sizes.reduce((n, s) => n * (s + 1), 1);
  return { name: `${name}${sizes.join(",")})`, value: `${count} elements` };
}

/**
 * The variables of the program in memory, or an empty list when BASIC's
 * pointers do not describe a heap (LOMEM, VARTOP and HIMEM out of order).
 */
export async function readBasicVariables(peek: Peek, limit = 400): Promise<BasicVariable[]> {
  const zp = await peek(0, 8);
  const lomem = zp[0] | (zp[1] << 8);
  const vartop = zp[2] | (zp[3] << 8);
  const himem = zp[6] | (zp[7] << 8);
  const out: BasicVariable[] = [];

  const ints = await peek(STATIC_BASE, 27 * 4);
  for (let i = 0; i < 27; i++) {
    out.push({
      name: i === 0 ? "@%" : `${String.fromCharCode(0x40 + i)}%`,
      value: String(ints.readInt32LE(i * 4)),
      kind: "int",
      address: STATIC_BASE + i * 4,
    });
  }
  if (!(lomem >= 0x400 && lomem <= vartop && vartop <= himem)) {
    return out;
  }

  const heads = await peek(HEADS_FROM, HEADS_TO - HEADS_FROM + 1);
  const found: BasicVariable[] = [];
  for (let at = HEADS_FROM; at < HEADS_TO; at += 2) {
    let entry = heads[at - HEADS_FROM] | (heads[at - HEADS_FROM + 1] << 8);
    const named = at !== FN_HEAD && at !== PROC_HEAD;
    const prefix = at === FN_HEAD ? "FN" : at === PROC_HEAD ? "PROC" : String.fromCharCode((at - STATIC_BASE) >> 1);
    for (let hops = 0; entry !== 0 && hops < limit && found.length < limit; hops++) {
      if (entry < lomem || entry >= vartop) {
        break;
      }
      const raw = await peek(entry, MAX_NAME + 8);
      const nul = raw.indexOf(0, 2);
      if (nul < 0 || nul > MAX_NAME + 1) {
        break;
      }
      const tail = raw.subarray(2, nul).toString("latin1");
      const name = (named ? prefix : "") + tail;
      const data = entry + nul + 1;
      const next = raw[0] | (raw[1] << 8);
      if (!named) {
        const code = (await peek(data, 2)).readUInt16LE(0);
        found.push({ name: prefix + tail, value: hex4(code), kind: at === FN_HEAD ? "fn" : "proc", address: data });
      } else {
        const kind = typeOf(name);
        const size = kind === "real" ? 5 : kind === "array" ? 1 : 4;
        const body = await peek(data, size);
        const shown = await entryValue(peek, kind, name, data, body);
        found.push({
          name: shown.name,
          value: shown.value,
          kind,
          address: kind === "array" ? data + body[0] : data,
        });
      }
      entry = next;
    }
  }
  found.sort((a, b) => a.name.localeCompare(b.name));
  return [...out, ...found];
}
