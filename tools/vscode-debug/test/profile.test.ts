import assert from "node:assert/strict";
import { describe, it } from "node:test";

import { parseProfile, profileLine } from "../src/profile.js";

describe("profile text", () => {
  it("parses the total and the rows", () => {
    const p = parseProfile("total=200\nE003 - 150\n8123 4 50\n");
    assert.equal(p.total, 200);
    assert.deepEqual(
      p.rows.map((r) => [r.addr, r.bank, r.count]),
      [
        [0xe003, undefined, 150],
        [0x8123, 4, 50],
      ],
    );
  });

  it("formats a row with its share and label", () => {
    const line = profileLine({ addr: 0x8123, bank: 4, count: 50, where: "loop+3" }, 200);
    assert.equal(line, "        50  25.0%  8123/4  loop+3");
  });

  it("copes with an empty profile", () => {
    assert.deepEqual(parseProfile("total=0"), { total: 0, rows: [] });
  });
});
