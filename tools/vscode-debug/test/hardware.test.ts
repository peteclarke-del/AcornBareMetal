import assert from "node:assert/strict";
import { describe, it } from "node:test";

import { parseHardware, rowText } from "../src/hardware.js";

describe("hardware text", () => {
  const groups = parseHardware(
    ["sysvia.ifr=E0", "sysvia.t1=1F40", "ula.control=9C", "paging.romsel=8F", "paging.s3=2", "junk", ""].join("\n"),
  );

  it("groups registers under titles", () => {
    assert.deepEqual(groups.map((g) => g.title), ["System VIA (&FE40)", "Video ULA", "Paging and sideways ROMs"]);
    assert.equal(groups[0].rows.length, 2);
  });

  it("decodes interrupt flags, timers and the ULA", () => {
    assert.equal(rowText(groups[0].rows[0]), "&E0  T2 T1");
    assert.equal(rowText(groups[0].rows[1]), "&1F40");
    assert.equal(rowText(groups[1].rows[0]), "&9C  80 characters per line, flash off, fast CRTC clock");
  });

  it("decodes the ROM select and slot kinds", () => {
    assert.equal(rowText(groups[2].rows[0]), "&8F  slot 15, RAM at &8000 (ANDY)");
    assert.equal(rowText(groups[2].rows[1]), "&02  RAM");
  });
});
