import assert from "node:assert/strict";
import { describe, it } from "node:test";

import { stackRows } from "../src/stack.js";
import { Symbols } from "../src/symbols/index.js";

describe("stack rows", () => {
  it("joins a return address and leaves other bytes alone", async () => {
    const symbols = new Symbols();
    symbols.addLabel({ name: "main", addr: 0x2000 });
    const page = Buffer.alloc(256);
    // S = &FB: a data byte at &FC, then a return address (&2012 pushed as &2011) at &FD.
    page.set([0x42, 0x11, 0x20, 0x00], 0xfc);
    const rows = await stackRows(page, 0xfb, symbols, async (a) => a === 0x200f);
    assert.deepEqual(rows.map((r) => [r.address, r.size, r.value, r.note]), [
      [0x1fc, 1, "&42", undefined],
      [0x1fd, 2, "&2012", "main+18"],
      [0x1ff, 1, "&00", undefined],
    ]);
  });
});
