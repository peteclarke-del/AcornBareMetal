import assert from "node:assert/strict";
import * as fs from "node:fs";
import * as path from "node:path";
import { describe, it } from "node:test";

const root = path.resolve(__dirname, "../..");
const pkg = JSON.parse(fs.readFileSync(path.join(root, "package.json"), "utf8"));
const extension = fs.readFileSync(path.join(root, "src/extension.ts"), "utf8");

describe("package", () => {
  it("points at files the build produces", () => {
    assert.ok(fs.existsSync(path.join(root, pkg.main)), pkg.main);
    const adapter = pkg.contributes.debuggers[0].program;
    assert.ok(fs.existsSync(path.join(root, adapter)), adapter);
  });

  it("registers every command it contributes", () => {
    const registered = [...extension.matchAll(/registerCommand\("([^"]+)"/g)].map((m) => m[1]);
    const declared = pkg.contributes.commands.map((c: { command: string }) => c.command);
    assert.deepEqual(registered.sort(), declared.sort());
  });

  it("declares the debug type the adapter and resolver use", () => {
    assert.equal(pkg.contributes.debuggers[0].type, "acorn-pi");
    assert.match(extension, /registerDebugConfigurationProvider\("acorn-pi"/);
    assert.ok(pkg.activationEvents.includes("onDebugResolve:acorn-pi"));
  });
});
