import * as vscode from "vscode";

import { RowTree, onStop, sessionRequest } from "./views.js";

const ROWS = 32;

interface Reply {
  total: number;
  lines: string[];
  sources: ({ file: string; line: number } | null)[];
}

/** The "Acorn Profile" view: the most executed addresses since profiling began. */
export function registerProfileView(context: vscode.ExtensionContext): void {
  const tree = new RowTree();
  let on = false;

  const show = async (action: string): Promise<void> => {
    try {
      const got = await sessionRequest<Reply>("acornProfile", { action, count: ROWS });
      if (got === null) {
        tree.set([{ label: "Start an Acorn Pi debug session to profile." }]);
      } else if (action !== "get") {
        await show("get");
      } else if (got.lines.length === 0) {
        tree.set([{ label: on ? "Nothing counted yet." : "Profiling is off: use Start profiling." }]);
      } else {
        tree.set([
          { label: `${got.total} instructions counted` },
          ...got.lines.map((label, i) => ({ label, source: got.sources[i] ?? undefined })),
        ]);
      }
    } catch (error) {
      tree.set([{ label: error instanceof Error ? error.message : String(error) }]);
    }
  };

  context.subscriptions.push(
    vscode.window.registerTreeDataProvider("acornPi.profile", tree),
    vscode.commands.registerCommand("acornPi.profileOn", () => {
      on = true;
      return show("on");
    }),
    vscode.commands.registerCommand("acornPi.profileOff", () => {
      on = false;
      return show("off");
    }),
    vscode.commands.registerCommand("acornPi.profileClear", () => show("clear")),
    vscode.commands.registerCommand("acornPi.profileRefresh", () => show("get")),
    vscode.debug.onDidTerminateDebugSession(() => {
      on = false;
      tree.set([]);
    }),
    onStop(() => void show("get")),
  );
}
