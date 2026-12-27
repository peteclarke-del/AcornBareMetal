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

describe("adapter session over a faulty link", { skip: !fs.existsSync(SERVER), timeout: 30000 }, () => {
  const server = new HostServer();
  let proxy: FaultProxy;
  let dap: DapClient;

  before(async () => {
    await server.start(PASSWORD);
    proxy = new FaultProxy();
    await proxy.start(server.port);
    dap = new DapClient(new AcornSession());
    await dap.request("initialize", { adapterID: "acorn-pi", pathFormat: "path" });
    await dap.request("attach", {
      host: "127.0.0.1",
      port: proxy.port,
      password: PASSWORD,
      stopOnAttach: true,
      reconnect: false,
    });
    await dap.event("initialized");
    await dap.request("configurationDone");
    await dap.event("stopped");
  });

  after(() => {
    proxy.stop();
    server.stop();
  });

  it("explains a busy machine when a read is refused", async () => {
    proxy.busy = /^regs/;
    await assert.rejects(dap.request("stackTrace", { threadId: 1 }), /menu open/);
    proxy.busy = undefined;
  });

  it("retries a read that is briefly busy", async () => {
    let seen = 0;
    proxy.busy = /^peek/;
    setTimeout(() => (proxy.busy = undefined), 300);
    const body = await dap.request("readMemory", { memoryReference: "0x1000", count: 4 });
    seen = body.data.length;
    assert.ok(seen > 0);
  });

  it("shows the machine stopped again when a step is refused", async () => {
    proxy.busy = /^stepover/;
    await dap.request("next", { threadId: 1 });
    const out = await dap.event("output");
    assert.match(out.output, /menu open/);
    await dap.event("stopped");
    proxy.busy = undefined;
  });

  it("ends the session with the cause when the link is lost", async () => {
    proxy.silent = true;
    await dap.request("next", { threadId: 1 });
    proxy.reset();
    const out = await dap.event("output");
    assert.equal(out.category, "stderr");
    assert.match(out.output, /127\.0\.0\.1/);
    await dap.event("terminated");
  });
});

describe("reconnect", { skip: !fs.existsSync(SERVER), timeout: 30000 }, () => {
  const server = new HostServer();
  let proxy: FaultProxy;
  let dap: DapClient;
  let raw: Client;

  before(async () => {
    await server.start(PASSWORD);
    proxy = new FaultProxy();
    await proxy.start(server.port);
    raw = await Client.connect("127.0.0.1", server.port, PASSWORD);
    dap = new DapClient(new AcornSession());
    await dap.request("initialize", { adapterID: "acorn-pi", pathFormat: "path" });
    await dap.request("attach", {
      host: "127.0.0.1",
      port: proxy.port,
      password: PASSWORD,
      stopOnAttach: true,
      reconnectDelaysMs: [50, 100, 200, 400],
    });
    await dap.event("initialized");
    await dap.request("configurationDone");
    await dap.event("stopped");
    await dap.request("setInstructionBreakpoints", {
      breakpoints: [{ instructionReference: "0x1000" }],
    });
  });

  after(() => {
    raw.close();
    proxy.stop();
    server.stop();
  });

  async function reconnected(): Promise<string> {
    for (;;) {
      const out = await dap.event("output");
      if (/^Reconnected/.test(out.output)) {
        return out.output;
      }
    }
  }

  it("keeps the breakpoints across a dropped connection", async () => {
    proxy.reset();
    assert.doesNotMatch(await reconnected(), /restarted/);
    assert.match((await raw.payload("bp list")).toString(), /addr=1000/);
  });

  it("sets the breakpoints again when the target has lost them", async () => {
    const id = /id=(\d+) addr=1000/.exec((await raw.payload("bp list")).toString())![1];
    await raw.command(`bp del ${id}`);
    proxy.reset();
    assert.match(await reconnected(), /target had restarted, 1 breakpoints/);
    assert.match((await raw.payload("bp list")).toString(), /addr=1000/);
  });

  it("gives up with a message when the target stays away", async () => {
    await proxy.refuse();
    proxy.reset();
    for (;;) {
      const out = await dap.event("output");
      if (/^Gave up reconnecting/.test(out.output)) {
        break;
      }
    }
    await dap.event("terminated");
  });
});
