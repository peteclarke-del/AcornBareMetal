import * as vscode from "vscode";

import { HwGroup, rowText } from "./hardware.js";
import { Row, RowTree, onStop, sessionRequest } from "./views.js";

const POLL_MS = 1000;

/** The "Acorn Hardware" view: VIAs, CRTC, video ULA and paging. */
export function registerHardwareView(context: vscode.ExtensionContext): void {
  const tree = new RowTree();
  const view = vscode.window.createTreeView("acornPi.hardware", { treeDataProvider: tree });
  let timer: NodeJS.Timeout | undefined;
  let busy = false;

  const refresh = async (): Promise<void> => {
    if (busy) {
      return;
    }
    busy = true;
    try {
      const got = await sessionRequest<{ groups: HwGroup[] }>("acornHw", {});
      tree.set(
        got === null
          ? [{ label: "Start an Acorn Pi debug session to see the hardware." }]
          : got.groups.map((g): Row => ({
              label: g.title,
              children: g.rows.map((r) => ({ label: r.name, description: rowText(r) })),
            })),
      );
    } catch (error) {
      tree.set([{ label: error instanceof Error ? error.message : String(error) }]);
    } finally {
      busy = false;
    }
  };

  const poll = (): void => {
    if (timer !== undefined) {
      clearInterval(timer);
      timer = undefined;
    }
    if (view.visible) {
      void refresh();
      timer = setInterval(() => void refresh(), POLL_MS);
    }
  };

  context.subscriptions.push(
    view,
    view.onDidChangeVisibility(poll),
    vscode.commands.registerCommand("acornPi.hardwareRefresh", refresh),
    vscode.debug.onDidStartDebugSession(() => void refresh()),
    vscode.debug.onDidTerminateDebugSession(() => void refresh()),
    onStop(() => void refresh()),
    { dispose: () => timer !== undefined && clearInterval(timer) },
  );
}
