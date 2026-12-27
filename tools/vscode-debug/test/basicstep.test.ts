import assert from "node:assert/strict";
import { describe, it } from "node:test";

import { ProgramLine } from "../src/basicdebug.js";
import { CallState, callFrames, callSite, gosubReturns, inCall, outsideLine, readCallState, stepCondition } from "../src/basicstep.js";

/** Memory with the given bytes at the given addresses. */
function memory(bytes: Record<number, number[]>) {
  const ram = new Uint8Array(0x10000);
  for (const [at, list] of Object.entries(bytes)) {
    ram.set(list, Number(at));
  }
  return async (a: number, n: number): Promise<Buffer> => Buffer.from(ram.slice(a, a + n));
}

const lines: ProgramLine[] = [
  { number: 10, address: 0x0e00, length: 7 },
  { number: 20, address: 0x0e07, length: 6 },
  { number: 30, address: 0x0eff, length: 12 },
];

describe("call state", () => {
  it("is empty at the top level", async () => {
    const state = await readCallState(memory({ 0x04: [0x00, 0x7c] }), 0xff);
    assert.deepEqual(state, { s: 0xff, gosubs: 0, stack: 0x7c00 });
    assert.equal(inCall(state), false);
  });

  it("reads the PROC call at the bottom of the hardware stack", async () => {
    const state = await readCallState(memory({ 0x04: [0xfd, 0x7b], 0x1fc: [0x0e, 0x03, 0x03, 0xf2] }), 0xf5);
    assert.equal(state.stack, 0x7bfd);
    assert.deepEqual(callSite(state), { address: 0x0e06, kind: "PROC" });
    assert.equal(inCall(state), true);
  });

  it("ignores stale bytes that are not a call marker", async () => {
    const state = await readCallState(memory({ 0x1fc: [0x0e, 0x03, 0x03, 0x8b] }), 0xf5);
    assert.equal(state.frame, undefined);
  });

  it("reads GOSUB returns newest first", async () => {
    const peek = memory({ 0x5cc: [0x0b, 0x1c], 0x5e6: [0x0e, 0x0e] });
    assert.deepEqual(await gosubReturns(peek, 2), [0x0e1c, 0x0e0b]);
    assert.deepEqual(await gosubReturns(peek, 0), []);
  });

  it("names the calls and the lines they were made from", () => {
    const state: CallState = { s: 0xf5, gosubs: 1, stack: 0x7bfd, frame: [0x0e, 0x0b, 0x02, 0xa4] };
    const names = callFrames(state, [0x0e07], lines).map((c) => c.name);
    assert.deepEqual(names, ["GOSUB from line 10", "FN called from line 20"]);
  });
});

describe("step conditions", () => {
  const top: CallState = { s: 0xff, gosubs: 0, stack: 0x7c00 };
  const inProc: CallState = { s: 0xf5, gosubs: 1, stack: 0x7bfd, frame: [0x0e, 0x03, 0x03, 0xf2] };

  it("tests the pointer against both ends of the line", () => {
    assert.equal(
      outsideLine(lines[2]),
      "(@0C<0x0E || @0C>0x0F || (@0C==0x0E && @0B<0xFF) || (@0C==0x0F && @0B>0x0A))",
    );
  });

  it("steps into at the first statement outside the line", () => {
    assert.equal(stepCondition("in", lines[0], top), outsideLine(lines[0]).replace(/ /g, ""));
  });

  it("steps over a call by waiting for the context it started in", () => {
    const text = stepCondition("over", lines[0], inProc);
    assert.match(text, /^\(@0C<0x0E/);
    assert.match(text, /@25<0x01/);
    assert.match(text, /@25==0x01&&\(\(S==0xF5&&@1fc==0x0E&&@1fd==0x03&&@1fe==0x03\)\|\|/);
    assert.match(text, /\(@05>0x7B\|\|\(@05==0x7B&&@04>0xFD\)\)/);
  });

  it("steps over at the top level while S stays at the top", () => {
    assert.match(stepCondition("over", lines[0], top), /@25==0x00&&\(S==0xFF\|\|/);
  });

  it("steps out when a GOSUB returns or the PROC context is left", () => {
    const text = stepCondition("out", lines[0], inProc);
    assert.match(text, /^@25<0x01\|\|\(@25==0x01&&\(S!=0xF5\|\|@1fc!=0x0E/);
  });
});
