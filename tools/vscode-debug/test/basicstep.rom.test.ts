import assert from "node:assert/strict";
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { after, before, describe, it } from "node:test";

import { AcornSession } from "../src/adapter.js";
import { Client } from "../src/client.js";
import { DapClient, HostServer, SERVER, asset, enterBasic } from "./support.js";

const mos = asset("modelb_mos_rom");
const ROMS: [string, string | undefined][] = [
  ["BASIC II", asset("basic2_rom")],
  ["BASIC IV", asset("roms_bbc_shared_basic4_1984_acorn_rom")],
  ["BASIC48", asset("roms_bbc_master_basic48_1986_acorn_rom")],
];
const PROGRAM = [
  "10 A%=1",
  "20 PROCp",
  "30 GOSUB 100",
  "40 X=FNf",
  "50 END",
  "60 DEF PROCp",
  "70 LOCAL q%",
  "80 q%=1:PROCq",
  "90 ENDPROC",
  "100 A%=2:RETURN",
  "110 DEF FNf",
  "120 =3",
  "130 DEF PROCq",
  "140 A%=3",
  "150 ENDPROC",
  "",
].join("\n");

for (const [label, rom] of ROMS) {
  describe(`${label} line stepping`, { skip: !fs.existsSync(SERVER) || !mos || !rom, timeout: 120000 }, () => {
    const server = new HostServer();
    let dir = "";
    let file = "";
    let raw: Client;
    let dap: DapClient;

    /** Run to a breakpoint on `number`, as a fresh RUN. */
    async function runTo(number: number): Promise<void> {
      const row = PROGRAM.split("\n").findIndex((l) => l.startsWith(`${number} `)) + 1;
      // Let the previous run reach the prompt before arming the next breakpoint.
      await dap.request("continue", { threadId: 1 }).catch(() => undefined);
      await new Promise((r) => setTimeout(r, 1500));
      await dap.request("setBreakpoints", { source: { path: file }, breakpoints: [{ line: row }] });
      for (let attempt = 0; ; attempt++) {
        try {
          await raw.command("basic line RUN");
          break;
        } catch (error) {
          if (attempt > 40) {
            throw error;
          }
          await new Promise((r) => setTimeout(r, 250));
        }
      }
      await dap.event("stopped", 30000);
      await dap.request("setBreakpoints", { source: { path: file }, breakpoints: [] });
    }

    /** The BASIC frames of the stop, outermost last. */
    async function where(): Promise<string[]> {
      const frames = (await dap.request("stackTrace", { threadId: 1 })).stackFrames;
      return frames.map((f: { name: string }) => f.name).filter((n: string) => /^(BASIC|GOSUB|PROC|FN)/.test(n));
    }

    /** Breakpoints armed on the machine, user and temporary. */
    async function bpCount(): Promise<number> {
      const list = (await raw.payload("bp list")).toString();
      return list.split("\n").filter((l) => l.includes("id=")).length;
    }

    async function step(command: "next" | "stepIn" | "stepOut"): Promise<string> {
      await dap.request(command, { threadId: 1 });
      const stop = await dap.event("stopped", 30000);
      assert.equal(stop.reason, "step");
      return (await where())[0];
    }

    before(async () => {
      await server.start("pw", ["--os", mos!, "--rom", `15:${rom}`, "--speed", "5"]);
      dir = fs.mkdtempSync(path.join(os.tmpdir(), "acorn-bas-"));
      file = path.join(dir, "steps.bas");
      fs.writeFileSync(file, PROGRAM);
      raw = await Client.connect("127.0.0.1", server.port, "pw");
      await new Promise((r) => setTimeout(r, 2500));
      for (const line of PROGRAM.split("\n").filter((l) => l !== "")) {
        await enterBasic(raw, line);
      }
      dap = new DapClient(new AcornSession());
      await dap.request("initialize", { adapterID: "acorn-pi", pathFormat: "path" });
      await dap.request("attach", { host: "127.0.0.1", port: server.port, password: "pw", stopOnAttach: false });
      await dap.event("initialized");
      await dap.request("configurationDone");
    });

    after(() => {
      raw.close();
      server.stop();
      fs.rmSync(dir, { recursive: true, force: true });
    });

    it("steps over a PROC, a GOSUB and an FN a line at a time", async () => {
      await runTo(10);
      const seen = [(await where())[0]];
      for (let i = 0; i < 4; i++) {
        seen.push(await step("next"));
      }
      assert.deepEqual(seen, ["BASIC line 10", "BASIC line 20", "BASIC line 30", "BASIC line 40", "BASIC line 50"]);
    });

    it("steps into a PROC, over its LOCAL, and out of it", async () => {
      await runTo(20);
      assert.equal(await step("stepIn"), "BASIC line 70");
      assert.equal(await step("next"), "BASIC line 80");
      assert.equal(await step("stepIn"), "BASIC line 140");
      const stack = await where();
      assert.match(stack[1], /^PROC called from line 80/);
      assert.equal(await step("stepOut"), "BASIC line 90");
      assert.equal(await step("next"), "BASIC line 30");
    });

    it("shows a GOSUB in the call stack and steps out of it", async () => {
      await runTo(100);
      assert.deepEqual((await where()).slice(0, 2), ["BASIC line 100", "GOSUB from line 30"]);
      const armed = await bpCount();
      const after = await step("stepOut");
      assert.equal(after, "BASIC line 40");
      assert.equal(await bpCount(), armed);
    });

    it("steps out of an FN and of a nested PROC", async () => {
      await runTo(120);
      let armed = await bpCount();
      assert.equal(await step("stepOut"), "BASIC line 50");
      assert.equal(await bpCount(), armed);
      await runTo(150);
      armed = await bpCount();
      assert.equal(await step("stepOut"), "BASIC line 90");
      assert.equal(await bpCount(), armed);
    });

    it("refuses to step out at the top level and stays stopped", async () => {
      await runTo(10);
      const armed = await bpCount();
      await dap.request("stepOut", { threadId: 1 });
      await dap.event("stopped", 30000);
      assert.equal((await where())[0], "BASIC line 10");
      assert.equal(await bpCount(), armed);
      await dap.request("continue", { threadId: 1 });
    });

    it("removes a step breakpoint when disconnected mid-step", async () => {
      await runTo(50);
      const before = await bpCount();
      // Stepping over END never reaches another line.
      await dap.request("next", { threadId: 1 });
      await new Promise((r) => setTimeout(r, 1500));
      assert.equal(await bpCount(), before + 1);
      await dap.request("disconnect", {});
      assert.equal(await bpCount(), 0);
    });
  });
}
