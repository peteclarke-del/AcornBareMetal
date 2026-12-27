import assert from "node:assert/strict";
import * as fs from "node:fs";
import * as path from "node:path";
import { describe, it } from "node:test";

const root = path.resolve(__dirname, "../..");
const pkg = JSON.parse(fs.readFileSync(path.join(root, "package.json"), "utf8"));
const extension = fs.readFileSync(path.join(root, "src/extension.ts"), "utf8");

describe("package", () => {
  it("offers no password in a launch configuration or a setting", () => {
    const text = JSON.stringify(pkg.contributes);
    assert.doesNotMatch(text, /passwordFile|passwordEnv|"password"/);
    const commands = pkg.contributes.commands.map((c: { command: string }) => c.command);
    assert.ok(commands.includes("acornPi.setPassword"));
  });

  it("points at files the build produces", () => {
    assert.ok(fs.existsSync(path.join(root, pkg.main)), pkg.main);
    const adapter = pkg.contributes.debuggers[0].program;
    assert.ok(fs.existsSync(path.join(root, adapter)), adapter);
  });

  it("registers every command it contributes", () => {
    const sources = fs
      .readdirSync(path.join(root, "src"))
      .filter((f) => f.endsWith(".ts"))
      .map((f) => fs.readFileSync(path.join(root, "src", f), "utf8"))
      .join("\n");
    const registered = [...sources.matchAll(/registerCommand\("([^"]+)"/g)].map((m) => m[1]);
    const declared = pkg.contributes.commands.map((c: { command: string }) => c.command);
    assert.deepEqual(registered.sort(), declared.sort());
  });

  it("shows every contributed view with a provider", () => {
    for (const view of pkg.contributes.views.debug) {
      assert.ok(fs.readdirSync(path.join(root, "src")).filter((f) => f.endsWith(".ts")).some((f) =>
        fs.readFileSync(path.join(root, "src", f), "utf8").includes(`"${view.id}"`)), view.id);
    }
  });

  it("declares the debug type the adapter and resolver use", () => {
    assert.equal(pkg.contributes.debuggers[0].type, "acorn-pi");
    assert.match(extension, /registerDebugConfigurationProvider\("acorn-pi"/);
    assert.ok(pkg.activationEvents.includes("onDebugResolve:acorn-pi"));
  });
});
