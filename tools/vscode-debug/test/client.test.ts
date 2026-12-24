import assert from "node:assert/strict";
import { ChildProcess, spawn } from "node:child_process";
import * as fs from "node:fs";
import * as net from "node:net";
import * as os from "node:os";
import * as path from "node:path";
import { after, before, describe, it } from "node:test";

import { Client, CtlError, fields } from "../src/client.js";

const SERVER = path.resolve(__dirname, "../../../../build/ctl-host-server");

function freePort(): Promise<number> {
  return new Promise((resolve) => {
    const s = net.createServer();
    s.listen(0, "127.0.0.1", () => {
      const port = (s.address() as net.AddressInfo).port;
      s.close(() => resolve(port));
    });
  });
}

async function waitListening(port: number): Promise<void> {
  for (let i = 0; i < 100; i++) {
    const ok = await new Promise<boolean>((resolve) => {
      const s = net.createConnection({ host: "127.0.0.1", port });
      s.once("connect", () => (s.destroy(), resolve(true)));
      s.once("error", () => resolve(false));
    });
    if (ok) {
      return;
    }
    await new Promise((r) => setTimeout(r, 50));
  }
  throw new Error("server did not start");
}

describe("client", { skip: !fs.existsSync(SERVER) }, () => {
  let proc: ChildProcess;
  let port = 0;
  let root = "";

  before(async () => {
    port = await freePort();
    root = fs.mkdtempSync(path.join(os.tmpdir(), "acorn-client-"));
    fs.writeFileSync(path.join(root, "hello.txt"), "hello card\n");
    proc = spawn(SERVER, [String(port), root, "--password", "swordfish1"], {
      stdio: "ignore",
    });
    await waitListening(port);
  });

  after(() => {
    proc.kill();
    fs.rmSync(root, { recursive: true, force: true });
  });

  it("parses key=value fields", () => {
    assert.deepEqual(fields("ok a=1 b=two c"), { a: "1", b: "two" });
  });

  it("refuses a wrong password and accepts the right one", async () => {
    await assert.rejects(
      Client.connect("127.0.0.1", port, "not-the-one"),
      (e: unknown) => e instanceof CtlError && e.code === 11,
    );
    const c = await Client.connect("127.0.0.1", port, "swordfish1");
    try {
      assert.match(await c.command("status"), /^ok model=modelb /);
    } finally {
      c.close();
    }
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
