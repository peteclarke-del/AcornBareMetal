import assert from "node:assert/strict";
import * as fs from "node:fs";
import { after, before, describe, it } from "node:test";

import { Client, LinkError } from "../src/client.js";
import { ScreenFeed, ScreenFrame, screenText } from "../src/screen.js";
import { FaultProxy, HostServer, SERVER, showMode0 } from "./support.js";

const PASSWORD = "swordfish1";
const PNG = Buffer.from([0x89, 0x50, 0x4e, 0x47]);

describe("screen feed", { skip: !fs.existsSync(SERVER), timeout: 30000 }, () => {
  const server = new HostServer();
  let proxy: FaultProxy;
  const feeds: ScreenFeed[] = [];

  before(async () => {
    await server.start(PASSWORD);
    const setup = await Client.connect("127.0.0.1", server.port, PASSWORD);
    await showMode0(setup);
    setup.close();
    proxy = new FaultProxy();
    await proxy.start(server.port);
  });
  after(() => {
    feeds.forEach((f) => f.stop());
    proxy.stop();
    server.stop();
  });

  function feed(intervalMs: number, port = server.port) {
    const frames: ScreenFrame[] = [];
    const statuses: string[] = [];
    const f = new ScreenFeed({
      connect: () => Client.connect("127.0.0.1", port, PASSWORD, { commandTimeoutMs: 1500, pingMs: 0 }),
      onFrame: (x) => frames.push(x),
      onStatus: (t) => statuses.push(t),
      intervalMs,
    });
    feeds.push(f);
    return { f, frames, statuses };
  }

  async function until(test: () => boolean, ms = 5000): Promise<void> {
    const end = Date.now() + ms;
    while (!test()) {
      assert.ok(Date.now() < end, "timed out");
      await new Promise((r) => setTimeout(r, 20));
    }
  }

  it("delivers PNG frames with their size", async () => {
    const { f, frames } = feed(50);
    f.start();
    await until(() => frames.length >= 3);
    f.stop();
    assert.deepEqual(frames[0].png.subarray(0, 4), PNG);
    assert.ok(frames[0].width > 0 && frames[0].height > 0);
  });

  it("does not capture a paused machine again", async () => {
    const raw = await Client.connect("127.0.0.1", server.port, PASSWORD);
    await raw.command("pause");
    const { f, frames } = feed(30);
    f.start();
    await until(() => frames.length >= 1);
    await new Promise((r) => setTimeout(r, 600));
    assert.equal(frames.length, 1);
    f.refresh();
    await until(() => frames.length >= 2);
    f.stop();
    await raw.command("resume");
    raw.close();
  });

  it("reads the screen text", async () => {
    const text = await screenText(() => Client.connect("127.0.0.1", server.port, PASSWORD));
    assert.equal(typeof text, "string");
  });

  it("keeps trying when the link drops and reports it", async () => {
    const { f, frames, statuses } = feed(30, proxy.port);
    f.start();
    await until(() => frames.length >= 1);
    proxy.reset();
    await until(() => statuses.some((s) => /Retrying/.test(s)));
    const seen = frames.length;
    await until(() => frames.length > seen, 8000);
    f.stop();
  });
});

describe("screen feed login failure", () => {
  it("stops on a wrong password instead of retrying", async () => {
    let tries = 0;
    const statuses: string[] = [];
    const f = new ScreenFeed({
      connect: async () => {
        tries++;
        throw new LinkError("auth", "wrong password for pi:6500");
      },
      onFrame: () => {},
      onStatus: (t) => statuses.push(t),
      intervalMs: 10,
    });
    f.start();
    await new Promise((r) => setTimeout(r, 300));
    f.stop();
    assert.equal(tries, 1);
    assert.match(statuses[0], /wrong password/);
  });
});
