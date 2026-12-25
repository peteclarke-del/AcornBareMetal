import assert from "node:assert/strict";
import * as fs from "node:fs";
import * as path from "node:path";
import { describe, it } from "node:test";

import { parseBeebAsm } from "../src/symbols/beebasm.js";
import { Symbols, parseSymbols } from "../src/symbols/index.js";

function sample(name: string): string {
  return fs.readFileSync(path.resolve(__dirname, "../../test/data", name), "utf8");
}

describe("symbols", () => {
  it("reads ld65 debug files", () => {
    const s = parseSymbols(sample("game.dbg"));
    assert.equal(s.byName("start")?.addr, 0xc000);
    assert.equal(s.byName("loop")?.addr, 0xc002);
    assert.equal(s.byName("SCREEN"), undefined, "equates are not labels");
    assert.deepEqual(s.addressesForLine("game.s", 11), [0xc002]);
    assert.deepEqual(s.addressesForLine("/work/game.s", 10), [0xc000]);
    assert.deepEqual(s.addressesForLine("inc/util.inc", 4), [0xc000, 0xc005]);
    assert.deepEqual(s.lineForAddress(0xc002), { file: "game.s", line: 11 });
  });

  it("moves a breakpoint to the next line with code", () => {
    const s = parseSymbols(sample("game.dbg"));
    assert.deepEqual(s.addressesForLine("game.s", 12), [0xc005]);
    assert.deepEqual(s.addressesForLine("game.s", 99), []);
  });

  it("reads ld65 label files", () => {
    const s = parseSymbols(sample("game.lbl"));
    assert.equal(s.labels.length, 3);
    assert.equal(s.byName("done")?.addr, 0xc005);
  });

  it("reads BeebAsm label dumps", () => {
    const s = parseSymbols(sample("game.beebasm"));
    assert.equal(s.byName(".start")?.addr, 0x2000);
    assert.equal(s.byName("._0.inner")?.addr, 0x2001);
    const listing = "start  2000  NOP\n[{'end':8198L,'big':70000L,'start':8192L}]\n";
    const skipped: string[] = [];
    const t = parseBeebAsm(listing, skipped);
    assert.equal(t.labels.length, 2);
    assert.deepEqual(skipped, ["big"]);
    assert.equal(parseSymbols(listing).byName("end")?.addr, 8198);
  });

  it("makes label lines breakable from source text", () => {
    const s = parseSymbols(sample("game.beebasm"));
    s.addLabelLines("src/main.asm", "ORG &2000\n.start\n.loc1 : NOP\n  NOP\n");
    assert.deepEqual(s.addressesForLine("/work/src/main.asm", 2), [0x2000]);
    assert.deepEqual(s.addressesForLine("src/main.asm", 3), [0x2000]);
    assert.deepEqual(s.addressesForLine("src/main.asm", 4), []);
    assert.equal(s.hasLabelLines, true);
  });

  it("reads plain files", () => {
    const s = parseSymbols(sample("game.sym"));
    assert.equal(s.byName("oswrch")?.addr, 0xffee);
    assert.equal(s.byName("page")?.addr, 0x1900);
    assert.deepEqual(s.byName("rom_entry"), { name: "rom_entry", addr: 0x8000, bank: 4 });
    assert.equal(s.byName("count")?.addr, 6400);
  });

  it("finds the nearest label and merges files", () => {
    const s = new Symbols();
    s.merge(parseSymbols(sample("game.lbl")));
    s.merge(parseSymbols(sample("game.sym")));
    const near = s.nearest(0xc004);
    assert.equal(near?.label.name, "loop");
    assert.equal(near?.offset, 2);
    assert.equal(s.nearest(0x10), undefined);
  });
});
