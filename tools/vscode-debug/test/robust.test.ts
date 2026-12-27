import assert from "node:assert/strict";
import * as fs from "node:fs";
import * as net from "node:net";
import { after, before, describe, it } from "node:test";

import { AcornSession } from "../src/adapter.js";
import { Client, LinkError } from "../src/client.js";
import { DapClient, FaultProxy, HostServer, SERVER, freePort } from "./support.js";

const PASSWORD = "swordfish1";

describe("client link faults", { skip: !fs.existsSync(SERVER), timeout: 30000 }, () => {
  const server = new HostServer();
  const clients: Client[] = [];
  const proxies: FaultProxy[] = [];

  before(() => server.start(PASSWORD));
  after(() => {
    clients.forEach((c) => c.close());
    proxies.forEach((p) => p.stop());
    server.stop();
  });

  async function through(): Promise<FaultProxy> {
    const proxy = new FaultProxy();
    await proxy.start(server.port);
    proxies.push(proxy);
    return proxy;
  }

  const linkKind = (kind: string) => (e: unknown) =>
    e instanceof LinkError && e.kind === kind;

  it("reports a refused connection with the address", async () => {
    const port = await freePort();
    await assert.rejects(
      Client.connect("127.0.0.1", port, PASSWORD),
      (e: unknown) =>
        e instanceof LinkError && e.kind === "refused" && e.message.includes(`127.0.0.1:${port}`),
    );
  });

  it("times out connecting to a host that never answers", async () => {
    const silent = net.createServer(() => undefined);
    await new Promise<void>((r) => silent.listen(0, "127.0.0.1", () => r()));
    const port = (silent.address() as net.AddressInfo).port;
    try {
      // The socket connects but never speaks: the login times out.
      await assert.rejects(
        Client.connect("127.0.0.1", port, PASSWORD, { commandTimeoutMs: 300, pingMs: 0 }),
        linkKind("timeout"),
      );
    } finally {
      silent.close();
    }
  });

  it("drops the link when a reply does not come", async () => {
    const proxy = await through();
    const c = await Client.connect("127.0.0.1", proxy.port, PASSWORD, {
      commandTimeoutMs: 300,
      pingMs: 0,
    });
    clients.push(c);
    const closed = new Promise<Error>((resolve) => c.once("close", resolve));
    proxy.silent = true;
    await assert.rejects(c.command("status"), linkKind("timeout"));
    assert.ok((await closed) instanceof LinkError);
    await assert.rejects(c.command("status"), linkKind("closed"));
  });

  it("rejects every waiting command when the link is reset", async () => {
    const proxy = await through();
    const c = await Client.connect("127.0.0.1", proxy.port, PASSWORD, { pingMs: 0 });
    clients.push(c);
    proxy.silent = true;
    const waiting = [c.command("status"), c.command("regs")];
    proxy.reset();
    for (const w of waiting) {
      await assert.rejects(w, (e: unknown) => e instanceof LinkError);
    }
  });

  it("notices a dead idle link by ping", async () => {
    const proxy = await through();
    const c = await Client.connect("127.0.0.1", proxy.port, PASSWORD, {
      commandTimeoutMs: 200,
      pingMs: 100,
    });
    clients.push(c);
    const closed = new Promise<Error>((resolve) => c.once("close", resolve));
    proxy.silent = true;
    const error = await closed;
    assert.ok(error instanceof LinkError && error.kind === "timeout");
  });

  it("works across a slow link", async () => {
    const proxy = await through();
    proxy.delayMs = 150;
    const c = await Client.connect("127.0.0.1", proxy.port, PASSWORD, {
      commandTimeoutMs: 2000,
      pingMs: 0,
    });
    clients.push(c);
    const t = Date.now();
    assert.match(await c.command("status"), /^ok model=/);
    assert.ok(Date.now() - t >= 150);
  });
});

describe("login against a target that hangs up", () => {
  it("explains a lockout", async () => {
    const closer = net.createServer((s) => s.destroy());
    await new Promise<void>((r) => closer.listen(0, "127.0.0.1", () => r()));
    const port = (closer.address() as net.AddressInfo).port;
    try {
      await assert.rejects(
        Client.connect("127.0.0.1", port, "x"),
        (e: unknown) => e instanceof LinkError && /locked out/.test(e.message),
      );
    } finally {
      closer.close();
    }
  });
});

describe("adapter against a target without a debugger", () => {
  it("refuses to attach and says what the target has", async () => {
    const stub = net.createServer((s) => {
      s.on("data", (d) => {
        for (const line of d.toString().split("\n").filter((l) => l !== "")) {
          s.write(line === "hello" ? "ok name=acorn-pi proto=1 caps=media\n" : "ok\n");
        }
      });
    });
    await new Promise<void>((r) => stub.listen(0, "127.0.0.1", () => r()));
    const port = (stub.address() as net.AddressInfo).port;
    const dap = new DapClient(new AcornSession());
    try {
      await dap.request("initialize", { adapterID: "acorn-pi", pathFormat: "path" });
      await assert.rejects(
        dap.request("attach", { host: "127.0.0.1", port }),
        /no debugger.*caps=media/,
      );
    } finally {
      stub.close();
    }
  });
});
