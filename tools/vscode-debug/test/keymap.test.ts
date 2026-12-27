import assert from "node:assert/strict";
import { describe, it } from "node:test";

import { KeyPress, keyName } from "../src/keymap.js";

describe("key map", () => {
  it("maps letters, digits, punctuation and named keys", () => {
    assert.equal(keyName("KeyQ"), "q");
    assert.equal(keyName("Digit7"), "7");
    assert.equal(keyName("Numpad3"), "3");
    assert.equal(keyName("F10"), "f10");
    assert.equal(keyName("F13"), undefined);
    assert.equal(keyName("Semicolon"), ";");
    assert.equal(keyName("Enter"), "return");
    assert.equal(keyName("ShiftRight"), "shift");
    assert.equal(keyName("MetaLeft"), undefined);
  });

  it("sends each press once and releases what is held", () => {
    const sent: string[] = [];
    const keys = new KeyPress((l) => sent.push(l));
    keys.event("KeyA", true);
    keys.event("KeyA", true);
    keys.event("ShiftLeft", true);
    keys.event("KeyB", false);
    keys.releaseAll();
    assert.deepEqual(sent, ["key a 1", "key shift 1", "key a 0", "key shift 0"]);
  });

  it("keeps Shift down until both Shift keys are up", () => {
    const sent: string[] = [];
    const keys = new KeyPress((l) => sent.push(l));
    keys.event("ShiftLeft", true);
    keys.event("ShiftRight", true);
    keys.event("ShiftLeft", false);
    assert.deepEqual(sent, ["key shift 1"]);
    keys.event("ShiftRight", false);
    assert.deepEqual(sent, ["key shift 1", "key shift 0"]);
  });
});
