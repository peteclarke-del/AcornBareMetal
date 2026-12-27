import assert from "node:assert/strict";
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { after, before, describe, it } from "node:test";

import { AcornSession } from "../src/adapter.js";
import { Client } from "../src/client.js";
import { DapClient, HostServer, SERVER } from "./support.js";

const PASSWORD = "swordfish1";

/*
 * 1000 LDA #5        prog.s line 10
 * 1002 JSR sub       line 11
 * 1005 loop JMP loop line 12
 * 1010 sub LDX #7    line 20
 * 1012 RTS           line 21
 */
const CODE = "A9 05 20 10 10 4C 05 10";
const SUB = "A2 07 60";
const DBG = [
  "version\tmajor=2,minor=0",
  'file\tid=0,name="prog.s",size=1,mtime=0x1,mod=0',
  'seg\tid=0,name="CODE",start=0x001000,size=0x20,addrsize=absolute,type=ro',
  "span\tid=0,seg=0,start=0,size=2,type=1",
  "span\tid=1,seg=0,start=2,size=3,type=1",
  "span\tid=2,seg=0,start=5,size=3,type=1",
  "span\tid=3,seg=0,start=16,size=2,type=1",
  "span\tid=4,seg=0,start=18,size=1,type=1",
  "line\tid=0,file=0,line=10,type=1,span=0",
  "line\tid=1,file=0,line=11,type=1,span=1",
  "line\tid=2,file=0,line=12,type=1,span=2",
  "line\tid=3,file=0,line=20,type=1,span=3",
  "line\tid=4,file=0,line=21,type=1,span=4",
  'sym\tid=0,name="start",addrsize=absolute,scope=0,def=0,ref=0,val=0x1000,seg=0,type=lab',
  'sym\tid=1,name="loop",addrsize=absolute,scope=0,def=0,ref=0,val=0x1005,seg=0,type=lab',
  'sym\tid=2,name="sub",addrsize=absolute,scope=0,def=0,ref=0,val=0x1010,seg=0,type=lab',
  "",
].join("\n");

describe("adapter", { skip: !fs.existsSync(SERVER) }, () => {
  const server = new HostServer();
  let dir = "";
  let dap: DapClient;
  let raw: Client;

  before(async () => {
    await server.start(PASSWORD);
    dir = fs.mkdtempSync(path.join(os.tmpdir(), "acorn-adapter-"));
    fs.writeFileSync(path.join(dir, "prog.dbg"), DBG);
    raw = await Client.connect("127.0.0.1", server.port, PASSWORD);
    dap = new DapClient(new AcornSession());
  });

  after(() => {
    raw.close();
    server.stop();
    fs.rmSync(dir, { recursive: true, force: true });
  });

  async function stopped(): Promise<any> {
    return dap.event("stopped");
  }

  async function restart(): Promise<void> {
    await raw.command("poke 1000 " + CODE);
    await raw.command("poke 1010 " + SUB);
    await raw.command("reg PC 1000");
  }

  it("attaches and stops on attach", async () => {
    const caps = await dap.request("initialize", { adapterID: "acorn-pi", pathFormat: "path", linesStartAt1: true, columnsStartAt1: true });
    assert.equal(caps.supportsFunctionBreakpoints, true);
    await dap.request("attach", {
      host: "127.0.0.1",
      port: server.port,
      password: PASSWORD,
      symbols: [path.join(dir, "prog.dbg")],
      stopOnAttach: true,
    });
    await dap.event("initialized");
    await dap.request("configurationDone");
    assert.equal((await stopped()).reason, "pause");
    const threads = await dap.request("threads");
    assert.equal(threads.threads.length, 1);
    await restart();
  });

  it("shows the frame, registers and flags", async () => {
    const { stackFrames } = await dap.request("stackTrace", { threadId: 1 });
    assert.equal(stackFrames[0].name, "start");
    assert.equal(stackFrames[0].line, 10);
    assert.equal(stackFrames[0].source.name, "prog.s");
    const { scopes } = await dap.request("scopes", { frameId: 0 });
    assert.deepEqual(scopes.map((s: any) => s.name), ["Registers", "Flags", "Zero page", "Symbols", "Stack", "BASIC variables"]);
    const regs = await dap.request("variables", { variablesReference: scopes[0].variablesReference });
    assert.equal(regs.variables[4].name, "PC");
    assert.equal(regs.variables[4].value, "&1000");
    const flags = await dap.request("variables", { variablesReference: scopes[1].variablesReference });
    assert.deepEqual(flags.variables.map((v: any) => v.name), ["N", "V", "B", "D", "I", "Z", "C"]);
    const zp = await dap.request("variables", { variablesReference: scopes[2].variablesReference });
    assert.equal(zp.variables.length, 256);
    const syms = await dap.request("variables", { variablesReference: scopes[3].variablesReference });
    assert.deepEqual(syms.variables.map((v: any) => v.name), ["start", "loop", "sub"]);
    assert.equal(syms.variables[0].value, "&A9 (&05A9)");
  });

  it("steps by line in, over and out", async () => {
    await dap.request("stepIn", { threadId: 1 });
    let s = await stopped();
    assert.equal(s.reason, "step");
    let { stackFrames } = await dap.request("stackTrace", { threadId: 1 });
    assert.equal(stackFrames[0].line, 11);
    await dap.request("stepIn", { threadId: 1 });
    await stopped();
    ({ stackFrames } = await dap.request("stackTrace", { threadId: 1 }));
    assert.equal(stackFrames[0].name, "sub");
    assert.equal(stackFrames[1].name, "start+2");
    assert.equal(stackFrames[1].presentationHint, "subtle");
    await dap.request("next", { threadId: 1 });
    await stopped();
    ({ stackFrames } = await dap.request("stackTrace", { threadId: 1 }));
    assert.equal(stackFrames[0].line, 21);
    await dap.request("stepOut", { threadId: 1 });
    await stopped();
    ({ stackFrames } = await dap.request("stackTrace", { threadId: 1 }));
    assert.equal(stackFrames[0].name, "loop");
  });

  it("stops at function, line and instruction breakpoints", async () => {
    await restart();
    const fn = await dap.request("setFunctionBreakpoints", { breakpoints: [{ name: "sub" }, { name: "nope" }] });
    assert.equal(fn.breakpoints[0].verified, true);
    assert.equal(fn.breakpoints[1].verified, false);
    const src = { path: "/work/prog.s" };
    const lines = await dap.request("setBreakpoints", { source: src, breakpoints: [{ line: 12 }, { line: 99 }] });
    assert.equal(lines.breakpoints[0].verified, true);
    assert.equal(lines.breakpoints[1].verified, false);
    const instr = await dap.request("setInstructionBreakpoints", {
      breakpoints: [{ instructionReference: "0x1002" }],
    });
    assert.equal(instr.breakpoints[0].verified, true);

    await dap.request("continue", { threadId: 1 });
    let s = await stopped();
    assert.equal(s.reason, "breakpoint");
    assert.deepEqual(s.hitBreakpointIds, [instr.breakpoints[0].id]);
    await dap.request("continue", { threadId: 1 });
    s = await stopped();
    assert.deepEqual(s.hitBreakpointIds, [fn.breakpoints[0].id]);
    await dap.request("continue", { threadId: 1 });
    s = await stopped();
    assert.deepEqual(s.hitBreakpointIds, [lines.breakpoints[0].id]);
  });

  it("honours conditions and hit counts", async () => {
    await dap.request("setFunctionBreakpoints", { breakpoints: [] });
    await dap.request("setInstructionBreakpoints", { breakpoints: [] });
    const src = { path: "/work/prog.s" };
    const bad = await dap.request("setBreakpoints", {
      source: src,
      breakpoints: [{ line: 12, condition: "nosuch == 1" }],
    });
    assert.equal(bad.breakpoints[0].verified, false);
    assert.match(bad.breakpoints[0].message, /unknown symbol nosuch/);
    const set = await dap.request("setBreakpoints", {
      source: src,
      breakpoints: [{ line: 21, condition: "X == 7" }],
    });
    assert.equal(set.breakpoints[0].verified, true);
    await restart();
    await dap.request("continue", { threadId: 1 });
    const s = await stopped();
    assert.deepEqual(s.hitBreakpointIds, [set.breakpoints[0].id]);
    const { stackFrames } = await dap.request("stackTrace", { threadId: 1 });
    assert.equal(stackFrames[0].line, 21);
    await dap.request("setBreakpoints", { source: src, breakpoints: [] });
  });

  it("evaluates expressions and edits registers", async () => {
    let r = await dap.request("evaluate", { expression: "start + 2", context: "watch" });
    assert.equal(r.result, "&1002 (4098)");
    r = await dap.request("evaluate", { expression: "sub", context: "hover" });
    assert.equal(r.result, "&A2 (&07A2)");
    assert.equal(r.memoryReference, "0x1010");
    r = await dap.request("evaluate", { expression: "peek sub 3", context: "repl" });
    assert.equal(r.result, "A20760");
    await raw.command("poke 06 34 12 18 0E");
    r = await dap.request("evaluate", { expression: "himem", context: "watch" });
    assert.equal(r.result, "&1234 (4660)");
    r = await dap.request("evaluate", { expression: "himem_hi + 1", context: "watch" });
    assert.equal(r.result, "&13 (19)");
    await assert.rejects(dap.request("evaluate", { expression: "himem + 1", context: "watch" }));
    r = await dap.request("evaluate", { expression: "find start 32 A20760", context: "repl" });
    assert.match(r.result, /^ok 1 1010/);
    r = await dap.request("evaluate", { expression: "trace on", context: "repl" });
    assert.equal(r.result, "ok");
    r = await dap.request("evaluate", { expression: "trace get 2", context: "repl" });
    assert.equal(typeof r.result, "string");
    await dap.request("evaluate", { expression: "trace off", context: "repl" });
    r = await dap.request("evaluate", { expression: "dis start 2", context: "repl" });
    assert.match(r.result, /^1000\tA9 05\tLDA #&05\n1002\t20 10 10\tJSR &1010$/);
    await assert.rejects(dap.request("evaluate", { expression: "nosuch", context: "watch" }));

    const { scopes } = await dap.request("scopes", { frameId: 0 });
    let set = await dap.request("setVariable", {
      variablesReference: scopes[0].variablesReference, name: "A", value: "&22" });
    assert.equal(set.value, "&22");
    set = await dap.request("setVariable", {
      variablesReference: scopes[1].variablesReference, name: "C", value: "true" });
    assert.equal(set.value, "true");
    set = await dap.request("setVariable", {
      variablesReference: scopes[2].variablesReference, name: "&10", value: "&5A" });
    assert.equal(set.value, "&5A");
    const regs = await dap.request("variables", { variablesReference: scopes[0].variablesReference });
    assert.equal(regs.variables[0].value, "&22");
    assert.equal(parseInt(regs.variables[5].value.slice(1), 16) & 1, 1);
    assert.equal(await raw.command("peek 10 1"), "5A");
  });

  it("stops on a data breakpoint", async () => {
    await raw.command("poke 1020 A9 01 8D 00 20 4C 20 10");
    const info = await dap.request("dataBreakpointInfo", { name: "&2000" });
    assert.equal(info.dataId, "2000:1");
    const set = await dap.request("setDataBreakpoints", {
      breakpoints: [{ dataId: info.dataId, accessType: "write" }],
    });
    assert.equal(set.breakpoints[0].verified, true);
    await raw.command("reg PC 1020");
    await dap.request("continue", { threadId: 1 });
    const s = await stopped();
    assert.equal(s.reason, "data breakpoint");
    assert.deepEqual(s.hitBreakpointIds, [set.breakpoints[0].id]);
    assert.match(s.text, /^&2000 accessed \(value &01\) by the instruction at &1022/);
    await dap.request("setDataBreakpoints", { breakpoints: [] });
  });

  it("disassembles forwards and backwards", async () => {
    const fwd = await dap.request("disassemble", {
      memoryReference: "0x1000", instructionOffset: 0, instructionCount: 3,
    });
    assert.deepEqual(
      fwd.instructions.map((i: any) => [i.address, i.instruction]),
      [["0x1000", "LDA #&05"], ["0x1002", "JSR &1010"], ["0x1005", "JMP &1005"]],
    );
    assert.equal(fwd.instructions[0].symbol, "start");
    assert.equal(fwd.instructions[0].line, 10);
    const back = await dap.request("disassemble", {
      memoryReference: "0x1005", instructionOffset: -2, instructionCount: 3,
    });
    assert.deepEqual(back.instructions.map((i: any) => i.address), ["0x1000", "0x1002", "0x1005"]);
    const both = await dap.request("disassemble", {
      memoryReference: "0x1002", offset: 0, instructionOffset: -1, instructionCount: 3,
    });
    assert.deepEqual(both.instructions.map((i: any) => i.address), ["0x1000", "0x1002", "0x1005"]);
    const ahead = await dap.request("disassemble", {
      memoryReference: "0x1000", instructionOffset: 1, instructionCount: 2,
    });
    assert.deepEqual(ahead.instructions.map((i: any) => i.address), ["0x1002", "0x1005"]);
  });

  it("reads and writes memory", async () => {
    const read = await dap.request("readMemory", { memoryReference: "0x1010", count: 3 });
    assert.equal(read.address, "0x1010");
    assert.equal(Buffer.from(read.data, "base64").toString("hex"), "a20760");
    const wrote = await dap.request("writeMemory", {
      memoryReference: "0x3000", offset: 2, data: Buffer.from([1, 2, 3]).toString("base64"),
    });
    assert.equal(wrote.bytesWritten, 3);
    assert.equal(await raw.command("peek 3002 3"), "010203");
    const wide = await dap.request("readMemory", { memoryReference: "0x2000", count: 5000 });
    assert.equal(Buffer.from(wide.data, "base64").length, 5000);
    await assert.rejects(dap.request("readMemory", { memoryReference: "zzz", count: 1 }));
  });

  it("pauses a running machine", async () => {
    await dap.request("continue", { threadId: 1 });
    await dap.request("pause", { threadId: 1 });
    assert.equal((await stopped()).reason, "pause");
  });

  it("runs to a label from the debug console and tests the ROM number", async () => {
    await restart();
    const out = await dap.request("evaluate", { expression: "run sub", context: "repl" });
    assert.match(out.result, /^ok/);
    assert.equal((await stopped()).reason, "breakpoint");
    const { stackFrames } = await dap.request("stackTrace", { threadId: 1 });
    assert.equal(stackFrames[0].name, "sub");
    const rom = await dap.request("evaluate", { expression: "ROM == ROM", context: "watch" });
    assert.match(rom.result, /\(1\)$/);
    await dap.request("pause", { threadId: 1 }).catch(() => undefined);
  });

  it("leaves the machine running and its breakpoints gone on disconnect", async () => {
    await dap.request("acornTrace", { action: "on" });
    await dap.request("disconnect", {});
    assert.match(await raw.command("status"), /state=running/);
    assert.equal((await raw.payload("bp list")).length, 0);
  });

  it("turns tracing off when the session ends", async () => {
    await raw.command("pause");
    await raw.command("wait 500");
    await raw.command("poke 1000 EA EA EA EA");
    await raw.command("reg PC 1000");
    await raw.command("step 2");
    await raw.command("wait 500");
    assert.equal((await raw.payload("trace get 8")).length, 0);
  });
});
