import assert from "node:assert/strict";
import { describe, it } from "node:test";

import { Peek, decodeReal, formatReal, readBasicVariables } from "../src/basicvars.js";

/** A 64 KB image with BASIC's variable tables built the way the ROM lays them out. */
class Image {
  readonly mem = Buffer.alloc(0x10000);
  private top = 0xe02;
  private readonly tails = new Map<number, number>();

  constructor() {
    this.mem.writeUInt16LE(0xe02, 0); // LOMEM
    this.mem.writeUInt16LE(0x7c00, 6); // HIMEM
    this.mem.writeUInt32LE(0x90a, 0x400);
  }

  peek: Peek = async (address, length) => Buffer.from(this.mem.subarray(address, address + length));

  int(letter: string, value: number): void {
    this.mem.writeInt32LE(value, 0x400 + 4 * (letter.charCodeAt(0) - 0x40));
  }

  /** Add a heap entry to the list at `head`; `data` follows the name and its zero. */
  entry(head: number, tail: string, data: Buffer): number {
    const at = this.top;
    this.mem.writeUInt16LE(0, at);
    this.mem.write(tail, at + 2, "latin1");
    data.copy(this.mem, at + 3 + tail.length);
    const previous = this.tails.get(head);
    if (previous === undefined) {
      this.mem.writeUInt16LE(at, head);
    } else {
      this.mem.writeUInt16LE(at, previous);
    }
    this.tails.set(head, at);
    this.top = at + 3 + tail.length + data.length;
    this.mem.writeUInt16LE(this.top, 2); // VARTOP
    return at;
  }

  real(name: string, value: Buffer): void {
    this.entry(0x400 + 2 * name.charCodeAt(0), name.slice(1), value);
  }

  string(name: string, text: string): void {
    const at = this.top + 8;
    const block = Buffer.from([at & 255, at >> 8, text.length + 2, text.length]);
    this.entry(0x400 + 2 * name.charCodeAt(0), name.slice(1), block);
    this.mem.write(text, at, "latin1");
    this.top = at + text.length + 2;
    this.mem.writeUInt16LE(this.top, 2);
  }
}

describe("BASIC variables", () => {
  it("decodes the five-byte real", () => {
    assert.equal(decodeReal(Buffer.from([0x81, 0, 0, 0, 0])), 1);
    assert.equal(decodeReal(Buffer.from([0x82, 0x60, 0, 0, 0])), 3.5);
    assert.equal(decodeReal(Buffer.from([0x82, 0xe0, 0, 0, 0])), -3.5);
    assert.equal(decodeReal(Buffer.from([0x83, 0x70, 0, 0, 0])), 7.5);
    assert.equal(decodeReal(Buffer.from([0, 0, 0, 0, 0])), 0);
  });

  it("formats reals as BASIC prints them", () => {
    assert.equal(formatReal(3.5), "3.5");
    assert.equal(formatReal(100), "100");
    assert.equal(formatReal(1 / 3), "0.333333333");
    assert.equal(formatReal(1.5e12), "1.5E12");
  });

  it("lists the static integers", async () => {
    const image = new Image();
    image.int("A", 1234);
    image.int("Z", -5);
    const vars = await readBasicVariables(image.peek);
    assert.equal(vars.length, 27);
    assert.deepEqual(vars.find((v) => v.name === "@%")?.value, String(0x90a));
    assert.equal(vars.find((v) => v.name === "A%")?.value, "1234");
    assert.equal(vars.find((v) => v.name === "Z%")?.value, "-5");
  });

  it("walks the heap lists for integers, reals, strings and arrays", async () => {
    const image = new Image();
    image.real("ALPHA%", Buffer.from([9, 0, 0, 0]));
    image.real("X", Buffer.from([0x82, 0x60, 0, 0, 0]));
    image.real("FOO", Buffer.from([0x81, 0, 0, 0, 0]));
    image.real("FEE", Buffer.from([0x83, 0x70, 0, 0, 0]));
    image.string("S$", "HELLO");
    image.string("EMPTY$", "");
    // Q(3): header size 3, one dimension of 4 elements, 4 reals.
    image.real("Q(", Buffer.concat([Buffer.from([3, 4, 0]), Buffer.alloc(20)]));
    // E%(1,2): header size 5, dimensions 2 and 3, 6 integers.
    image.real("E%(", Buffer.concat([Buffer.from([5, 2, 0, 3, 0]), Buffer.alloc(24)]));
    const vars = await readBasicVariables(image.peek);
    const by = (name: string) => vars.find((v) => v.name === name);
    assert.equal(by("ALPHA%")?.value, "9");
    assert.equal(by("X")?.value, "3.5");
    assert.equal(by("FOO")?.value, "1");
    assert.equal(by("FEE")?.value, "7.5");
    assert.equal(by("S$")?.value, '"HELLO"');
    assert.equal(by("EMPTY$")?.value, '""');
    assert.equal(by("Q(3)")?.value, "4 elements");
    assert.equal(by("E%(1,2)")?.value, "6 elements");
    assert.equal(by("FOO")?.kind, "real");
  });

  it("lists procedures and functions with their code addresses", async () => {
    const image = new Image();
    image.entry(0x4f6, "draw", Buffer.from([0x09, 0x0e]));
    image.entry(0x4f8, "add", Buffer.from([0x30, 0x0e]));
    const vars = await readBasicVariables(image.peek);
    assert.deepEqual(
      vars.filter((v) => v.kind === "proc" || v.kind === "fn").map((v) => [v.name, v.value]),
      [["FNadd", "&0E30"], ["PROCdraw", "&0E09"]],
    );
  });

  it("gives only the static integers when the heap pointers are not sane", async () => {
    const image = new Image();
    image.mem.writeUInt16LE(0, 0); // LOMEM below the OS workspace
    assert.equal((await readBasicVariables(image.peek)).length, 27);
  });

  it("stops on a damaged list", async () => {
    const image = new Image();
    image.real("X", Buffer.from([0x81, 0, 0, 0, 0]));
    image.mem.writeUInt16LE(0x0e02, 0x0e02); // an entry that links to itself
    const vars = await readBasicVariables(image.peek, 20);
    assert.ok(vars.length <= 27 + 20);
  });
});
