import assert from "node:assert/strict";
import { spawnSync } from "node:child_process";
import * as fs from "node:fs";
import * as path from "node:path";
import { after, before, describe, it } from "node:test";

import { AcornSession } from "../src/adapter.js";
import { Client } from "../src/client.js";
import { parseSymbols } from "../src/symbols/index.js";
import { DapClient, HostServer, SERVER } from "./support.js";

const PASSWORD = "swordfish1";
const EXAMPLES = path.resolve(__dirname, "../../examples");

function have(tool: string): boolean {
  return spawnSync("sh", ["-c", `command -v ${tool}`]).status === 0;
}

interface Example {
  name: string;
  tools: string[];
  symbols: string;
  source: string;
  /** The source line the program's loop starts on. */
  line: number;
  sources?: string[];
}

const EXAMPLE_LIST: Example[] = [
  { name: "cc65", tools: ["ca65", "ld65"], symbols: "build/game.dbg", source: "main.s", line: 16 },
  { name: "beebasm", tools: ["beebasm"], symbols: "build/game.lbl", source: "main.asm", line: 16 },
];

for (const ex of EXAMPLE_LIST) {
  const skip = !fs.existsSync(SERVER) || !ex.tools.every(have);
  describe(`example ${ex.name}`, { skip }, () => {
    const server = new HostServer();
    const dir = path.join(EXAMPLES, ex.name);
    let raw: Client;

    before(async () => {
      const made = spawnSync("make", ["-C", dir, "bin"], { encoding: "utf8" });
      assert.equal(made.status, 0, made.stderr);
      await server.start(PASSWORD);
      raw = await Client.connect("127.0.0.1", server.port, PASSWORD);
    });

    after(() => {
      raw.close();
      server.stop();
    });

    it("stops on a source line of the built program", async () => {
      const bin = fs.readFileSync(path.join(dir, "build/game.bin"));
      const symbols = parseSymbols(fs.readFileSync(path.join(dir, ex.symbols), "latin1"));
      const loop = symbols.byName("loop") ?? symbols.byName(".loop");
      assert.ok(loop, "the build has a loop label");
      await raw.command("pause");
      await raw.command("wait 500");
      for (let at = 0; at < bin.length; at += 64) {
        const part = bin.subarray(at, at + 64).toString("hex");
        await raw.command(`poke ${(0x1900 + at).toString(16)} ${part}`);
      }
      await raw.command("resume");

      const dap = new DapClient(new AcornSession());
      await dap.request("initialize", { adapterID: "acorn-pi", pathFormat: "path", linesStartAt1: true, columnsStartAt1: true });
      await dap.request("attach", {
        host: "127.0.0.1",
        port: server.port,
        password: PASSWORD,
        sourceRoot: dir,
        symbols: [ex.symbols],
        sources: [ex.source],
        stopOnAttach: true,
      });
      await dap.event("initialized");
      await dap.request("configurationDone");
      await dap.event("stopped");
      await raw.command(`reg PC ${loop.addr.toString(16)}`);
      const src = { path: path.join(dir, ex.source) };
      const set = await dap.request("setBreakpoints", { source: src, breakpoints: [{ line: ex.line }] });
      assert.equal(set.breakpoints[0].verified, true, set.breakpoints[0].message);
      await dap.request("continue", { threadId: 1 });
      const hit = await dap.event("stopped");
      assert.equal(hit.reason, "breakpoint");
      const { stackFrames } = await dap.request("stackTrace", { threadId: 1 });
      assert.equal(stackFrames[0].line, ex.line);
      assert.equal(stackFrames[0].source.name, ex.source);
      await dap.request("disconnect", {});
    });
  });
}
