import assert from "node:assert/strict";
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { describe, it } from "node:test";

import { AcornSession } from "../src/adapter.js";
import { Client } from "../src/client.js";
import { DapClient } from "./support.js";

/*
 * Runs only under tools/qa/qemu_ctl.py, which boots the Pi image in QEMU and
 * names the forwarded control port and password in the environment.
 */
const port = parseInt(process.env.ACORN_CTL_PORT ?? "0", 10);
const password = process.env.ACORN_CTL_PASSWORD ?? "";

describe("adapter on the Pi image", { skip: port === 0 }, () => {
  it("attaches, steps, reads memory and lets the machine run on", async () => {
    const dap = new DapClient(new AcornSession());
    await dap.request("initialize", { adapterID: "acorn-pi", pathFormat: "path", linesStartAt1: true, columnsStartAt1: true });
    await dap.request("attach", { host: "127.0.0.1", port, password, stopOnAttach: true });
    await dap.event("initialized");
    await dap.request("configurationDone");
    assert.equal((await dap.event("stopped")).reason, "pause");

    const { stackFrames } = await dap.request("stackTrace", { threadId: 1 });
    const before = stackFrames[0].instructionPointerReference;
    await dap.request("stepIn", { threadId: 1, granularity: "instruction" });
    assert.equal((await dap.event("stopped")).reason, "step");
    const after = (await dap.request("stackTrace", { threadId: 1 })).stackFrames[0];
    assert.notEqual(after.instructionPointerReference, before);

    const mem = await dap.request("readMemory", { memoryReference: "0xC000", count: 16 });
    assert.equal(Buffer.from(mem.data, "base64").length, 16);
    const dis = await dap.request("disassemble", {
      memoryReference: after.instructionPointerReference, instructionOffset: -3, instructionCount: 6,
    });
    assert.equal(dis.instructions.length, 6);

    const bp = await dap.request("setInstructionBreakpoints", {
      breakpoints: [{ instructionReference: after.instructionPointerReference }],
    });
    assert.equal(bp.breakpoints[0].verified, true);
    await dap.request("disconnect", {});

    const check = await Client.connect("127.0.0.1", port, password);
    try {
      await new Promise((r) => setTimeout(r, 500));
      assert.match(await check.command("status"), /state=running/);
      assert.equal((await check.payload("bp list")).length, 0);
    } finally {
      check.close();
    }
  });

  it("launches: sends a disc, mounts it and boots", async () => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), "acorn-qemu-"));
    try {
      fs.writeFileSync(path.join(dir, "T.SSD"), Buffer.alloc(100 * 1024, 0));
      const dap = new DapClient(new AcornSession());
      await dap.request("initialize", { adapterID: "acorn-pi", pathFormat: "path", linesStartAt1: true, columnsStartAt1: true });
      await dap.request("launch", { host: "127.0.0.1", port, password, disc: path.join(dir, "T.SSD"), stopOnEntry: true });
      await dap.event("initialized");
      await dap.request("configurationDone");
      assert.equal((await dap.event("stopped")).reason, "entry");
      const check = await Client.connect("127.0.0.1", port, password);
      try {
        assert.match((await check.payload("machine info")).toString(), /disc0=discs\/T\.SSD/);
        await check.command("resume");
      } finally {
        check.close();
      }
      await dap.request("disconnect", {});
    } finally {
      fs.rmSync(dir, { recursive: true, force: true });
    }
  });
});
