import assert from "node:assert/strict";
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { after, before, describe, it } from "node:test";

import { AcornSession } from "../src/adapter.js";
import { DISPATCH_PATTERN_IV, lineAt, lineCondition } from "../src/basicdebug.js";
import { Client } from "../src/client.js";
import { DapClient, HostServer, SERVER, asset, enterBasic } from "./support.js";

const mos = asset("modelb_mos_rom");
const ROMS: [string, string | undefined][] = [
  ["BASIC II", asset("basic2_rom")],
];
const LISTING = ["10 A%=1:B%=2", "20 FOR I%=1 TO 3: A%=A%+1: NEXT", "30 PRINT A%", "40 END", ""].join("\n");

describe("line conditions", () => {
  const line = { number: 30, address: 0x0eab, length: 9 };
  it("match the pointer BASIC leaves at the first statement", () => {
    assert.equal(lineCondition(line), "@0A==1 && @0B==0xAE && @0C==0x0E");
    assert.equal(lineCondition(line, "line"), "@0A==4 && @0B==0xAB && @0C==0x0E");
  });
  it("find the line holding a pointer", () => {
    assert.equal(lineAt([line], 0x0eab)?.number, 30);
    assert.equal(lineAt([line], 0x0eb4), undefined);
  });
});

const IV = asset("roms_bbc_shared_basic4_1984_acorn_rom");
const IV48 = asset("roms_bbc_master_basic48_1986_acorn_rom");
const ROUTES = [
  "10 A%=1:GOTO 30",
  '20 PRINT "skipped":END',
  "30 GOSUB 100",
  "40 IF A%=2 THEN 60",
  '50 PRINT "no":END',
  "60 ON A% GOTO 70,80 ELSE 80",
  "70 END",
  "80 PROCp:A%=FNf",
  "90 END",
  "100 A%=2:RETURN",
  "110 DEF PROCp",
  "120 PRINT 1",
  "130 ENDPROC",
  "140 DEF FNf",
  "150 =3",
  "",
].join("\n");
/** The lines of ROUTES that start executing, in order. */
const ROUTE_ORDER = [10, 30, 100, 40, 60, 80, 120, 130, 150, 90];

for (const [label, rom] of [...ROMS, ["BASIC IV", IV], ["BASIC48", IV48]] as [string, string | undefined][]) {
  describe(`${label} line breakpoints on every route into a line`, { skip: !fs.existsSync(SERVER) || !mos || !rom, timeout: 90000 }, () => {
    const server = new HostServer();
    let dir = "";
    let file = "";
    let raw: Client;
    let dap: DapClient;

    before(async () => {
      await server.start("pw", ["--os", mos!, "--rom", `15:${rom}`, "--speed", "5"]);
      dir = fs.mkdtempSync(path.join(os.tmpdir(), "acorn-bas-"));
      file = path.join(dir, "routes.bas");
      fs.writeFileSync(file, ROUTES);
      raw = await Client.connect("127.0.0.1", server.port, "pw");
      await new Promise((r) => setTimeout(r, 2500));
      for (const line of ROUTES.split("\n").filter((l) => l !== "")) {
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

    it("stops once at the start of each line the program runs", async () => {
      const all = ROUTES.split("\n").filter((l) => l !== "").map((_, i) => ({ line: i + 1 }));
      const reply = await dap.request("setBreakpoints", { source: { path: file }, breakpoints: all });
      assert.ok(reply.breakpoints.every((b: { verified: boolean }) => b.verified));
      await raw.command("basic line RUN");
      const seen: number[] = [];
      for (let i = 0; i < ROUTE_ORDER.length; i++) {
        await dap.event("stopped", 20000);
        const frames = (await dap.request("stackTrace", { threadId: 1 })).stackFrames;
        seen.push(parseInt(/BASIC line (\d+)/.exec(frames[0].name)?.[1] ?? "0", 10));
        await dap.request("continue", { threadId: 1 });
      }
      assert.deepEqual(seen, ROUTE_ORDER);
    });
  });
}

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

describe("Master 128 system image", { skip: !asset("master128_system_rom") }, () => {
  it("holds a BASIC IV statement loop that the breakpoint pattern finds once", () => {
    const image = fs.readFileSync(asset("master128_system_rom")!);
    const hex = image.toString("hex").toUpperCase();
    const hits = [...hex.matchAll(new RegExp(DISPATCH_PATTERN_IV, "g"))].map((m) => m.index! / 2);
    assert.equal(hits.length, 1);
    // The end-of-line code enters the loop two bytes in, at the INC &0A.
    const loop = hits[0];
    const at = hex.indexOf("A004840A80");
    assert.ok(at >= 0 && at / 2 !== loop);
    const rel = image[at / 2 + 5];
    const target = at / 2 + 6 + (rel > 127 ? rel - 256 : rel);
    assert.equal(target, loop + 2);
  });
});
