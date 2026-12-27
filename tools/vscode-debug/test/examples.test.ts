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
  /** A routine defined in an included file: its file, the line it starts on and its label. */
  include: { file: string; line: number; label: string };
  /** A line inside a macro that expands twice in the loop, when the tool maps macro lines. */
  macro?: { file: string; line: number };
}

const EXAMPLE_LIST: Example[] = [
    {
    name: "cc65", tools: ["ca65", "ld65"], symbols: "build/game.dbg", source: "main.s", line: 17,
    include: { file: "tick.inc", line: 2, label: "tick" }, macro: { file: "macros.inc", line: 3 },
  },
  {
    name: "beebasm", tools: ["beebasm"], symbols: "build/game.lbl", source: "main.asm", line: 18,
    include: { file: "tick.asm", line: 2, label: "tick" },
  },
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

    async function attach(): Promise<{ dap: DapClient; loop: number }> {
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
        sources: [ex.source, ex.include.file, ...(ex.macro ? [ex.macro.file] : [])],
        stopOnAttach: true,
      });
      await dap.event("initialized");
      await dap.request("configurationDone");
      await dap.event("stopped");
      await raw.command(`reg PC ${loop.addr.toString(16)}`);
      return { dap, loop: loop.addr };
    }

    it("stops on a source line of the built program", async () => {
      const { dap } = await attach();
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

    it("stops in an included file with its own name and line", async () => {
      const { dap } = await attach();
      const src = { path: path.join(dir, ex.include.file) };
      const set = await dap.request("setBreakpoints", { source: src, breakpoints: [{ line: ex.include.line }] });
      assert.equal(set.breakpoints[0].verified, true, set.breakpoints[0].message);
      await dap.request("continue", { threadId: 1 });
      const hit = await dap.event("stopped");
      assert.equal(hit.reason, "breakpoint");
      const { stackFrames } = await dap.request("stackTrace", { threadId: 1 });
      assert.equal(stackFrames[0].source.name, ex.include.file);
      assert.equal(stackFrames[0].line, ex.include.line);
      assert.equal(stackFrames[0].name, ex.include.label);
      assert.equal(stackFrames[1].name.startsWith("loop"), true);
      await dap.request("disconnect", {});
    });

    it("stops at each expansion of a macro", { skip: ex.macro === undefined }, async () => {
      const { dap } = await attach();
      const src = { path: path.join(dir, ex.macro!.file) };
      const set = await dap.request("setBreakpoints", { source: src, breakpoints: [{ line: ex.macro!.line }] });
      assert.equal(set.breakpoints[0].verified, true, set.breakpoints[0].message);
      const pcs = new Set<string>();
      for (let i = 0; i < 2; i++) {
        await dap.request("continue", { threadId: 1 });
        await dap.event("stopped");
        pcs.add((await raw.command("regs full")).split(" ").find((w) => w.startsWith("pc="))!);
      }
      assert.equal(pcs.size, 2, "the two expansions are two addresses");
      await dap.request("disconnect", {});
    });
  });
}
