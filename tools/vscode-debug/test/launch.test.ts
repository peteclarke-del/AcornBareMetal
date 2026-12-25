import assert from "node:assert/strict";
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { after, before, describe, it } from "node:test";

import { AcornSession } from "../src/adapter.js";
import { Client } from "../src/client.js";
import { DapClient, HostServer, SERVER } from "./support.js";

const PASSWORD = "swordfish1";

describe("launch", { skip: !fs.existsSync(SERVER) }, () => {
  const server = new HostServer();
  let dir = "";
  let raw: Client;

  before(async () => {
    await server.start(PASSWORD);
    dir = fs.mkdtempSync(path.join(os.tmpdir(), "acorn-launch-"));
    fs.writeFileSync(path.join(dir, "game.ssd"), Buffer.alloc(100 * 1024, 7));
    fs.writeFileSync(path.join(dir, "data.bin"), "hello");
    raw = await Client.connect("127.0.0.1", server.port, PASSWORD);
  });

  after(() => {
    raw.close();
    server.stop();
    fs.rmSync(dir, { recursive: true, force: true });
  });

  async function start(extra: object): Promise<DapClient> {
    const dap = new DapClient(new AcornSession());
    await dap.request("initialize", { adapterID: "acorn-pi", pathFormat: "path", linesStartAt1: true, columnsStartAt1: true });
    await dap.request("launch", {
      host: "127.0.0.1",
      port: server.port,
      password: PASSWORD,
      ...extra,
    });
    await dap.event("initialized");
    return dap;
  }

  async function info(): Promise<Record<string, string>> {
    const text = (await raw.payload("machine info")).toString();
    return Object.fromEntries(text.split("\n").map((l) => l.split("=", 2)));
  }

  it("sends, mounts, resets and stops at the entry", async () => {
    const dap = await start({
      disc: path.join(dir, "game.ssd"),
      files: [{ local: path.join(dir, "data.bin"), card: "data/my data.bin" }],
      drive: 1,
      stopOnEntry: true,
    });
    await dap.request("configurationDone");
    assert.equal((await dap.event("stopped")).reason, "entry");
    assert.deepEqual(fs.readFileSync(path.join(server.root, "discs/game.ssd")), Buffer.alloc(100 * 1024, 7));
    assert.equal(fs.readFileSync(path.join(server.root, "data/my data.bin"), "utf8"), "hello");
    assert.equal((await info()).disc1, "discs/game.ssd");
    assert.match(await raw.command("status"), /state=paused/);
    await dap.request("disconnect", {});
  });

  it("restarts with the same files and runs", async () => {
    const dap = await start({ disc: path.join(dir, "game.ssd"), drive: 1 });
    await dap.request("configurationDone");
    await new Promise((r) => setTimeout(r, 200));
    assert.match(await raw.command("status"), /state=running/);
    await dap.request("restart", {});
    await new Promise((r) => setTimeout(r, 200));
    assert.match(await raw.command("status"), /state=running/);
    assert.equal((await info()).disc1, "discs/game.ssd");
    const out = dap.events.filter((e) => e.event === "output").map((e) => e.body.output).join("");
    assert.match(out, /unchanged discs\/game.ssd/);
    await dap.request("disconnect", {});
  });

  it("reports a disc the machine refuses", async () => {
    const dap = new DapClient(new AcornSession());
    await dap.request("initialize", { adapterID: "acorn-pi", pathFormat: "path", linesStartAt1: true, columnsStartAt1: true });
    fs.writeFileSync(path.join(dir, "bad.txt"), "x");
    await assert.rejects(
      dap.request("launch", {
        host: "127.0.0.1",
        port: server.port,
        password: PASSWORD,
        disc: path.join(dir, "bad.txt"),
      }),
      /err 2/,
    );
  });
});
