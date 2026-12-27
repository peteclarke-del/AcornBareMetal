import assert from "node:assert/strict";
import { describe, it } from "node:test";

import { SecretStore, configPasswordKey, passwordRefusal, resolvePassword, resolveVerified, secretKey } from "../src/password.js";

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
  it("ignores the environment and takes no file or configuration", async () => {
    process.env.ACORN_PASSWORD = "from-env";
    try {
      const typed = { ask: async () => ({ password: "typed", remember: false }) };
      assert.equal(await resolvePassword(target, new MemoryStore(), typed), "typed");
    } finally {
      delete process.env.ACORN_PASSWORD;
    }
  });

  it("finds a password key in a launch configuration", () => {
    assert.equal(configPasswordKey({ host: "x" }), undefined);
    assert.equal(configPasswordKey({ password: "p" }), "password");
    assert.equal(configPasswordKey({ passwordFile: "f" }), "passwordFile");
    assert.equal(configPasswordKey({ passwordEnv: "E" }), "passwordEnv");
  });

  it("uses the stored password before asking", async () => {
    const store = new MemoryStore();
    store.map.set(secretKey(target), "kept");
    assert.equal(await resolvePassword(target, store, never), "kept");
  });

  it("stores a typed password only when asked to", async () => {
    const store = new MemoryStore();
    const typed = (remember: boolean) => ({ ask: async () => ({ password: "typed", remember }) });
    assert.equal(await resolvePassword(target, store, typed(false)), "typed");
    assert.equal(store.map.size, 0);
    assert.equal(await resolvePassword(target, store, typed(true)), "typed");
    assert.equal(store.map.get("acorn.password:pi.local:6500"), "typed");
  });

  it("refuses, saying what to do, when the prompt is cancelled", async () => {
    await assert.rejects(
      resolvePassword(target, new MemoryStore(), { ask: async () => undefined }),
      (e: Error) => e.message === passwordRefusal(target) && /Set control password/.test(e.message),
    );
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
      refused,
    );
    assert.equal(got, "new");
    assert.equal(asked.length, 1);
    assert.equal(store.map.get(key), "new");
  });

  it("does not store a typed password the target refuses", async () => {
    const store = new MemoryStore();
    await assert.rejects(
      resolveVerified(target, store, { ask: async () => ({ password: "bad", remember: false }) },
        async () => { throw new Error("refused"); }, refused),
      /refused/,
    );
    assert.equal(store.map.size, 0);
  });

  it("passes other failures on", async () => {
    await assert.rejects(
      resolveVerified(target, new MemoryStore(), { ask: async () => ({ password: "p", remember: false }) },
        async () => { throw new Error("down"); }, refused),
      /down/,
    );
  });
});
