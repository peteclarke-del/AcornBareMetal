import { execFile } from "node:child_process";
import * as fs from "node:fs";
import * as path from "node:path";

import { Capabilities } from "./caps.js";
import { Client, fields } from "./client.js";
import { quote, sendFile } from "./deploy.js";

export type ResetKind = "break" | "power" | "ctrl" | "shift";

export const MODELS: { id: string; label: string }[] = [
  { id: "modelb", label: "BBC Model B" },
  { id: "bplus", label: "BBC Model B+" },
  { id: "master128", label: "BBC Master 128" },
  { id: "electron", label: "Acorn Electron" },
];

export interface MachineStatus {
  model: string;
  state: string;
  /** Fields per second over the last health window, when the target reports it. */
  fps?: number;
  throttled: boolean;
  menu: boolean;
  disc: string[];
  tape: string;
}

/** `KEY=VALUE` lines, as `machine info` sends them. */
export function lines(text: string): Record<string, string> {
  const out: Record<string, string> = {};
  for (const line of text.split("\n")) {
    const at = line.indexOf("=");
    if (at > 0) {
      out[line.slice(0, at).trim()] = line.slice(at + 1).trim();
    }
  }
  return out;
}

export const machineInfo = async (client: Client): Promise<Record<string, string>> =>
  lines((await client.payload("machine info")).toString("latin1"));

/** The figures behind the status bar item. */
export async function readStatus(client: Client): Promise<MachineStatus> {
  const info = await machineInfo(client);
  const status = fields(await client.command("status"));
  let fps: number | undefined;
  let throttled = false;
  try {
    const health = fields(await client.command("health"));
    const f = Number(health.fields);
    fps = Number.isFinite(f) && f > 0 ? f / 5 : undefined;
    throttled = health.throttled !== undefined && !/^(0|0x0+)$/i.test(health.throttled);
  } catch {
    // A target without health still has a status.
  }
  return {
    model: info.machine ?? "?",
    state: status.state ?? "?",
    fps,
    throttled,
    menu: info.menu === "1" || info.menu === "open",
    disc: [info.disc0 ?? "", info.disc1 ?? ""],
    tape: info.tape ?? "",
  };
}

/** The status bar text for a machine. */
export function statusText(s: MachineStatus): string {
  const name = MODELS.find((m) => m.id === s.model)?.label ?? s.model;
  const rate = s.fps === undefined ? "" : ` ${s.fps.toFixed(1)} fps`;
  return `${name} ${s.menu ? "menu open" : s.state}${rate}`;
}

/** True when the rate is below what a 50 Hz machine should show. */
export const isSlow = (s: MachineStatus): boolean =>
  s.throttled || (s.fps !== undefined && s.fps < 49);

export async function reset(client: Client, kind: ResetKind): Promise<void> {
  await client.command(`reset ${kind}`);
}

export async function setPaused(client: Client, paused: boolean): Promise<void> {
  await client.command(paused ? "pause" : "resume");
}

export async function closeMenu(client: Client): Promise<void> {
  await client.command("menu close");
}

/**
 * Change the model. This rebuilds the machine: RAM, breakpoints and any
 * program are gone. The target must report the `config` capability.
 */
export async function switchModel(client: Client, caps: Capabilities, model: string): Promise<void> {
  const lacks = caps.missing("config", "settings control");
  if (lacks !== "") {
    throw new Error(lacks);
  }
  if (!MODELS.some((m) => m.id === model)) {
    throw new Error(`unknown model ${model}`);
  }
  await client.command(`config set machine ${model}`);
  await client.command("config apply");
}

/** Overclock rates and fast forward modes the `speed` command accepts. */
export const OVERCLOCK_RATES = ["off", "2x", "4x", "8x", "16x", "32x", "64x", "max"];
export const FASTFWD_MODES = ["off", "2x", "4x", "unlimited"];

/** Whether the target has the `speed` command, which ships in the media group. */
export function hasSpeed(caps: Capabilities): boolean {
  return caps.has("media");
}

/** The speed line: `overclock=N fastfwd=MODE pct=P`. */
export async function readSpeed(client: Client): Promise<Record<string, string>> {
  return lines(await client.command("speed"));
}

/** Set the overclock rate or the fast forward mode of the running machine. */
export async function setSpeed(client: Client, what: "overclock" | "fastfwd", value: string): Promise<void> {
  const allowed = what === "overclock" ? OVERCLOCK_RATES : FASTFWD_MODES;
  if (!allowed.includes(value)) {
    throw new Error(`${what} takes ${allowed.join(", ")}`);
  }
  await client.command(`speed ${what} ${value}`);
}

/** The kinds of disc image the card and menu accept. */
export const DISC_EXTENSIONS = [".ssd", ".dsd", ".adf", ".adm", ".adl", ".hfe", ".fsd"];

/** Send a disc image from the workspace to `discs/` and mount it. */
export async function insertDisc(
  client: Client,
  local: string,
  drive: 0 | 1,
  writable: boolean,
): Promise<string> {
  if (!DISC_EXTENSIONS.includes(path.extname(local).toLowerCase())) {
    throw new Error(`${path.basename(local)} is not a disc image (${DISC_EXTENSIONS.join(", ")})`);
  }
  const card = `discs/${path.basename(local)}`;
  await client.command(`disc eject ${drive}`);
  await sendFile(client, fs.readFileSync(local), card);
  await client.command(`disc insert ${drive} ${quote(card)} ${writable ? "rw" : "ro"}`);
  return card;
}

export async function ejectDisc(client: Client, drive: 0 | 1): Promise<void> {
  await client.command(`disc eject ${drive}`);
}

export async function protectDisc(client: Client, drive: 0 | 1, on: boolean): Promise<void> {
  await client.command(`disc protect ${drive} ${on ? "on" : "off"}`);
}

/** Send a tape capture (.uef, .csw, .wav, .tape) to `tapes/` and put it in the deck. */
export async function insertTape(client: Client, local: string): Promise<string> {
  const card = `tapes/${path.basename(local)}`;
  await sendFile(client, fs.readFileSync(local), card);
  await client.command(`tape insert ${quote(card)}`);
  return card;
}

export const ejectTape = (client: Client): Promise<string> => client.command("tape eject");
export const rewindTape = (client: Client): Promise<string> => client.command("tape rewind");

/** Arguments for make_ssd.py. Without a boot option the tool picks *EXEC when the folder holds a !BOOT file. */
export function ssdArgs(tool: string, folder: string, output: string, boot?: string): string[] {
  return boot ? [tool, folder, output, "--boot", boot] : [tool, folder, output];
}

/**
 * Build an SSD from a folder with tools/make_ssd.py. `tool` is the path to
 * that script, found in the workspace or set in `acornPi.discBuilder`.
 */
export function buildSsd(tool: string, folder: string, output: string, boot?: string): Promise<void> {
  return new Promise((resolve, reject) => {
    if (!fs.existsSync(tool)) {
      reject(new Error(`make_ssd.py not found at ${tool}: set acornPi.discBuilder`));
      return;
    }
    execFile("python3", ssdArgs(tool, folder, output, boot), { timeout: 30000 }, (error, _out, err) => {
      if (error) {
        reject(new Error(err.trim() || `python3 failed: ${error.message}`));
      } else {
        resolve();
      }
    });
  });
}
