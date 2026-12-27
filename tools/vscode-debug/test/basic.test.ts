import assert from "node:assert/strict";
import * as fs from "node:fs";
import { after, before, describe, it } from "node:test";

import { newProgram, putBasic, runProgram, sendBasic, stopAtPrompt, stopProgram } from "../src/basic.js";
import { Client } from "../src/client.js";
import { HostServer, SERVER } from "./support.js";

describe("basic", { skip: !fs.existsSync(SERVER) }, () => {
  const server = new HostServer();
  let client: Client;

  before(async () => {
    await server.start("swordfish1");
    client = await Client.connect("127.0.0.1", server.port, "swordfish1");
  });

  after(() => {
    client.close();
    server.stop();
  });

  it("stops a machine that polls inside the MOS ROM", async () => {
    assert.equal(await stopAtPrompt(client), true);
    assert.match(await client.command("status"), /state=paused/);
  });

  it("leaves a running machine alone when no BASIC program is there", async () => {
    await client.command("resume");
    await assert.rejects(putBasic(client, Buffer.from("10END\n"), false), /not at its prompt/);
    assert.match(await client.command("status"), /state=running/);
  });

  it("loads into a stopped machine", async () => {
    await client.command("pause");
    await client.command("wait 500");
    await client.command("poke 18 0E");
    await client.command("poke 06 00 80");
    await client.command("poke 480 FF FF");
    const done = await putBasic(client, Buffer.from("10END\n"), false);
    assert.equal(done.page, "0E00");
    assert.match(await client.command("status"), /state=paused/);
  });

  it("types a listing line by line", async () => {
    await client.command("resume");
    await sendBasic(client, '10PRINT "A"\n20END\n', true);
  });

  it("runs, clears and stops a program with keys", async () => {
    await runProgram(client);
    await stopProgram(client);
    await newProgram(client);
    assert.match(await client.command("status"), /state=running/);
  });
});
