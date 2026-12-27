import assert from "node:assert/strict";
import * as fs from "node:fs";
import * as path from "node:path";
import { describe, it } from "node:test";

import { checkBasic, parseProblems } from "../src/basiccheck.js";

const tool = path.resolve(__dirname, "../../../../tools/basic_check.py");

describe("BASIC listing check", () => {
  it("parses the report lines", () => {
    assert.deepEqual(parseProblems("/tmp/x.bas:3: error: line number 5 does not follow 10\n/tmp/x.bas:1: warning: string is not closed with \"\n"), [
      { line: 3, severity: "error", text: "line number 5 does not follow 10" },
      { line: 1, severity: "warning", text: 'string is not closed with "' },
    ]);
  });

  it("does nothing when the script is missing", async () => {
    assert.equal(await checkBasic("/nonexistent/basic_check.py", "10END\n"), null);
  });

  it("runs the script and reports errors and warnings", { skip: !fs.existsSync(tool) }, async () => {
    assert.deepEqual(await checkBasic(tool, '10PRINT "A"\n20END\n'), []);
    const found = await checkBasic(tool, '10PRINT "A\n5END\n');
    assert.deepEqual(found!.map((p) => [p.line, p.severity]), [
      [1, "warning"],
      [2, "error"],
    ]);
  });
});
