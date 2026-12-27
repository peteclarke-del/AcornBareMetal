import assert from "node:assert/strict";
import { describe, it } from "node:test";

import { Capabilities } from "../src/caps.js";

describe("capabilities", () => {
  it("reads the tokens and protocol", () => {
    const c = Capabilities.parse(
      "ok name=acorn-pi proto=1 fw=x build=abc cpu=6502 auth=open caps=debug,basic,screen firmware=0",
    );
    assert.equal(c.proto, 1);
    assert.equal(c.build, "abc");
    assert.ok(c.has("screen"));
    assert.ok(!c.has("hw"));
  });

  it("names the missing feature and what the target has", () => {
    const c = Capabilities.parse("ok proto=1 caps=debug,basic,media");
    assert.equal(c.missing("debug", "debugger"), "");
    assert.match(c.missing("screen", "screen capture"), /no screen capture.*debug,basic,media/);
  });

  it("copes with a target that reports nothing", () => {
    const c = Capabilities.parse("ok name=acorn-pi");
    assert.equal(c.tokens.size, 0);
    assert.match(c.missing("debug", "debugger"), /none reported/);
  });
});
