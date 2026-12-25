import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";

import * as vscode from "vscode";

import { putBasic } from "./basic.js";
import { Client, DEFAULT_PORT } from "./client.js";

interface Target {
  host: string;
  port: number;
  password?: string;
  passwordFile?: string;
}

/** Passwords typed this session, by `host:port`; never written anywhere. */
const typedPasswords = new Map<string, string>();

function expandHome(file: string): string {
  return file.replace(/^~(?=\/|$)/, os.homedir());
}

/** The password for a target: file, environment, an earlier entry or a prompt. */
async function passwordFor(target: Target): Promise<string | undefined> {
  if (target.password !== undefined) {
    return target.password;
  }
  if (target.passwordFile) {
    return fs.readFileSync(expandHome(target.passwordFile), "utf8").trim();
  }
  if (process.env.ACORN_PASSWORD !== undefined) {
    return process.env.ACORN_PASSWORD;
  }
  const key = `${target.host}:${target.port}`;
  const known = typedPasswords.get(key);
  if (known !== undefined) {
    return known;
  }
  const typed = await vscode.window.showInputBox({
    prompt: `Control port password for ${key}`,
    password: true,
    ignoreFocusOut: true,
  });
  if (typed !== undefined) {
    typedPasswords.set(key, typed);
  }
  return typed;
}

/** The running debug session's target, else the settings. */
function currentTarget(): Target {
  const session = vscode.debug.activeDebugSession;
  const settings = vscode.workspace.getConfiguration("acornPi");
  const config: Record<string, any> =
    session?.type === "acorn-pi" ? session.configuration : {};
  return {
    host: config.host ?? settings.get<string>("host", "acorn.local"),
    port: config.port ?? settings.get<number>("port", DEFAULT_PORT),
    password: config.password,
    passwordFile:
      config.passwordFile ?? (settings.get<string>("passwordFile") || undefined),
  };
}

async function withClient<T>(work: (client: Client) => Promise<T>): Promise<T | undefined> {
  const target = currentTarget();
  const password = await passwordFor(target);
  const client = await Client.connect(target.host, target.port, password);
  try {
    return await work(client);
  } finally {
    client.close();
  }
}

async function guarded(work: () => Promise<void>): Promise<void> {
  try {
    await work();
  } catch (error) {
    void vscode.window.showErrorMessage(`Acorn Pi: ${error instanceof Error ? error.message : error}`);
  }
}

async function sendBasic(run: boolean): Promise<void> {
  const editor = vscode.window.activeTextEditor;
  if (!editor) {
    throw new Error("open a BBC BASIC listing first");
  }
  const listing = Buffer.from(editor.document.getText(), "latin1");
  const f = await withClient((c) => putBasic(c, listing, run));
  if (f !== undefined) {
    void vscode.window.showInformationMessage(`BASIC sent: ${f.bytes ?? "?"} bytes at &${f.page ?? "?"}`);
  }
}

async function fetchBasic(): Promise<void> {
  const listing = await withClient((c) => c.payload("basic get"));
  if (listing !== undefined) {
    const doc = await vscode.workspace.openTextDocument({
      content: listing.toString("latin1"),
      language: "plaintext",
    });
    await vscode.window.showTextDocument(doc);
  }
}

async function uploadFile(folder: string): Promise<void> {
  const picked = await vscode.window.showOpenDialog({ canSelectMany: false });
  if (!picked || picked.length === 0) {
    return;
  }
  const local = picked[0].fsPath;
  const remote = await vscode.window.showInputBox({
    prompt: "Path on the card",
    value: folder + path.basename(local),
  });
  if (!remote) {
    return;
  }
  const data = fs.readFileSync(local);
  const reply = await withClient((c) => c.upload(`put ${remote} ${data.length}`, data));
  if (reply !== undefined) {
    void vscode.window.showInformationMessage(`Uploaded ${remote} (${data.length} bytes)`);
  }
}

export function activate(context: vscode.ExtensionContext): void {
  context.subscriptions.push(
    vscode.commands.registerCommand("acornPi.sendBasic", () => guarded(() => sendBasic(false))),
    vscode.commands.registerCommand("acornPi.sendBasicAndRun", () => guarded(() => sendBasic(true))),
    vscode.commands.registerCommand("acornPi.fetchBasic", () => guarded(fetchBasic)),
    vscode.commands.registerCommand("acornPi.uploadFile", () => guarded(() => uploadFile(""))),
    vscode.commands.registerCommand("acornPi.uploadDisc", () => guarded(() => uploadFile("discs/"))),
    vscode.debug.registerDebugConfigurationProvider("acorn-pi", {
      async resolveDebugConfiguration(folder, config) {
        const settings = vscode.workspace.getConfiguration("acornPi");
        config.type = "acorn-pi";
        config.request ||= "attach";
        config.name ||= "Acorn Pi";
        config.host ||= settings.get<string>("host", "acorn.local");
        config.port ||= settings.get<number>("port", DEFAULT_PORT);
        config.passwordFile ||= settings.get<string>("passwordFile") || undefined;
        config.stopOnAttach ??= true;
        const root = folder?.uri.fsPath ?? vscode.workspace.workspaceFolders?.[0]?.uri.fsPath;
        if (root !== undefined) {
          config.sourceRoot ||= root;
        }
        if (config.password === undefined) {
          const password = await passwordFor({
            host: config.host,
            port: config.port,
            passwordFile: config.passwordFile,
          });
          if (password === undefined) {
            return undefined;
          }
          config.password = password;
        }
        return config;
      },
    }),
  );
}

export function deactivate(): void {}
