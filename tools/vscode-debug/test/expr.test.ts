import assert from "node:assert/strict";
import { describe, it } from "node:test";

import { ExprError, translate } from "../src/expr.js";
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

  it("rejects an unknown symbol", () => {
    assert.throws(() => translate("nosuch + 1", symbols), ExprError);
  });
});
