import assert from "node:assert/strict";
import * as fs from "node:fs";
import { after, before, describe, it } from "node:test";

import { AcornSession } from "../src/adapter.js";
import { Client } from "../src/client.js";
import { DapClient, HostServer, SERVER } from "./support.js";

describe("BASIC variables in the debugger", { skip: !fs.existsSync(SERVER), timeout: 30000 }, () => {
  const server = new HostServer();
  let dap: DapClient;
  let raw: Client;

  before(async () => {
    await server.start("pw");
    raw = await Client.connect("127.0.0.1", server.port, "pw");
    dap = new DapClient(new AcornSession());
    await dap.request("initialize", { adapterID: "acorn-pi", pathFormat: "path" });
    await dap.request("attach", { host: "127.0.0.1", port: server.port, password: "pw", stopOnAttach: true });
    await dap.event("initialized");
    await dap.request("configurationDone");
    await dap.event("stopped");
    await raw.command("poke 0404 D2 04 00 00");
  });

  after(() => {
    raw.close();
    server.stop();
  });

  it("offers a BASIC scope with the integer variables", async () => {
    const frames = await dap.request("stackTrace", { threadId: 1 });
    const scopes = await dap.request("scopes", { frameId: frames.stackFrames[0].id });
    const scope = scopes.scopes.find((s: { name: string }) => s.name === "BASIC variables");
    assert.ok(scope);
    const vars = await dap.request("variables", { variablesReference: scope.variablesReference });
    assert.equal(vars.variables.find((v: { name: string }) => v.name === "A%").value, "1234");
  });

  it("shows a variable on hover", async () => {
    const hover = await dap.request("evaluate", { expression: "A%", context: "hover" });
    assert.equal(hover.result, "1234");
  });
});
