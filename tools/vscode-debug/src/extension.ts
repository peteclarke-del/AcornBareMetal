import * as fs from "node:fs";
import * as path from "node:path";

import * as vscode from "vscode";

import { newProgram, putBasic, runProgram, sendBasic as typeListing, stopProgram } from "./basic.js";
import { capabilitiesOf } from "./caps.js";
import { Client, DEFAULT_PORT, LinkError } from "./client.js";
import { SharedLink } from "./link.js";
import { ScreenPanel, copyScreenText, saveScreenshot } from "./screenpanel.js";
import { registerHardwareView } from "./hwview.js";
import { registerMachineView } from "./machineview.js";
import { checkBasic } from "./basiccheck.js";
import { registerProfileView } from "./profileview.js";
import { registerTraceView } from "./traceview.js";
import { PasswordPrompt, PasswordTarget, configPasswordKey, resolvePassword, resolveVerified, secretKey } from "./password.js";

interface Target extends PasswordTarget {}

let secrets: vscode.SecretStorage;

const prompt: PasswordPrompt = {
  async ask(where) {
    const password = await vscode.window.showInputBox({
      prompt: `Control port password for ${where}`,
      password: true,
      ignoreFocusOut: true,
    });
    if (password === undefined) {
      return undefined;
    }
    const keep = await vscode.window.showQuickPick(["Ask again next time", "Remember in VS Code secret storage"], {
      placeHolder: "Keep this password?",
    });
    return { password, remember: keep?.startsWith("Remember") ?? false };
  },
};

/** A login that finds out whether the password is right; a wrong stored one is forgotten. */
function passwordFor(target: Target): Promise<string> {
  return resolveVerified(
    target,
    secrets,
    prompt,
    async (password) => {
      try {
        (await Client.connect(target.host, target.port, password, { pingMs: 0 })).close();
      } catch (error) {
        if (error instanceof LinkError && error.kind === "auth") {
          throw error;
        }
        // An unreachable target is the session's to report.
      }
    },
    (error) => error instanceof LinkError && error.kind === "auth",
  );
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
  };
}

async function open(): Promise<Client> {
  const target = currentTarget();
  const password = await resolvePassword(target, secrets, prompt);
  const settings = vscode.workspace.getConfiguration("acornPi");
  return Client.connect(target.host, target.port, password, {
    commandTimeoutMs: settings.get<number>("timeoutMs", 10000),
  });
}

/** A connection to a target that has the capability, else an error saying what it lacks. */
async function openWith(token: string, feature: string): Promise<Client> {
  const client = await open();
  const lacks = (await capabilitiesOf(client)).missing(token, feature);
  if (lacks !== "") {
    client.close();
    throw new Error(lacks);
  }
  return client;
}

const openScreen = (): Promise<Client> => openWith("screen", "screen capture");

/** The connection for short requests, shared so they do not use up the Pi's client slots. */
const shared = new SharedLink(() => open().catch(forgetOnAuth));

/** A wrong stored password is dropped so the next try asks again. */
async function forgetOnAuth(error: unknown): Promise<never> {
  if (error instanceof LinkError && error.kind === "auth") {
    await secrets.delete(secretKey(currentTarget()));
  }
  throw error;
}

function withClient<T>(work: (client: Client) => Promise<T>): Promise<T> {
  return shared.use(work);
}

async function guarded(work: () => Promise<void>): Promise<void> {
  try {
    await work();
  } catch (error) {
    void vscode.window.showErrorMessage(`Acorn Pi: ${error instanceof Error ? error.message : error}`);
  }
}

const basicProblems = vscode.languages.createDiagnosticCollection("acorn-basic");

/**
 * Check the listing with tools/basic_check.py (beside the disc builder, or in
 * tools/ of the workspace), show the problems, and ask before sending a
 * listing that has errors. A missing script checks nothing.
 */
async function listingOk(doc: vscode.TextDocument): Promise<boolean> {
  const configured = vscode.workspace.getConfiguration("acornPi").get<string>("discBuilder");
  const root = vscode.workspace.workspaceFolders?.[0]?.uri.fsPath ?? "";
  const tool = configured ? path.join(path.dirname(configured), "basic_check.py") : path.join(root, "tools", "basic_check.py");
  const problems = await checkBasic(tool, doc.getText());
  if (problems === null) {
    return true;
  }
  basicProblems.set(
    doc.uri,
    problems.map((p) => {
      const at = Math.min(Math.max(p.line - 1, 0), doc.lineCount - 1);
      return new vscode.Diagnostic(
        doc.lineAt(at).range,
        p.text,
        p.severity === "error" ? vscode.DiagnosticSeverity.Error : vscode.DiagnosticSeverity.Warning,
      );
    }),
  );
  if (!problems.some((p) => p.severity === "error")) {
    return true;
  }
  const answer = await vscode.window.showErrorMessage(
    `The listing has ${problems.filter((p) => p.severity === "error").length} error(s); see the Problems panel.`,
    { modal: true },
    "Send anyway",
  );
  return answer === "Send anyway";
}

async function sendBasic(run: boolean): Promise<void> {
  const editor = vscode.window.activeTextEditor;
  if (!editor) {
    throw new Error("open a BBC BASIC listing first");
  }
  if (!(await listingOk(editor.document))) {
    return;
  }
  const listing = Buffer.from(editor.document.getText(), "latin1");
  const f = await withClient((c) => putBasic(c, listing, run));
  if (f !== undefined) {
    void vscode.window.showInformationMessage(`BASIC sent: ${f.bytes ?? "?"} bytes at &${f.page ?? "?"}`);
  }
}

async function sendSelection(): Promise<void> {
  const editor = vscode.window.activeTextEditor;
  if (!editor || editor.selection.isEmpty) {
    throw new Error("select the BASIC lines to type in first");
  }
  const text = editor.document.getText(editor.selection);
  await withClient((c) => typeListing(c, text, false));
}

async function fetchBasic(): Promise<void> {
  const listing = await withClient((c) => c.payload("basic get"));
  if (listing !== undefined) {
    const doc = await vscode.workspace.openTextDocument({
      content: listing.toString("latin1"),
      language: "bbcbasic",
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

async function setPassword(): Promise<void> {
  const target = currentTarget();
  const password = await vscode.window.showInputBox({
    prompt: `Control port password for ${target.host}:${target.port}`,
    password: true,
    ignoreFocusOut: true,
  });
  if (password !== undefined) {
    await secrets.store(secretKey(target), password);
    void vscode.window.showInformationMessage(`Stored the password for ${target.host}:${target.port}.`);
  }
}

async function forgetPassword(): Promise<void> {
  const target = currentTarget();
  await secrets.delete(secretKey(target));
  void vscode.window.showInformationMessage(
    `Forgot the stored password for ${target.host}:${target.port}.`,
  );
}

/** Settings that once named a password source; the password now comes only from secret storage or a prompt. */
const REMOVED_PASSWORD_SETTINGS = ["passwordFile", "passwordEnv"];

function warnOfRemovedPasswordSettings(): void {
  const settings = vscode.workspace.getConfiguration("acornPi");
  const left = REMOVED_PASSWORD_SETTINGS.filter((key) => {
    const found = settings.inspect(key);
    return found?.globalValue !== undefined || found?.workspaceValue !== undefined || found?.workspaceFolderValue !== undefined;
  });
  if (left.length > 0) {
    void vscode.window.showWarningMessage(
      `acornPi.${left.join(" and acornPi.")} no longer set${left.length > 1 ? "" : "s"} the control password and ${left.length > 1 ? "are" : "is"} ignored. Run 'Acorn: Set control password' once and remove ${left.length > 1 ? "them" : "it"}.`,
    );
  }
}

export function activate(context: vscode.ExtensionContext): void {
  secrets = context.secrets;
  warnOfRemovedPasswordSettings();
  registerTraceView(context);
  registerProfileView(context);
  registerHardwareView(context);
  registerMachineView(context, withClient);
  context.subscriptions.push(
    { dispose: () => void shared.drop() },
    vscode.debug.onDidStartDebugSession(() => void shared.drop()),
    vscode.debug.onDidTerminateDebugSession(() => void shared.drop()),
  );
  context.subscriptions.push(
    vscode.commands.registerCommand("acornPi.showScreen", () => ScreenPanel.show(openScreen)),
    vscode.commands.registerCommand("acornPi.copyScreenText", () => guarded(() => copyScreenText(openScreen))),
    vscode.commands.registerCommand("acornPi.saveScreenshot", () => guarded(() => saveScreenshot(openScreen))),
    vscode.commands.registerCommand("acornPi.setPassword", () => guarded(setPassword)),
    vscode.commands.registerCommand("acornPi.forgetPassword", () => guarded(forgetPassword)),
    vscode.commands.registerCommand("acornPi.sendBasic", () => guarded(() => sendBasic(false))),
    vscode.commands.registerCommand("acornPi.sendBasicAndRun", () => guarded(() => sendBasic(true))),
    vscode.commands.registerCommand("acornPi.runBasic", () => guarded(() => withClient(runProgram).then(() => undefined))),
    vscode.commands.registerCommand("acornPi.newBasic", () => guarded(() => withClient(newProgram).then(() => undefined))),
    vscode.commands.registerCommand("acornPi.stopBasic", () => guarded(() => withClient(stopProgram).then(() => undefined))),
    vscode.commands.registerCommand("acornPi.sendSelection", () => guarded(sendSelection)),
    vscode.commands.registerCommand("acornPi.fetchBasic", () => guarded(fetchBasic)),
    vscode.commands.registerCommand("acornPi.uploadFile", () => guarded(() => uploadFile(""))),
    vscode.commands.registerCommand("acornPi.uploadDisc", () => guarded(() => uploadFile("discs/"))),
    vscode.debug.registerDebugConfigurationProvider("acorn-pi", {
      async resolveDebugConfiguration(folder, config) {
        const bad = configPasswordKey(config);
        if (bad !== undefined) {
          void vscode.window.showErrorMessage(
            `Remove "${bad}" from the launch configuration: the control port password is read only from VS Code secret storage ('Acorn: Set control password') or a prompt.`,
          );
          return undefined;
        }
        const settings = vscode.workspace.getConfiguration("acornPi");
        config.type = "acorn-pi";
        config.request ||= "attach";
        config.name ||= "Acorn Pi";
        config.host ||= settings.get<string>("host", "acorn.local");
        config.port ||= settings.get<number>("port", DEFAULT_PORT);
        config.timeoutMs ??= settings.get<number>("timeoutMs", 10000);
        config.reconnect ??= settings.get<boolean>("reconnect", true);
        config.stopOnAttach ??= true;
        const root = folder?.uri.fsPath ?? vscode.workspace.workspaceFolders?.[0]?.uri.fsPath;
        if (root !== undefined) {
          config.sourceRoot ||= root;
        }
        try {
          config.password = await passwordFor({ host: config.host, port: config.port });
        } catch (error) {
          void vscode.window.showErrorMessage(error instanceof Error ? error.message : String(error));
          return undefined;
        }
        return config;
      },
    }),
  );
}

export function deactivate(): void {}
