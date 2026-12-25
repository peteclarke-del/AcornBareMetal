import * as fs from "node:fs";
import * as path from "node:path";

import { Symbols, parseSymbols } from "./index.js";

/** Read and merge symbol files; a relative name is looked up under `root`. */
export function loadSymbolFiles(files: string[], root: string, sources: string[] = []): Symbols {
  const all = new Symbols();
  for (const file of files) {
    const full = path.isAbsolute(file) ? file : path.join(root, file);
    all.merge(parseSymbols(fs.readFileSync(full, "latin1")));
  }
  for (const pattern of sources) {
    const full = path.isAbsolute(pattern) ? pattern : path.join(root, pattern);
    for (const file of fs.globSync(full)) {
      all.addLabelLines(file, fs.readFileSync(file, "latin1"));
    }
  }
  return all;
}
