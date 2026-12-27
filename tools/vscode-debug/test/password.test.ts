import assert from "node:assert/strict";
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { describe, it } from "node:test";

import { SecretStore, resolvePassword, resolveVerified, secretKey } from "../src/password.js";

class MemoryStore implements SecretStore {
  readonly map = new Map<string, string>();
  async get(key: string) {
    return this.map.get(key);
  }
  async store(key: string, value: string) {
    this.map.set(key, value);
  }
  async delete(key: string) {
    this.map.delete(key);
  }
}

const target = { host: "pi.local", port: 6500 };
const never = { ask: async () => assert.fail("prompted") };

describe("password sources", () => {
  it("takes the configuration first, then the file, then the environment", async () => {
    const file = path.join(fs.mkdtempSync(path.join(os.tmpdir(), "acorn-pw-")), "pw");
    fs.writeFileSync(file, "from-file\n");
    const env = { ACORN_PASSWORD: "from-env", OTHER: "named" };
    const store = new MemoryStore();
    assert.equal(await resolvePassword({ ...target, password: "cfg", passwordFile: file }, store, never, env), "cfg");
    assert.equal(await resolvePassword({ ...target, passwordFile: file }, store, never, env), "from-file");
    assert.equal(await resolvePassword(target, store, never, env), "from-env");
    assert.equal(await resolvePassword({ ...target, passwordEnv: "OTHER" }, store, never, env), "named");
  });

  it("says which file cannot be read", async () => {
    await assert.rejects(
      resolvePassword({ ...target, passwordFile: "/nonexistent/pw" }, new MemoryStore(), never, {}),
      /cannot read the password file \/nonexistent\/pw: ENOENT/,
    );
  });

  it("uses the stored password before asking", async () => {
    const store = new MemoryStore();
    store.map.set(secretKey(target), "kept");
    assert.equal(await resolvePassword(target, store, never, {}), "kept");
  });

  it("stores a typed password only when asked to", async () => {
    const store = new MemoryStore();
    const typed = (remember: boolean) => ({ ask: async () => ({ password: "typed", remember }) });
    assert.equal(await resolvePassword(target, store, typed(false), {}), "typed");
    assert.equal(store.map.size, 0);
    assert.equal(await resolvePassword(target, store, typed(true), {}), "typed");
    assert.equal(store.map.get("acorn.password:pi.local:6500"), "typed");
  });

  it("returns nothing when the prompt is cancelled", async () => {
    assert.equal(await resolvePassword(target, new MemoryStore(), { ask: async () => undefined }, {}), undefined);
  });
});

describe("verified password", () => {
  const refused = (e: unknown): boolean => e instanceof Error && e.message === "refused";
  const key = secretKey(target);

  it("forgets a stored password the target refuses and asks again", async () => {
    const store = new MemoryStore();
    store.map.set(key, "old");
    const asked: string[] = [];
    const prompt = { ask: async () => (asked.push("x"), { password: "new", remember: true }) };
    const got = await resolveVerified(
      target, store, prompt,
      async (pw) => { if (pw !== "new") { throw new Error("refused"); } },
      refused, {},
    );
    assert.equal(got, "new");
    assert.equal(asked.length, 1);
    assert.equal(store.map.get(key), "new");
  });

  it("does not touch a store when a configured password is refused", async () => {
    const store = new MemoryStore();
    store.map.set(key, "kept");
    await assert.rejects(
      resolveVerified({ ...target, password: "cfg" }, store, never, async () => { throw new Error("refused"); }, refused, {}),
      /refused/,
    );
    assert.equal(store.map.get(key), "kept");
  });

  it("passes other failures on", async () => {
    await assert.rejects(
      resolveVerified(target, new MemoryStore(), { ask: async () => ({ password: "p", remember: false }) },
        async () => { throw new Error("down"); }, refused, {}),
      /down/,
    );
  });
});
