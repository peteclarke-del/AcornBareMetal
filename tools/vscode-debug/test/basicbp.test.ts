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
];
const LISTING = ["10 A%=1:B%=2", "20 FOR I%=1 TO 3: A%=A%+1: NEXT", "30 PRINT A%", "40 END", ""].join("\n");

const IV = asset("roms_bbc_shared_basic4_1984_acorn_rom");

describe("BASIC IV line breakpoints", { skip: !fs.existsSync(SERVER) || !mos || !IV, timeout: 60000 }, () => {
  it("are refused with the reason", async () => {
    const server = new HostServer();
    await server.start("pw", ["--os", mos!, "--rom", `15:${IV}`]);
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), "acorn-bas-"));
    const file = path.join(dir, "p.bas");
    fs.writeFileSync(file, "10 END\n");
    const dap = new DapClient(new AcornSession());
    try {
      await dap.request("initialize", { adapterID: "acorn-pi", pathFormat: "path" });
      await dap.request("attach", { host: "127.0.0.1", port: server.port, password: "pw", stopOnAttach: false });
      await dap.event("initialized");
      await dap.request("configurationDone");
      const reply = await dap.request("setBreakpoints", { source: { path: file }, breakpoints: [{ line: 1 }] });
      assert.equal(reply.breakpoints[0].verified, false);
      assert.match(reply.breakpoints[0].message, /BASIC IV is not supported/);
    } finally {
      server.stop();
      fs.rmSync(dir, { recursive: true, force: true });
    }
  });
});

for (const [label, rom] of ROMS.slice(0, 1)) {
describe(`${label} line breakpoints`, { skip: !fs.existsSync(SERVER) || !mos || !rom, timeout: 90000 }, () => {
  const server = new HostServer();
  let dir = "";
  let file = "";
  let raw: Client;
  let dap: DapClient;

  before(async () => {
    await server.start("pw", ["--os", mos!, "--rom", `15:${rom}`, "--speed", "5"]);
    dir = fs.mkdtempSync(path.join(os.tmpdir(), "acorn-bas-"));
    file = path.join(dir, "prog.bas");
    fs.writeFileSync(file, LISTING);
    raw = await Client.connect("127.0.0.1", server.port, "pw");
    await new Promise((r) => setTimeout(r, 2500));
    for (const line of LISTING.split("\n").filter((l) => l !== "")) {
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

  it("verifies numbered lines and rejects the others", async () => {
    const reply = await dap.request("setBreakpoints", {
      source: { path: file },
      breakpoints: [{ line: 3 }, { line: 5 }, { line: 1, condition: "A%=1" }],
    });
    assert.equal(reply.breakpoints[0].verified, true);
    assert.equal(reply.breakpoints[1].verified, false);
    assert.match(reply.breakpoints[1].message, /no BASIC line number/);
    assert.equal(reply.breakpoints[2].verified, false);
    assert.match(reply.breakpoints[2].message, /no condition/);
  });

  it("stops at the line, names it in the stack and shows the variables", async () => {
    await raw.command("basic line RUN");
    const stop = await dap.event("stopped", 20000);
    assert.equal(stop.reason, "breakpoint");
    const frames = (await dap.request("stackTrace", { threadId: 1 })).stackFrames;
    assert.equal(frames[0].name, "BASIC line 30");
    assert.equal(frames[0].source.path, file);
    assert.equal(frames[0].line, 3);
    const hover = await dap.request("evaluate", { expression: "A%", context: "hover" });
    assert.equal(hover.result, "4");
    await dap.request("continue", { threadId: 1 });
  });

  it("does not stop at a line that is not in the program", async () => {
    fs.writeFileSync(file, LISTING + "50 PRINT 1\n");
    const reply = await dap.request("setBreakpoints", { source: { path: file }, breakpoints: [{ line: 5 }] });
    assert.equal(reply.breakpoints[0].verified, false);
    assert.match(reply.breakpoints[0].message, /not in the program/);
  });
});
}
