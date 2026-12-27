import assert from "node:assert/strict";
import * as fs from "node:fs";
import { after, before, describe, it } from "node:test";

import { Client } from "../src/client.js";
import { Symbols } from "../src/symbols/index.js";
import { armTrace, disarmTrace, flagText, parseTrace, readTrace, traceLine } from "../src/trace.js";
import { HostServer, SERVER } from "./support.js";

describe("trace text", () => {
  it("parses entries and shows flags", () => {
    const [e] = parseTrace("1000 05 00 FF FD 85 00\n");
    assert.deepEqual([e.pc, e.a, e.y, e.p], [0x1000, 5, 0xff, 0x85]);
    assert.equal(flagText(0x85), "Nv-bdIzC");
    assert.equal(flagText(0x30), "nv-Bdizc");
  });

  it("formats a line", () => {
    const line = traceLine({ pc: 0x1000, a: 5, x: 0, y: 0, s: 0xfd, p: 0x24, rom: 0, text: "LDA #&05", where: "" });
    assert.equal(line, "1000  LDA #&05       A=05 X=00 Y=00 S=FD nv-bdIzc");
  });
});

describe("trace from the host server", { skip: !fs.existsSync(SERVER) }, () => {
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

  it("reads the instructions that ran with labels", async () => {
    await client.command("pause");
    await client.command("wait 500");
    await client.command("poke 1000 A9 05 A2 07 EA 4C 04 10");
    await client.command("reg PC 1000");
    await armTrace(client);
    await client.command("step 3");
    await client.command("wait 500");
    const symbols = new Symbols();
    symbols.addLabel({ name: "start", addr: 0x1000 });
    const entries = await readTrace(client, symbols, 3);
    await disarmTrace(client);
    assert.deepEqual(entries.map((e) => e.pc), [0x1000, 0x1002, 0x1004]);
    assert.deepEqual(entries.map((e) => e.text), ["LDA #&05", "LDX #&07", "NOP"]);
    assert.equal(entries[0].where, "start");
    assert.equal(entries[1].where, "start+2");
    assert.equal(entries[2].x, 7);
  });
});
