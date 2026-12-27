import { execFile } from "node:child_process";
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";

export interface Problem {
  /** 1-based line of the listing. */
  line: number;
  severity: "error" | "warning";
  text: string;
}

/** Parse `FILE:LINE: error|warning: text` lines, as tools/basic_check.py prints them. */
export function parseProblems(output: string): Problem[] {
  const problems: Problem[] = [];
  for (const row of output.split("\n")) {
    const m = /^.*?:(\d+): (error|warning): (.*)$/.exec(row);
    if (m) {
      problems.push({ line: parseInt(m[1], 10), severity: m[2] as Problem["severity"], text: m[3] });
    }
  }
  return problems;
}

/**
 * Check a listing with tools/basic_check.py (the tokeniser and the listing
 * rules the command line client uses). Resolves to null when the script is
 * not there, so a missing tool never blocks sending.
 */
export function checkBasic(tool: string, listing: string): Promise<Problem[] | null> {
  if (!fs.existsSync(tool)) {
    return Promise.resolve(null);
  }
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), "acorn-basic-"));
  const file = path.join(dir, "listing.bas");
  fs.writeFileSync(file, listing, "latin1");
  return new Promise((resolve, reject) => {
    // The script exits 1 when it finds an error; its report is on stdout either way.
    execFile("python3", [tool, file], { timeout: 30000 }, (error, out, err) => {
      fs.rmSync(dir, { recursive: true, force: true });
      if (error && (error as { code?: unknown }).code !== 1) {
        reject(new Error(err.trim() || `python3 failed: ${error.message}`));
      } else {
        resolve(parseProblems(out));
      }
    });
  });
}
