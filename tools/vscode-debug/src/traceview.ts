import * as vscode from "vscode";

import { RowTree, onStop, sessionRequest } from "./views.js";

const STEPS = 128;

/** The "Acorn Trace" view: the last instructions executed, newest last. */
export function registerTraceView(context: vscode.ExtensionContext): void {
  const tree = new RowTree();
  let armed = false;

  const refresh = async (): Promise<void> => {
    try {
      const got = await sessionRequest<{ lines: string[] }>("acornTrace", { action: "get", count: STEPS });
      if (got === null) {
        tree.set([{ label: "Start an Acorn Pi debug session to see the trace." }]);
      } else {
        tree.set(got.lines.length > 0 ? got.lines.map((label) => ({ label })) : [{ label: armed ? "Nothing recorded yet." : "Tracing is off: use Start tracing." }]);
      }
    } catch (error) {
      tree.set([{ label: error instanceof Error ? error.message : String(error) }]);
    }
  };

  const set = async (on: boolean): Promise<void> => {
    if (on) {
      const ok = await vscode.window.showWarningMessage(
        "Tracing runs the machine in the slow debug loop. It stops again when the session ends.",
        { modal: true },
        "Start tracing",
      );
      if (ok === undefined) {
        return;
      }
    }
    await sessionRequest("acornTrace", { action: on ? "on" : "off" });
    armed = on;
    await refresh();
  };

  context.subscriptions.push(
    vscode.window.registerTreeDataProvider("acornPi.trace", tree),
    vscode.commands.registerCommand("acornPi.traceOn", () => set(true)),
    vscode.commands.registerCommand("acornPi.traceOff", () => set(false)),
    vscode.commands.registerCommand("acornPi.traceRefresh", refresh),
    vscode.debug.onDidTerminateDebugSession(() => {
      armed = false;
      tree.set([]);
    }),
    onStop(() => void refresh()),
  );
  void refresh();
}
