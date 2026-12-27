import * as fs from "node:fs";
import * as crypto from "node:crypto";

import * as vscode from "vscode";

import { Client } from "./client.js";
import { KeyPress } from "./keymap.js";
import { ScreenFeed, screenText } from "./screen.js";

/** Opens a connection to the current target. */
export type Connector = () => Promise<Client>;

/** The live view of the emulated screen, one panel at a time. */
export class ScreenPanel {
  private static current: ScreenPanel | undefined;
  private readonly feed: ScreenFeed;
  private readonly panel: vscode.WebviewPanel;
  private input: Client | undefined;
  /** Key commands go out one at a time, in order, over one connection. */
  private sending: Promise<void> = Promise.resolve();
  private readonly keys: KeyPress;

  private constructor(connect: Connector) {
    this.panel = vscode.window.createWebviewPanel(
      "acornScreen",
      "Acorn Screen",
      { viewColumn: vscode.ViewColumn.Beside, preserveFocus: true },
      { enableScripts: true, retainContextWhenHidden: true },
    );
    this.panel.webview.html = html();
    // Keys go over a connection of their own, so they never wait for a picture.
    this.keys = new KeyPress((line) => this.sendKey(connect, line));
    this.panel.webview.onDidReceiveMessage((m: { type: string; code?: string; down?: boolean }) => {
      if (m.type === "key" && m.code !== undefined) {
        this.keys.event(m.code, m.down === true);
      } else if (m.type === "release") {
        this.keys.releaseAll();
      }
    });
    this.feed = new ScreenFeed({
      connect,
      intervalMs: intervalMs(),
      onFrame: (f) =>
        void this.panel.webview.postMessage({
          type: "frame",
          data: f.png.toString("base64"),
          width: f.width,
          height: f.height,
          took: f.tookMs,
        }),
      onStatus: (text) => void this.panel.webview.postMessage({ type: "status", text }),
    });
    this.panel.onDidChangeViewState(() => {
      if (this.panel.visible) {
        this.feed.refresh();
        this.feed.start();
      } else {
        this.feed.stop();
      }
    });
    const watch = vscode.workspace.onDidChangeConfiguration((e) => {
      if (e.affectsConfiguration("acornPi.screenFps")) {
        this.feed.setInterval(intervalMs());
      }
    });
    this.panel.onDidDispose(() => {
      watch.dispose();
      // Let go of held keys before the key connection closes.
      this.keys.releaseAll();
      void this.sending.then(() => {
        this.input?.close();
        this.input = undefined;
      });
      this.feed.stop();
      ScreenPanel.current = undefined;
    });
    this.feed.start();
  }

  private sendKey(connect: Connector, line: string): void {
    this.sending = this.sending.then(async () => {
      try {
        this.input ??= await connect();
        await this.input.command(line);
      } catch {
        this.input?.close();
        this.input = undefined;
      }
    });
  }

  static show(connect: Connector): void {
    if (ScreenPanel.current) {
      ScreenPanel.current.panel.reveal(undefined, true);
    } else {
      ScreenPanel.current = new ScreenPanel(connect);
    }
  }
}

function intervalMs(): number {
  const fps = vscode.workspace.getConfiguration("acornPi").get<number>("screenFps", 4);
  return Math.round(1000 / Math.min(Math.max(fps, 1), 10));
}

export async function copyScreenText(connect: Connector): Promise<void> {
  const text = await screenText(connect);
  await vscode.env.clipboard.writeText(text);
  void vscode.window.showInformationMessage(
    `Copied ${text.split("\n").filter((l) => l !== "").length} lines of screen text.`,
  );
}

export async function saveScreenshot(connect: Connector): Promise<void> {
  const where = await vscode.window.showSaveDialog({
    defaultUri: vscode.workspace.workspaceFolders?.[0]
      ? vscode.Uri.joinPath(vscode.workspace.workspaceFolders[0].uri, "screen.png")
      : undefined,
    filters: { PNG: ["png"] },
  });
  if (!where) {
    return;
  }
  const client = await connect();
  try {
    fs.writeFileSync(where.fsPath, await client.payload("screen shot frame png", 30000));
  } finally {
    client.close();
  }
  void vscode.window.showInformationMessage(`Saved ${where.fsPath}`);
}

function html(): string {
  const nonce = crypto.randomBytes(16).toString("base64");
  return `<!DOCTYPE html>
<html><head><meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; img-src data:; style-src 'nonce-${nonce}'; script-src 'nonce-${nonce}'">
<style nonce="${nonce}">
  label { margin-right: 12px; }
  body { margin: 0; padding: 0; background: #000; color: #ccc; font: 12px sans-serif; }
  #bar { padding: 2px 8px; background: #222; }
  #shot { display: block; width: 100%; height: auto; image-rendering: pixelated; }
</style></head>
<body>
<div id="bar"><label><input type="checkbox" id="keys"> Send keys to the machine</label>
  <span id="info">Waiting for the first picture...</span></div>
<img id="shot" alt="Emulated screen">
<script nonce="${nonce}">
  const vscode = acquireVsCodeApi();
  const info = document.getElementById("info");
  const keys = document.getElementById("keys");
  const shot = document.getElementById("shot");
  for (const down of [true, false]) {
    window.addEventListener(down ? "keydown" : "keyup", (event) => {
      if (keys.checked) {
        event.preventDefault();
        vscode.postMessage({ type: "key", code: event.code, down });
      }
    });
  }
  window.addEventListener("blur", () => vscode.postMessage({ type: "release" }));
  keys.addEventListener("change", () => vscode.postMessage({ type: "release" }));
  window.addEventListener("message", (event) => {
    const m = event.data;
    if (m.type === "frame") {
      shot.src = "data:image/png;base64," + m.data;
      info.textContent = m.width + " x " + m.height + ", " + m.took + " ms per capture";
    } else if (m.type === "status" && m.text) {
      info.textContent = m.text;
    }
  });
</script></body></html>`;
}
