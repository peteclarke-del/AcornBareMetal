import assert from "node:assert/strict";
import { describe, it } from "node:test";

import { Disassembler, Line, before } from "../src/disasm.js";
import { Symbols } from "../src/symbols/index.js";

/* A fake CPU: A9 and 20 take 2 and 3 bytes, everything else one. */
const memory = new Uint8Array(0x200);
const program = [0xa9, 0x01, 0x20, 0x00, 0x03, 0xea, 0xa9, 0x02, 0xea, 0xea, 0x20, 0x00, 0x04, 0xea];
program.forEach((b, i) => (memory[0x100 + i] = b));

const dis: Disassembler = async (address, count) => {
  const out: Line[] = [];
  let at = address;
  for (let i = 0; i < count && at < memory.length; i++) {
    const len = memory[at] === 0xa9 ? 2 : memory[at] === 0x20 ? 3 : 1;
    out.push({ address: at, bytes: "", text: `op${memory[at].toString(16)}` });
    at += len;
  }
  return out;
};

describe("disasm", () => {
  it("steps back from a label", async () => {
    const s = new Symbols();
    s.addLabel({ name: "start", addr: 0x100 });
    const lines = await before(dis, s, 0x108, 3);
    assert.deepEqual(lines.map((l) => l.address), [0x102, 0x105, 0x106]);
    assert.ok(lines.every((l) => !l.guessed));
  });

  it("walks forward from a guessed start without labels", async () => {
    const lines = await before(dis, new Symbols(), 0x10a, 2);
    assert.deepEqual(lines.map((l) => l.address), [0x108, 0x109]);
  });

  it("pads with marked lines when nothing lands", async () => {
    const lines = await before(dis, new Symbols(), 0x101, 5);
    assert.equal(lines.length, 5);
    assert.ok(lines.some((l) => l.guessed && l.text === "??"));
  });
});
