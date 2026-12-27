import assert from "node:assert/strict";
import * as fs from "node:fs";
import * as path from "node:path";
import { after, before, describe, it } from "node:test";

import { Client, CtlError, LinkError, fields } from "../src/client.js";
import { HostServer, SERVER } from "./support.js";

describe("client", { skip: !fs.existsSync(SERVER) }, () => {
  const server = new HostServer();
  let port = 0;
  let root = "";

  before(async () => {
    await server.start("swordfish1");
    port = server.port;
    root = server.root;
    fs.writeFileSync(path.join(root, "hello.txt"), "hello card\n");
  });

  after(() => server.stop());

  it("parses key=value fields", () => {
    assert.deepEqual(fields("ok a=1 b=two c"), { a: "1", b: "two" });
  });

  it("refuses a wrong password and accepts the right one", async () => {
    await assert.rejects(
      Client.connect("127.0.0.1", port, "not-the-one"),
      (e: unknown) => e instanceof LinkError && e.kind === "auth" && /wrong password/.test(e.message),
    );
    const c = await Client.connect("127.0.0.1", port, "swordfish1");
    try {
      assert.match(await c.command("status"), /^ok model=modelb /);
    } finally {
      c.close();
    }
  });

  it("says a password is needed when none is given", async () => {
    await assert.rejects(
      Client.connect("127.0.0.1", port),
      (e: unknown) => e instanceof LinkError && e.kind === "auth" && /needs a password/.test(e.message),
    );
  });

  it("answers pipelined commands in order and reads payloads", async () => {
    const c = await Client.connect("127.0.0.1", port, "swordfish1");
    try {
      const [ping, data, size] = await Promise.all([
        c.command("ping"),
        c.payload("get hello.txt"),
        c.command("stat hello.txt"),
      ]);
      assert.equal(ping, "ok");
      assert.equal(data.toString(), "hello card\n");
      assert.equal(fields(size).size, "11");
      await assert.rejects(
        c.command("stat missing.txt"),
        (e: unknown) => e instanceof CtlError && e.code === 7,
      );
    } finally {
      c.close();
    }
  });

  it("uploads a file", async () => {
    const c = await Client.connect("127.0.0.1", port, "swordfish1");
    try {
      const reply = await c.upload("put up.txt 4", Buffer.from([1, 2, 3, 4]));
      assert.match(reply, /^ok size=4 /);
      assert.deepEqual(fs.readFileSync(path.join(root, "up.txt")), Buffer.from([1, 2, 3, 4]));
    } finally {
      c.close();
    }
  });

  it("delivers events apart from replies", async () => {
    const c = await Client.connect("127.0.0.1", port, "swordfish1");
    try {
      const events: string[] = [];
      c.on("event", (line: string) => events.push(line));
      await c.command("events on");
      await c.command("pause");
      for (let i = 0; i < 100 && events.length === 0; i++) {
        await new Promise((r) => setTimeout(r, 20));
      }
      assert.match(events[0], /^! stopped reason=pause pc=/);
      await c.command("resume");
    } finally {
      c.close();
    }
  });
});
