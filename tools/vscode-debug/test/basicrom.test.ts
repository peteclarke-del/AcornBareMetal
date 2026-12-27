import assert from "node:assert/strict";
import { after, before, describe, it } from "node:test";

import { readBasicVariables } from "../src/basicvars.js";
import { Client } from "../src/client.js";
import { HostServer, asset, SERVER } from "./support.js";
import * as fs from "node:fs";

const os = asset("modelb_mos_rom");
const roms: [string, string | undefined][] = [
  ["BASIC II", asset("basic2_rom")],
  ["BASIC IV", asset("roms_bbc_shared_basic4_1984_acorn_rom")],
];

for (const [label, rom] of roms) {
  describe(`${label} variables in the real ROM`, { skip: !fs.existsSync(SERVER) || !os || !rom, timeout: 60000 }, () => {
    const server = new HostServer();
    let client: Client;

    before(async () => {
      await server.start("pw", ["--os", os!, "--rom", `15:${rom}`, "--speed", "5"]);
      client = await Client.connect("127.0.0.1", server.port, "pw");
      await new Promise((r) => setTimeout(r, 2500));
    });

    after(() => {
      client.close();
      server.stop();
    });

    async function enter(line: string): Promise<void> {
      await client.command(`basic line ${JSON.stringify(line)}`);
      await client.command("wait idle 10000", 15000);
      await new Promise((r) => setTimeout(r, 500));
    }

    it("reads what the program set", async () => {
      await enter("10 DEF PROCx:ENDPROC");
      await enter("11 DEF FNy=1");
      await enter("RUN");
      for (const line of [
        "A%=1234",
        "ALPHA%=9",
        'S$="HELLO"',
        "X=3.5",
        "DIM Q(3),E%(1,2)",
        "Q(2)=7.5",
        "P=FNy:PROCx",
      ]) {
        await enter(line);
      }
      await client.command("pause");
      await client.command("wait 500");
      const vars = await readBasicVariables(async (a, n) =>
        Buffer.from((await client.command(`peek ${a.toString(16)} ${n}`)).trim(), "hex"),
      );
      const by = (name: string) => vars.find((v) => v.name === name)?.value;
      assert.equal(by("A%"), "1234");
      assert.equal(by("ALPHA%"), "9");
      assert.equal(by("S$"), '"HELLO"');
      assert.equal(by("X"), "3.5");
      assert.equal(by("P"), "1");
      assert.equal(by("Q(3)"), "4 elements");
      assert.equal(by("E%(1,2)"), "6 elements");
      assert.match(by("PROCX") ?? "", /^&0E/);
      assert.match(by("FNY") ?? "", /^&0E/);
    });
  });
}
