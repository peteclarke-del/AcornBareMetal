import assert from "node:assert/strict";
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { after, before, describe, it } from "node:test";

import { Capabilities, capabilitiesOf } from "../src/caps.js";
import { Client } from "../src/client.js";
import {
  MachineStatus, buildSsd, closeMenu, ssdArgs, ejectDisc, hasSpeed, insertDisc, isSlow, machineInfo, protectDisc, readStatus, reset,
  setPaused, setSpeed, statusText, switchModel,
} from "../src/machine.js";
import { HostServer, SERVER } from "./support.js";

const status = (over: Partial<MachineStatus>): MachineStatus => ({
  model: "modelb", state: "running", fps: 50, throttled: false, menu: false, disc: ["", ""], tape: "", ...over,
});

describe("machine status text", () => {
  it("names the model, state and rate", () => {
    assert.equal(statusText(status({})), "BBC Model B running 50.0 fps");
    assert.equal(statusText(status({ model: "master128", state: "paused", fps: undefined })), "BBC Master 128 paused");
    assert.equal(statusText(status({ menu: true })), "BBC Model B menu open 50.0 fps");
  });

  it("flags a slow or throttled board", () => {
    assert.equal(isSlow(status({})), false);
    assert.equal(isSlow(status({ fps: 47.2 })), true);
    assert.equal(isSlow(status({ throttled: true })), true);
  });

  it("offers speed only when the target reports it", () => {
    assert.equal(hasSpeed(Capabilities.parse("ok caps=debug,media")), true);
    assert.equal(hasSpeed(Capabilities.parse("ok caps=debug,basic")), false);
  });

  it("sends the speed command and rejects unknown rates", async () => {
    const sent: string[] = [];
    const client = { command: async (c: string) => (sent.push(c), "ok") } as unknown as Client;
    await setSpeed(client, "overclock", "4x");
    await setSpeed(client, "fastfwd", "unlimited");
    assert.deepEqual(sent, ["speed overclock 4x", "speed fastfwd unlimited"]);
    await assert.rejects(setSpeed(client, "overclock", "9x"));
  });
});

describe("building an SSD", () => {
  const tool = path.resolve(__dirname, "../../../../tools/make_ssd.py");

  it("builds an image from a folder with the repo tool", { skip: !fs.existsSync(tool) }, async () => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), "acorn-ssd-"));
    try {
      fs.writeFileSync(path.join(dir, "HELLO"), "hi");
      const out = path.join(os.tmpdir(), `acorn-${process.pid}.ssd`);
      await buildSsd(tool, dir, out, "run");
      const image = fs.readFileSync(out);
      fs.rmSync(out);
      assert.equal(image.length, 200 * 1024);
      assert.equal(image.subarray(8, 15).toString(), "HELLO  ");
    } finally {
      fs.rmSync(dir, { recursive: true, force: true });
    }
  });

  it("leaves the boot option to the tool unless given", () => {
    assert.deepEqual(ssdArgs("t.py", "dir", "out.ssd"), ["t.py", "dir", "out.ssd"]);
    assert.deepEqual(ssdArgs("t.py", "dir", "out.ssd", "run"), ["t.py", "dir", "out.ssd", "--boot", "run"]);
  });

  it("sets the boot option when the folder has a !BOOT", { skip: !fs.existsSync(tool) }, async () => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), "acorn-ssd-"));
    try {
      fs.writeFileSync(path.join(dir, "!BOOT"), "*RUN MAIN\r");
      const out = path.join(os.tmpdir(), `acorn-boot-${process.pid}.ssd`);
      await buildSsd(tool, dir, out);
      const image = fs.readFileSync(out);
      fs.rmSync(out);
      assert.equal((image[256 + 6] >> 4) & 3, 3);
    } finally {
      fs.rmSync(dir, { recursive: true, force: true });
    }
  });

  it("reports a name the disc cannot hold", { skip: !fs.existsSync(tool) }, async () => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), "acorn-ssd-"));
    try {
      fs.writeFileSync(path.join(dir, "TOOLONGNAME"), "x");
      await assert.rejects(() => buildSsd(tool, dir, path.join(dir, "o.ssd")), /TOOLONGNAME.*1 to 7/);
    } finally {
      fs.rmSync(dir, { recursive: true, force: true });
    }
  });

  it("says when the tool is missing", async () => {
    await assert.rejects(() => buildSsd("/nonexistent/make_ssd.py", "/tmp", "/tmp/x.ssd"), /set acornPi.discBuilder/);
  });
});

describe("machine control on the host server", { skip: !fs.existsSync(SERVER) }, () => {
  const server = new HostServer();
  let client: Client;
  let caps: Capabilities;
  let dir = "";

  before(async () => {
    await server.start("swordfish1");
    client = await Client.connect("127.0.0.1", server.port, "swordfish1");
    caps = await capabilitiesOf(client);
    dir = fs.mkdtempSync(path.join(os.tmpdir(), "acorn-machine-"));
  });

  after(() => {
    client.close();
    server.stop();
    fs.rmSync(dir, { recursive: true, force: true });
  });

  it("reads the status, pauses and resumes", async () => {
    let s = await readStatus(client);
    assert.equal(s.model, "modelb");
    await setPaused(client, true);
    await client.command("wait 500");
    s = await readStatus(client);
    assert.equal(s.state, "paused");
    await setPaused(client, false);
    assert.equal((await readStatus(client)).state, "running");
  });

  it("resets", async () => {
    await reset(client, "break");
    await reset(client, "power");
    await assert.rejects(() => reset(client, "nonsense" as any));
  });

  it("refuses a model switch without the config capability", async () => {
    await assert.rejects(() => switchModel(client, caps, "electron"), /no settings control/);
    await assert.rejects(
      () => switchModel(client, Capabilities.parse("ok caps=config"), "vic20"),
      /unknown model/,
    );
  });

  it("refuses a menu close when no menu exists", async () => {
    await assert.rejects(() => closeMenu(client));
  });

  it("refuses a file that is not a disc image", async () => {
    const txt = path.join(dir, "notes.txt");
    fs.writeFileSync(txt, "x");
    await assert.rejects(() => insertDisc(client, txt, 0, true), /not a disc image/);
  });

  it("mounts, protects and ejects a disc from the workspace", async () => {
    const ssd = path.join(dir, "test.ssd");
    fs.writeFileSync(ssd, Buffer.alloc(100 * 1024));
    const card = await insertDisc(client, ssd, 0, true);
    assert.equal(card, "discs/test.ssd");
    assert.match((await machineInfo(client)).disc0 ?? "", /test\.ssd/);
    await protectDisc(client, 0, true);
    assert.equal((await machineInfo(client)).protect0, "1");
    await ejectDisc(client, 0);
    assert.equal((await machineInfo(client)).disc0 ?? "", "");
  });
});
