import assert from "node:assert/strict";
import { describe, it } from "node:test";

import { ExprError, translate, watchCommand } from "../src/expr.js";
import { parseSymbols } from "../src/symbols/index.js";

const symbols = parseSymbols("start = &1000\nsub = &1010\n");

describe("expr", () => {
  it("replaces labels and upper-cases registers", () => {
    assert.equal(translate("a == 5 && @sub != &20", symbols), "A == 5 && @&1010 != &20");
    assert.equal(translate("pc >= start+2", symbols), "PC >= &1000+2");
  });

  it("leaves numbers as the server reads them", () => {
    assert.equal(translate("0x1F + $2A + #10 + 7F", symbols), "0x1F + $2A + #10 + 7F");
  });

  it("keeps V and ADDR for watch conditions", () => {
    assert.equal(translate("v == 6 && addr != &70", symbols), "V == 6 && ADDR != &70");
  });

  it("sends a watch condition to a target that judges it", () => {
    const base = "watch add 70 1 w";
    assert.deepEqual(watchCommand(base, "V == 6", true), { line: "watch add 70 1 w if V == 6", when: undefined });
    assert.deepEqual(watchCommand(base, "V == 6", false), { line: base, when: "V == 6" });
    assert.deepEqual(watchCommand(base, undefined, true), { line: base, when: undefined });
  });

  it("rejects an unknown symbol", () => {
    assert.throws(() => translate("nosuch + 1", symbols), ExprError);
  });
});
