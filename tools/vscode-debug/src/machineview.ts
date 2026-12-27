import * as path from "node:path";

import * as vscode from "vscode";

import { Capabilities, capabilitiesOf } from "./caps.js";
import { Client } from "./client.js";
import {
  DISC_EXTENSIONS, MODELS, buildSsd, ResetKind, closeMenu, ejectDisc, ejectTape, hasSpeed, insertDisc, insertTape,
  isSlow, protectDisc, FASTFWD_MODES, OVERCLOCK_RATES, setSpeed, readStatus, reset, rewindTape, setPaused, statusText, switchModel,
} from "./machine.js";

const POLL_MS = 5000;

/** Runs work on a shared connection to the target. */
type Use = <T>(work: (client: Client) => Promise<T>) => Promise<T>;

interface Action {
  label: string;
  run: (client: Client, caps: Capabilities) => Promise<string | undefined | void>;
}

async function pickFile(title: string, extensions: string[]): Promise<string | undefined> {
  const found = await vscode.workspace.findFiles(`**/*.{${extensions.map((e) => e.slice(1)).join(",")}}`, "**/node_modules/**", 200);
  const items = found.map((u) => ({ label: vscode.workspace.asRelativePath(u), path: u.fsPath }));
  items.push({ label: "Browse...", path: "" });
  const choice = await vscode.window.showQuickPick(items, { title });
  if (choice === undefined) {
    return undefined;
  }
  if (choice.path !== "") {
    return choice.path;
  }
  const picked = await vscode.window.showOpenDialog({ canSelectMany: false, filters: { Files: extensions.map((e) => e.slice(1)) } });
  return picked?.[0]?.fsPath;
}

const drive = async (): Promise<0 | 1 | undefined> => {
  const d = await vscode.window.showQuickPick(["Drive 0", "Drive 1"], { title: "Drive" });
  return d === undefined ? undefined : d === "Drive 0" ? 0 : 1;
};

function actions(): Action[] {
  const resets: [string, ResetKind][] = [
    ["Reset: break", "break"],
    ["Reset: power on", "power"],
    ["Reset: CTRL+BREAK", "ctrl"],
    ["Reset: SHIFT+BREAK (boot the disc)", "shift"],
  ];
  return [
    ...resets.map(([label, kind]): Action => ({ label, run: (c) => reset(c, kind) })),
    { label: "Pause", run: (c) => setPaused(c, true) },
    { label: "Resume", run: (c) => setPaused(c, false) },
    { label: "Close the menu", run: (c) => closeMenu(c) },
    {
      label: "Switch model...",
      run: async (c, caps) => {
        const model = await vscode.window.showQuickPick(MODELS.map((m) => ({ label: m.label, id: m.id })), {
          title: "Switch model: this rebuilds the machine and drops breakpoints",
        });
        if (model) {
          await switchModel(c, caps, model.id);
        }
      },
    },
    {
      label: "Build an SSD from a folder...",
      run: async () => {
        const folder = await vscode.window.showOpenDialog({ canSelectFolders: true, canSelectFiles: false, canSelectMany: false, title: "Folder of files for the disc" });
        if (!folder?.[0]) {
          return undefined;
        }
        const target = await vscode.window.showSaveDialog({
          defaultUri: vscode.Uri.file(`${folder[0].fsPath}.ssd`),
          filters: { "Disc image": ["ssd"] },
        });
        if (!target) {
          return undefined;
        }
        const configured = vscode.workspace.getConfiguration("acornPi").get<string>("discBuilder");
        const root = vscode.workspace.workspaceFolders?.[0]?.uri.fsPath ?? "";
        await buildSsd(configured || path.join(root, "tools", "make_ssd.py"), folder[0].fsPath, target.fsPath);
        return `Built ${target.fsPath}`;
      },
    },
    {
      label: "Insert disc image from the workspace...",
      run: async (c) => {
        const file = await pickFile("Disc image", DISC_EXTENSIONS);
        const d = file ? await drive() : undefined;
        if (file && d !== undefined) {
          return `Mounted ${await insertDisc(c, file, d, true)} in drive ${d}`;
        }
        return undefined;
      },
    },
    {
      label: "Eject disc...",
      run: async (c) => {
        const d = await drive();
        if (d !== undefined) {
          await ejectDisc(c, d);
        }
      },
    },
    {
      label: "Write protect a disc...",
      run: async (c) => {
        const d = await drive();
        const on = d === undefined ? undefined : await vscode.window.showQuickPick(["On", "Off"], { title: "Write protect" });
        if (d !== undefined && on !== undefined) {
          await protectDisc(c, d, on === "On");
        }
      },
    },
    {
      label: "Insert tape from the workspace...",
      run: async (c) => {
        const file = await pickFile("Tape capture", [".uef", ".csw", ".wav", ".tape"]);
        if (file) {
          return `Tape ${await insertTape(c, file)} in the deck`;
        }
        return undefined;
      },
    },
    { label: "Eject tape", run: (c) => ejectTape(c) },
    { label: "Rewind tape", run: (c) => rewindTape(c) },
    {
      label: "Fast forward or overclock",
      run: async (c, caps) => {
        if (!hasSpeed(caps)) {
          throw new Error(caps.missing("media", "speed control"));
        }
        const what = await vscode.window.showQuickPick(["overclock", "fastfwd"], { title: "Speed" });
        if (what === undefined) {
          return undefined;
        }
        const kind = what === "overclock" ? "overclock" : "fastfwd";
        const value = await vscode.window.showQuickPick(kind === "overclock" ? OVERCLOCK_RATES : FASTFWD_MODES, { title: kind });
        if (value === undefined) {
          return undefined;
        }
        await setSpeed(c, kind, value);
        return `${kind} ${value}`;
      },
    },
  ];
}

/** The status bar item and the machine actions menu. */
export function registerMachineView(context: vscode.ExtensionContext, use: Use): void {
  const item = vscode.window.createStatusBarItem(vscode.StatusBarAlignment.Left, 50);
  item.command = "acornPi.machineActions";
  item.name = "Acorn machine";
  let timer: NodeJS.Timeout | undefined;
  let busy = false;

  const poll = async (): Promise<void> => {
    if (busy || vscode.debug.activeDebugSession?.type !== "acorn-pi") {
      return;
    }
    busy = true;
    try {
      const s = await use(readStatus);
      item.text = `$(chip) ${statusText(s)}`;
      item.backgroundColor = isSlow(s) ? new vscode.ThemeColor("statusBarItem.warningBackground") : undefined;
      item.tooltip = s.throttled ? "The board is throttled by the firmware." : "Acorn machine actions";
      item.show();
    } catch {
      item.hide();
    } finally {
      busy = false;
    }
  };

  const start = (): void => {
    void poll();
    timer ??= setInterval(() => void poll(), POLL_MS);
  };
  const stop = (): void => {
    if (timer !== undefined) {
      clearInterval(timer);
      timer = undefined;
    }
    item.hide();
  };

  const show = async (): Promise<void> => {
    const all = actions();
    const choice = await vscode.window.showQuickPick(all.map((a) => a.label), { title: "Acorn machine" });
    const action = all.find((a) => a.label === choice);
    if (!action) {
      return;
    }
    try {
      const note = await use(async (client) => action.run(client, await capabilitiesOf(client)));
      if (typeof note === "string" && note !== "" && note !== "ok") {
        void vscode.window.showInformationMessage(note);
      }
    } catch (error) {
      void vscode.window.showErrorMessage(`Acorn Pi: ${error instanceof Error ? error.message : error}`);
    }
    void poll();
  };

  context.subscriptions.push(
    item,
    vscode.commands.registerCommand("acornPi.machineActions", show),
    vscode.debug.onDidStartDebugSession((s) => s.type === "acorn-pi" && start()),
    vscode.debug.onDidTerminateDebugSession((s) => s.type === "acorn-pi" && stop()),
    { dispose: stop },
  );
  if (vscode.debug.activeDebugSession?.type === "acorn-pi") {
    start();
  }
}
