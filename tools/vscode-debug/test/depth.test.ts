import assert from "node:assert/strict";
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { after, before, describe, it } from "node:test";

import { AcornSession } from "../src/adapter.js";
import { Client, fields } from "../src/client.js";
import { DapClient, HostServer, SERVER } from "./support.js";

const PASSWORD = "swordfish1";
const DBG = [
  "version\tmajor=2,minor=0",
  'file\tid=0,name="prog.s",size=1,mtime=0x1,mod=0',
  'seg\tid=0,name="CODE",start=0x001000,size=0x20,addrsize=absolute,type=ro',
  "span\tid=0,seg=0,start=0,size=2,type=1",
  "span\tid=1,seg=0,start=5,size=3,type=1",
  "span\tid=2,seg=0,start=16,size=2,type=1",
  "line\tid=0,file=0,line=10,type=1,span=0",
  "line\tid=1,file=0,line=12,type=1,span=1",
  "line\tid=2,file=0,line=20,type=1,span=2",
  'sym\tid=0,name="start",addrsize=absolute,scope=0,def=0,ref=0,val=0x1000,seg=0,type=lab',
  'sym\tid=1,name="loop",addrsize=absolute,scope=0,def=0,ref=0,val=0x1005,seg=0,type=lab',
  'sym\tid=2,name="sub",addrsize=absolute,scope=0,def=0,ref=0,val=0x1010,seg=0,type=lab',
  "",
].join("\n");

describe("debugging depth", { skip: !fs.existsSync(SERVER) }, () => {
  const server = new HostServer();
  let dir = "";
  let dap: DapClient;
  let raw: Client;
  let caps: any;
  const src = { path: "/work/prog.s" };

  before(async () => {
    await server.start(PASSWORD);
    dir = fs.mkdtempSync(path.join(os.tmpdir(), "acorn-depth-"));
    fs.writeFileSync(path.join(dir, "prog.dbg"), DBG);
    raw = await Client.connect("127.0.0.1", server.port, PASSWORD);
    dap = new DapClient(new AcornSession());
    caps = await dap.request("initialize", { adapterID: "acorn-pi", pathFormat: "path", linesStartAt1: true, columnsStartAt1: true });
    await dap.request("attach", {
      host: "127.0.0.1",
      port: server.port,
      password: PASSWORD,
      symbols: [path.join(dir, "prog.dbg")],
      stopOnAttach: true,
    });
    await dap.event("initialized");
    await dap.request("configurationDone");
    await dap.event("stopped");
    await raw.command("poke 1000 A9 05 20 10 10 4C 05 10");
    await raw.command("poke 1010 A2 07 60");
    await raw.command("reg PC 1000");
  });

  after(() => {
    raw.close();
    server.stop();
    fs.rmSync(dir, { recursive: true, force: true });
  });

  it("advertises logpoints, goto, terminate and completions", async () => {
    assert.equal(caps.supportsLogPoints, true);
    assert.equal(caps.supportsGotoTargetsRequest, true);
    assert.equal(caps.supportsCompletionsRequest, true);
    assert.equal(caps.supportsTerminateRequest, true);
  });

  it("completes labels and registers", async () => {
    const { targets } = await dap.request("completions", { text: "peek su", column: 8 });
    assert.deepEqual(targets.map((t: any) => t.label), ["sub"]);
    assert.equal(targets[0].start, 5);
    assert.equal(targets[0].length, 2);
    const none = await dap.request("completions", { text: "", column: 1 });
    assert.equal(none.targets.length, 0);
  });

  it("jumps to a source line without running", async () => {
    const { targets } = await dap.request("gotoTargets", { source: src, line: 12 });
    assert.equal(targets.length, 1);
    await dap.request("goto", { threadId: 1, targetId: targets[0].id });
    assert.equal((await dap.event("stopped")).reason, "goto");
    assert.equal(fields(await raw.command("regs full")).pc, "1005");
    await raw.command("reg PC 1000");
  });

  it("prints a logpoint and runs on", async () => {
    const set = await dap.request("setBreakpoints", {
      source: src,
      breakpoints: [{ line: 20, logMessage: "sub: A={A} X={X}" }],
    });
    assert.equal(set.breakpoints[0].verified, true);
    await dap.request("continue", { threadId: 1 });
    const out = await dap.event("output");
    assert.match(out.output, /^sub: A=&5 X=&[0-9A-F]+\n$/);
    await new Promise((r) => setTimeout(r, 200));
    assert.equal(fields(await raw.command("status")).state, "running");
    assert.equal(dap.events.filter((e) => e.event === "stopped").length, 0);
    await dap.request("pause", { threadId: 1 });
    await dap.event("stopped");
  });

  it("watches a range, with a condition and a read access", async () => {
    await raw.command("poke 1020 A9 01 8D 03 20 AD 02 20 4C 20 10");
    const info = await dap.request("dataBreakpointInfo", { name: "&2002", bytes: 2 });
    assert.equal(info.dataId, "2002:2");
    const never = await dap.request("setDataBreakpoints", {
      breakpoints: [{ dataId: info.dataId, accessType: "write", condition: "A == 7" }],
    });
    assert.equal(never.breakpoints[0].verified, true);
    assert.match((await raw.payload("watch list")).toString(), /cond=A == 7/);
    await raw.command("reg PC 1020");
    await dap.request("continue", { threadId: 1 });
    await new Promise((r) => setTimeout(r, 300));
    assert.equal(dap.events.filter((e) => e.event === "stopped").length, 0);
    await dap.request("setDataBreakpoints", {
      breakpoints: [{ dataId: info.dataId, accessType: "write", condition: "A == 1" }],
    });
    const s = await dap.event("stopped");
    assert.equal(s.reason, "data breakpoint");
    assert.match(s.text, /^&2003 accessed/);
    const bad = await dap.request("setDataBreakpoints", {
      breakpoints: [{ dataId: info.dataId, accessType: "read", hitCondition: "3" }],
    });
    assert.equal(bad.breakpoints[0].verified, false);
    await dap.request("setDataBreakpoints", { breakpoints: [] });
  });

  it("arms the trace and reads it with labels", async () => {
    await raw.command("poke 1000 A9 05 20 10 10 4C 05 10");
    await raw.command("reg PC 1000");
    await dap.request("acornTrace", { action: "on" });
    await dap.request("stepIn", { threadId: 1, granularity: "instruction" });
    await dap.event("stopped");
    await dap.request("stepIn", { threadId: 1, granularity: "instruction" });
    await dap.event("stopped");
    const { lines, where } = await dap.request("acornTrace", { action: "get", count: 2 });
    assert.equal(lines.length, 2);
    assert.match(lines[0], /^1000  LDA #&05/);
    assert.deepEqual(where, ["start", "start+2"]);
    await dap.request("acornTrace", { action: "off" });
  });

  it("profiles through the adapter", async () => {
    await raw.command("poke 1000 A9 05 20 10 10 4C 05 10");
    await raw.command("reg PC 1000");
    await dap.request("acornProfile", { action: "on" });
    for (let i = 0; i < 3; i++) {
      await dap.request("stepIn", { threadId: 1, granularity: "instruction" });
      await dap.event("stopped");
    }
    await dap.request("acornProfile", { action: "off" });
    const got = await dap.request("acornProfile", { action: "get", count: 3 });
    assert.equal(got.total, 3);
    assert.equal(got.lines.length, 3);
    assert.equal(got.sources.length, 3);
    assert.match(got.lines[0], /^ *1 +33\.3%  1000  start/);
    await dap.request("acornProfile", { action: "clear" });
    assert.equal((await dap.request("acornProfile", { action: "get" })).total, 0);
  });

  it("shows the stack with return addresses and tells the editor memory changed", async () => {
    await raw.command("poke 1000 A9 05 20 10 10 4C 05 10");
    await raw.command("reg PC 1000");
    for (let i = 0; i < 2; i++) {
      await dap.request("stepIn", { threadId: 1, granularity: "instruction" });
      await dap.event("stopped");
    }
    const memory = await dap.event("memory");
    assert.deepEqual([memory.memoryReference, memory.count], ["0x0000", 0x10000]);
    const { scopes } = await dap.request("scopes", { frameId: 0 });
    const stack = scopes.find((x: any) => x.name === "Stack");
    const { variables } = await dap.request("variables", { variablesReference: stack.variablesReference });
    assert.equal(variables[0].value, "&1005 loop");
    assert.match(variables[0].memoryReference, /^0x01/);
  });

  it("reads the hardware registers when the target has them", async () => {
    const { groups } = await dap.request("acornHw", {});
    assert.deepEqual(groups.map((g: any) => g.title).slice(0, 2), ["System VIA (&FE40)", "User VIA (&FE60)"]);
    const paging = groups.find((g: any) => g.title.startsWith("Paging"));
    assert.ok(paging.rows.some((r: any) => r.name === "romsel"));
  });

  it("ends the session on terminate", async () => {
    await dap.request("terminate");
    await dap.event("terminated");
  });
});
