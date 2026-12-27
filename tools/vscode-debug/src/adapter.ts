import * as fs from "node:fs";
import {
  ContinuedEvent,
  OutputEvent,
  InitializedEvent,
  Scope,
  Source,
  StackFrame,
  StoppedEvent,
  MemoryEvent,
  TerminatedEvent,
  Thread,
  DebugSession,
  Handles,
} from "@vscode/debugadapter";
import { DebugProtocol } from "@vscode/debugprotocol";

import { Dispatch, ProgramLine, findDispatch, isBasicSource, lineAt, lineCondition, lineNumberOf, readProgram } from "./basicdebug.js";
import { StepKind, callFrames, gosubReturns, inCall, readCallState, stepCondition } from "./basicstep.js";
import { BasicVariable, readBasicVariables } from "./basicvars.js";
import { Capabilities } from "./caps.js";
import { Client, LinkError, explain, fields, retryBusy } from "./client.js";
import { DeployArguments, deploy } from "./deploy.js";
import { Line, before, parseLines } from "./disasm.js";
import { ExprError, bareLabel, translate, watchCommand, workspaceName } from "./expr.js";
import { parseHardware } from "./hardware.js";
import { stackRows } from "./stack.js";
import { profileLine, readProfile } from "./profile.js";
import { armTrace, disarmTrace, readTrace, traceLine } from "./trace.js";
import { Symbols } from "./symbols/index.js";
import { loadSymbolFiles } from "./symbols/load.js";

export interface AcornLaunchArguments
  extends DebugProtocol.AttachRequestArguments, DeployArguments {
  host?: string;
  port?: number;
  /** Set by the extension from secret storage; never read from a launch file. */
  password?: string;
  symbols?: string[];
  sourceRoot?: string;
  /** Source files (globs) whose `.label` lines become breakable; for BeebAsm. */
  sources?: string[];
  stopOnAttach?: boolean;
  /** Launch: stay stopped at the reset instead of running. */
  stopOnEntry?: boolean;
  /** Attach: reconnect after a lost link (default true). */
  reconnect?: boolean;
  /** Reply timeout in ms for a slow link (default 10000). */
  timeoutMs?: number;
  /** Waits between reconnect tries in ms (default 0.5 s rising to 5 s). */
  reconnectDelaysMs?: number[];
}

/** A breakpoint or watchpoint as sent, kept to set it again after a restart. */
interface Spec {
  kind: "bp" | "watch";
  addr: number;
  line: string;
  /** Logpoint text: the hit prints it and the machine runs on. */
  log?: string;
  /** Data watch condition: a hit where it is false runs on. */
  when?: string;
}

const RECONNECT_DELAYS_MS = [500, 1000, 2000, 3000, 4000, 5000];

interface Stop {
  reason: string;
  pc: number;
  id?: number;
  fields: Record<string, string>;
}

const THREAD = 1;
const REGISTERS = 1;
const FLAGS = 2;
const ZERO_PAGE = 3;
const SYMBOLS = 4;
const BASIC_VARS = 5;
const STACK = 6;
const MAX_STATEMENT_STEPS = 2000;
const MAX_FRAMES = 16;
const FLAG_NAMES = ["C", "Z", "I", "D", "B", "-", "V", "N"];

export function hex(value: number, digits: number): string {
  return value.toString(16).toUpperCase().padStart(digits, "0");
}

/** A DAP debug adapter for the text protocol of the emulator's control port. */
export class AcornSession extends DebugSession {
  protected client!: Client;
  protected symbols = new Symbols();
  protected sourceRoot = "";
  protected paused = false;
  protected cpu = "6502";
  private lastStop: Stop | undefined;
  private stopWaiters: { resolve: (stop: Stop) => void; reject: (e: Error) => void }[] = [];
  private foreignResume = true;
  private nextBreakpointId = 1;
  /** DAP breakpoint id for each server id. */
  protected readonly dapIds = new Map<number, number>();
  /** Server ids set from each source file, by path. */
  private readonly sourceBreakpoints = new Map<string, number[]>();
  private functionBreakpoints: number[] = [];
  private dataBreakpoints: number[] = [];
  private breakOnJam = true;
  private instructionBreakpoints: number[] = [];
  protected readonly variableHandles = new Handles<string>(10);

  constructor() {
    super();
    this.setDebuggerLinesStartAt1(true);
    this.setDebuggerColumnsStartAt1(true);
  }

  protected initializeRequest(
    response: DebugProtocol.InitializeResponse,
  ): void {
    response.body = {
      supportsConfigurationDoneRequest: true,
      supportsRestartRequest: true,
      supportsFunctionBreakpoints: true,
      supportsInstructionBreakpoints: true,
      supportsSteppingGranularity: true,
      supportTerminateDebuggee: false,
      supportsDisassembleRequest: true,
      supportsReadMemoryRequest: true,
      supportsWriteMemoryRequest: true,
      supportsConditionalBreakpoints: true,
      supportsHitConditionalBreakpoints: true,
      supportsDataBreakpoints: true,
      supportsEvaluateForHovers: true,
      supportsSetVariable: true,
      supportsLogPoints: true,
      supportsDataBreakpointBytes: true,
      supportsGotoTargetsRequest: true,
      supportsTerminateRequest: true,
      supportsCompletionsRequest: true,
      exceptionBreakpointFilters: [
        { filter: "jam", label: "CPU jam", default: true },
      ],
    };
    this.sendResponse(response);
  }

  protected async attachRequest(
    response: DebugProtocol.AttachResponse,
    args: AcornLaunchArguments,
  ): Promise<void> {
    try {
      await this.connect(args);
      this.sendResponse(response);
      this.sendEvent(new InitializedEvent());
    } catch (error) {
      this.fail(response, error);
    }
  }

  /** Send the disc and files, mount, reset, then wait for the breakpoints
   * before running (see configurationDoneRequest). */
  protected async launchRequest(
    response: DebugProtocol.LaunchResponse,
    args: AcornLaunchArguments,
  ): Promise<void> {
    try {
      this.launching = args;
      await this.connect(args);
      await this.redeploy(args);
      this.sendResponse(response);
      this.sendEvent(new InitializedEvent());
    } catch (error) {
      this.fail(response, error);
    }
  }

  protected async restartRequest(
    response: DebugProtocol.RestartResponse,
    args: DebugProtocol.RestartArguments,
  ): Promise<void> {
    const launch = this.launching;
    if (launch === undefined) {
      this.sendErrorResponse(response, 1000, "nothing to restart");
      return;
    }
    try {
      const merged = { ...launch, ...(args.arguments as object | undefined) };
      this.launching = merged;
      await this.redeploy(merged);
      this.sendResponse(response);
      await this.startLaunched(merged);
    } catch (error) {
      this.fail(response, error);
    }
  }

  private launching: AcornLaunchArguments | undefined;

  private async redeploy(args: AcornLaunchArguments): Promise<void> {
    if (!this.paused) {
      const stopped = this.nextStop();
      await this.client.command("pause");
      const timeout = new Promise<undefined>((resolve) => setTimeout(resolve, 3000));
      if ((await Promise.race([stopped, timeout])) === undefined) {
        throw new Error("the machine did not stop for the deploy");
      }
    }
    await deploy(this.client, args, (text) =>
      this.sendEvent(new OutputEvent(text, "console")),
    );
  }

  /** Run the machine, or leave it stopped at the reset for stopOnEntry. */
  private async startLaunched(args: AcornLaunchArguments): Promise<void> {
    if (args.stopOnEntry) {
      this.lastStop = { reason: "entry", pc: 0, fields: {} };
      this.sendEvent(new StoppedEvent("entry", THREAD));
      return;
    }
    this.foreignResume = false;
    await this.client.command("resume");
    this.foreignResume = true;
  }

  protected async configurationDoneRequest(
    response: DebugProtocol.ConfigurationDoneResponse,
  ): Promise<void> {
    this.sendResponse(response);
    if (this.launching !== undefined && this.paused) {
      try {
        await this.startLaunched(this.launching);
      } catch (error) {
        this.sendErrorResponse(response, 1000, String(error));
      }
    } else if (this.stopAtAttach) {
      try {
        await this.client.command("pause");
      } catch (error) {
        this.sendErrorResponse(response, 1000, String(error));
      }
    }
  }

  private stopAtAttach = false;
  protected caps = Capabilities.parse("");

  /** Open the connection, log in, subscribe to events and read symbols. */
  protected async connect(args: AcornLaunchArguments): Promise<void> {
    this.args = args;
    this.sourceRoot = args.sourceRoot ?? "";
    this.stopAtAttach = args.stopOnAttach ?? false;
    await this.adopt(await this.dial(args));
    this.symbols = loadSymbolFiles(args.symbols ?? [], this.sourceRoot, args.sources ?? []);
  }

  private async dial(args: AcornLaunchArguments): Promise<Client> {
    const password = args.password ?? (process.env.ACORN_PASSWORD || undefined);
    return Client.connect(args.host ?? "127.0.0.1", args.port, password, {
      commandTimeoutMs: args.timeoutMs,
    });
  }

  /** Use `client` as the link: events, capabilities and run state. */
  private async adopt(client: Client): Promise<void> {
    this.client = client;
    client.on("event", (line: string) => this.onEvent(line));
    client.on("close", (error: Error) => this.linkLost(error, client));
    const helloLine = await client.command("hello");
    const hello = fields(helloLine);
    this.caps = Capabilities.parse(helloLine);
    const lacks = this.caps.missing("debug", "debugger");
    if (lacks !== "") {
      client.close();
      throw new Error(lacks);
    }
    this.cpu = hello.cpu ?? "6502";
    await client.command("events on");
    const status = fields(await client.command("status"));
    this.paused = status.state === "paused";
  }

  /**
   * The link is gone. An attach session tries to reconnect; any other ends,
   * with the cause written to the debug console and every waiter freed.
   */
  private linkLost(error: Error, client: Client): void {
    if (this.ending || client !== this.client || this.redialing) {
      return;
    }
    const why = error instanceof LinkError ? error.message : `connection lost: ${error.message}`;
    for (const w of this.stopWaiters.splice(0)) {
      w.reject(error);
    }
    const args = this.args;
    if (this.launching === undefined && args !== undefined && args.reconnect !== false && !(error instanceof LinkError && error.kind === "auth")) {
      this.sendEvent(new OutputEvent(`${why}\nReconnecting...\n`, "stderr"));
      void this.reconnect(args, why);
      return;
    }
    this.ending = true;
    this.sendEvent(new OutputEvent(`${why}\n`, "stderr"));
    this.sendEvent(new TerminatedEvent());
  }

  private args: AcornLaunchArguments | undefined;
  /** This session turned tracing on and has not turned it off. */
  private traceArmed = false;
  private profileArmed = false;

  /** The reconnect loop owns the link; a try that fails part way must not start another loop. */
  private redialing = false;

  private async reconnect(args: AcornLaunchArguments, why: string): Promise<void> {
    this.redialing = true;
    try {
      await this.redial(args, why);
    } finally {
      this.redialing = false;
    }
  }

  private async redial(args: AcornLaunchArguments, why: string): Promise<void> {
    const wasPaused = this.paused;
    for (const delay of args.reconnectDelaysMs ?? RECONNECT_DELAYS_MS) {
      await new Promise((resolve) => setTimeout(resolve, delay));
      if (this.ending) {
        return;
      }
      try {
        await this.adopt(await this.dial(args));
        const moved = await this.restoreBreakpoints();
        this.sendEvent(
          new OutputEvent(
            `Reconnected to ${args.host ?? "127.0.0.1"}:${args.port}` +
              (moved > 0 ? `; the target had restarted, ${moved} breakpoints set again` : "") +
              "\n",
            "console",
          ),
        );
        if (this.paused && !wasPaused) {
          this.announceStop(this.lastStop ?? { reason: "pause", pc: 0, fields: {} });
        } else if (!this.paused && wasPaused) {
          this.sendEvent(new ContinuedEvent(THREAD, true));
        }
        return;
      } catch (error) {
        if (error instanceof LinkError && error.kind === "auth") {
          why = error.message;
          break;
        }
      }
    }
    this.ending = true;
    this.sendEvent(new OutputEvent(`Gave up reconnecting: ${why}\n`, "stderr"));
    this.sendEvent(new TerminatedEvent());
  }

  /** Set again the breakpoints the target no longer has; returns how many. */
  private async restoreBreakpoints(): Promise<number> {
    const present = new Map<string, number>();
    for (const [kind, list] of [["bp", "bp list"], ["watch", "watch list"]] as const) {
      const text = (await this.client.payload(list)).toString("latin1");
      for (const row of text.split("\n")) {
        const f = fields(row);
        if (f.id !== undefined) {
          present.set(`${kind}${f.id}`, parseInt(f.addr, 16));
        }
      }
    }
    const remap = new Map<number, number>();
    for (const [id, spec] of [...this.specs]) {
      if (present.get(`${spec.kind}${id}`) === spec.addr) {
        continue;
      }
      const fresh = parseInt(fields(await this.client.command(spec.line)).id, 10);
      remap.set(id, fresh);
    }
    const to = (id: number): number => remap.get(id) ?? id;
    const dap = new Map([...this.dapIds].map(([id, n]) => [to(id), n]));
    this.dapIds.clear();
    dap.forEach((n, id) => this.dapIds.set(id, n));
    const specs = new Map([...this.specs].map(([id, spec]) => [to(id), spec]));
    this.specs.clear();
    specs.forEach((spec, id) => this.specs.set(id, spec));
    for (const [file, ids] of this.sourceBreakpoints) {
      this.sourceBreakpoints.set(file, ids.map(to));
    }
    this.functionBreakpoints = this.functionBreakpoints.map(to);
    this.instructionBreakpoints = this.instructionBreakpoints.map(to);
    this.dataBreakpoints = this.dataBreakpoints.map(to);
    return remap.size;
  }

  private readonly specs = new Map<number, Spec>();
  private ending = false;

  private fail(response: DebugProtocol.Response, error: unknown): void {
    const text = explain(error);
    this.sendErrorResponse(response, 1000, text);
  }

  // Stop and run events.

  private onEvent(line: string): void {
    const words = line.slice(2).split(" ");
    const kind = words[0];
    const data = fields(line);
    if (kind === "stopped") {
      const stop: Stop = {
        reason: data.reason ?? "pause",
        pc: parseInt(data.pc ?? "0", 16),
        id: data.id === undefined ? undefined : parseInt(data.id, 10),
        fields: data,
      };
      this.paused = true;
      this.lastStop = stop;
      this.basicCache = undefined;
      const waiters = this.stopWaiters.splice(0);
      const spec = stop.id !== undefined ? this.specs.get(stop.id) : undefined;
      const log = stop.reason === "bp" ? spec?.log : undefined;
      if (log !== undefined && waiters.length === 0) {
        void this.logHit(log);
      } else if (stop.reason === "watch" && spec?.when !== undefined && waiters.length === 0) {
        void this.watchHit(spec.when, stop);
      } else if (waiters.length > 0) {
        waiters.forEach((w) => w.resolve(stop));
      } else {
        this.announceStop(stop);
      }
    } else if (kind === "resumed") {
      this.paused = false;
      this.basicCache = undefined;
      if (this.foreignResume) {
        this.sendEvent(new ContinuedEvent(THREAD, true));
      }
    }
  }

  /** Print a logpoint's message and let the machine go on. */
  private async logHit(message: string): Promise<void> {
    try {
      this.sendEvent(new OutputEvent(`${await this.expandLog(message)}\n`, "console"));
      this.foreignResume = false;
      try {
        await this.client.command("resume");
      } finally {
        this.foreignResume = true;
      }
    } catch (error) {
      if (!(error instanceof LinkError) && this.lastStop !== undefined) {
        this.sendEvent(new OutputEvent(`${explain(error)}\n`, "stderr"));
        this.announceStop(this.lastStop);
      }
    }
  }

  /** Stop at a watch only when its condition holds. */
  private async watchHit(condition: string, stop: Stop): Promise<void> {
    try {
      const value = fields(await this.client.command(`eval ${condition}`)).value;
      if (parseInt(value, 16) === 0) {
        this.foreignResume = false;
        try {
          await this.client.command("resume");
        } finally {
          this.foreignResume = true;
        }
        return;
      }
      this.announceStop(stop);
    } catch (error) {
      if (!(error instanceof LinkError)) {
        this.sendEvent(new OutputEvent(`${explain(error)}\n`, "stderr"));
        this.announceStop(stop);
      }
    }
  }

  /** Replace each {expression} with its value in hex. */
  private async expandLog(message: string): Promise<string> {
    let out = "";
    let at = 0;
    for (const m of message.matchAll(/\{([^}]*)\}/g)) {
      out += message.slice(at, m.index);
      at = m.index + m[0].length;
      try {
        const value = fields(await this.client.command(`eval ${translate(m[1], this.symbols)}`)).value;
        out += `&${value.toUpperCase()}`;
      } catch (error) {
        out += `{${explain(error)}}`;
      }
    }
    return out + message.slice(at);
  }

  protected announceStop(stop: Stop): void {
    const event = new StoppedEvent(this.dapReason(stop), THREAD) as
      DebugProtocol.StoppedEvent;
    if (stop.reason === "jam") {
      event.body.text = "CPU jam";
      if (!this.breakOnJam) {
        event.body.reason = "pause";
      }
    } else if (stop.reason === "watch") {
      const f = stop.fields;
      event.body.text = `&${f.addr} accessed (value &${f.val}) by the instruction at &${f.wpc}`;
    }
    if (stop.id !== undefined && this.dapIds.has(stop.id)) {
      event.body.hitBreakpointIds = [this.dapIds.get(stop.id)!];
    }
    this.sendEvent(event);
    this.sendEvent(new MemoryEvent("0x0000", 0, 0x10000));
  }

  protected dapReason(stop: Stop): string {
    switch (stop.reason) {
      case "bp":
        return "breakpoint";
      case "watch":
        return "data breakpoint";
      case "jam":
        return "exception";
      default:
        return stop.reason;
    }
  }

  private nextStop(): Promise<Stop> {
    return new Promise((resolve, reject) => this.stopWaiters.push({ resolve, reject }));
  }

  /** Release the machine with `command` and wait for the stop it ends in. */
  private async runTo(command: string): Promise<Stop> {
    const stop = this.nextStop();
    stop.catch(() => undefined);
    this.foreignResume = false;
    try {
      await this.client.command(command);
    } finally {
      this.foreignResume = true;
    }
    return stop;
  }

  protected async continueRequest(
    response: DebugProtocol.ContinueResponse,
  ): Promise<void> {
    try {
      this.foreignResume = false;
      await this.client.command("resume");
      response.body = { allThreadsContinued: true };
      this.sendResponse(response);
    } catch (error) {
      this.fail(response, error);
    } finally {
      this.foreignResume = true;
    }
  }

  protected async pauseRequest(
    response: DebugProtocol.PauseResponse,
  ): Promise<void> {
    try {
      await this.client.command("pause");
      this.sendResponse(response);
    } catch (error) {
      this.fail(response, error);
    }
  }

  /**
   * Run one step command. With statement granularity and a line table the
   * command repeats until the source line changes, up to a bound.
   */
  private async step(
    command: string,
    granularity: string | undefined,
    response: DebugProtocol.Response,
  ): Promise<void> {
    const from = this.lastStop?.pc;
    const before = from === undefined ? undefined : this.symbols.lineForAddress(from);
    this.sendResponse(response);
    try {
      if (granularity !== "instruction" && this.basic && from === this.basic.dispatch.address) {
        this.announceStop(await this.basicStep(command === "step" ? "in" : command === "stepover" ? "over" : "out"));
        return;
      }
      let stop = await this.runTo(command);
      if (before && granularity !== "instruction" && command !== "stepout") {
        for (let i = 0; i < MAX_STATEMENT_STEPS; i++) {
          const here = this.symbols.lineForAddress(stop.pc);
          if (stop.reason !== "step" || !here || !sameLine(here, before)) {
            break;
          }
          stop = await this.runTo(command);
        }
      }
      this.announceStop(stop);
    } catch (error) {
      if (!(error instanceof LinkError) && this.lastStop !== undefined) {
        // The step did not start: say why and show the machine as stopped.
        this.sendEvent(new OutputEvent(`${explain(error)}\n`, "stderr"));
        this.announceStop(this.lastStop);
      }
    }
  }

  /**
   * Step from a stop at a BASIC line: run to a temporary breakpoint at the
   * dispatch loop whose condition says the step is over.
   */
  /** Id of the temporary breakpoint of a step in progress. */
  private stepBreakpoint: number | undefined;

  private async basicStep(kind: StepKind): Promise<Stop> {
    const b = this.basic!;
    const peek = (a: number, n: number): Promise<Buffer> => this.readBytes(a, n);
    const state = await readCallState(peek, (await this.registers()).s);
    const pointer = (await this.readBytes(0x0b, 2)).readUInt16LE(0);
    const line = lineAt(b.lines, pointer) ?? lineAt(await readProgram(this.client, (a, n) => this.readBytes(a, n)), pointer);
    if (!line) {
      throw new Error("the machine is not at a line of the program");
    }
    if (kind === "out" && !inCall(state)) {
      throw new Error("not inside a PROC, FN or GOSUB");
    }
    const command = `bp add ${hex(b.dispatch.address, 4)} bank=${b.dispatch.bank} if ${stepCondition(kind, line, state)}`;
    const id = parseInt(fields(await this.client.command(command)).id, 10);
    this.stepBreakpoint = id;
    try {
      const stop = await this.runTo("resume");
      return stop.id === id ? { ...stop, reason: "step", id: undefined } : stop;
    } finally {
      this.stepBreakpoint = undefined;
      await this.client.command(`bp del ${id}`).catch(() => "");
    }
  }

  protected async nextRequest(
    response: DebugProtocol.NextResponse,
    args: DebugProtocol.NextArguments,
  ): Promise<void> {
    await this.step("stepover", args.granularity, response);
  }

  protected async stepInRequest(
    response: DebugProtocol.StepInResponse,
    args: DebugProtocol.StepInArguments,
  ): Promise<void> {
    await this.step("step", args.granularity, response);
  }

  protected async stepOutRequest(
    response: DebugProtocol.StepOutResponse,
    args: DebugProtocol.StepOutArguments,
  ): Promise<void> {
    await this.step("stepout", args.granularity, response);
  }

  // Breakpoints.

  private async addBreakpoint(
    address: number,
    bank: number | undefined,
    spec: { condition?: string; hitCondition?: string; logMessage?: string } = {},
  ): Promise<number> {
    const bankText = bank === undefined ? "" : ` bank=${bank}`;
    const hits = /^\s*(\d+)\s*$/.exec(spec.hitCondition ?? "");
    const ignore = hits ? ` ignore=${Math.max(parseInt(hits[1], 10) - 1, 0)}` : "";
    const cond = spec.condition?.trim()
      ? ` if ${translate(spec.condition, this.symbols)}`
      : "";
    const line = `bp add ${hex(address, 4)}${bankText}${ignore}${cond}`;
    const id = parseInt(fields(await this.client.command(line)).id, 10);
    this.specs.set(id, { kind: "bp", addr: address, line, log: spec.logMessage });
    this.dapIds.set(id, this.nextBreakpointId++);
    return id;
  }

  /** Add a breakpoint, or record an unverified one when its condition is bad. */
  private async tryAdd(
    address: number,
    bank: number | undefined,
    spec: { condition?: string; hitCondition?: string; logMessage?: string },
    into: DebugProtocol.Breakpoint[],
  ): Promise<number | undefined> {
    try {
      return await this.addBreakpoint(address, bank, spec);
    } catch (error) {
      if (error instanceof ExprError) {
        into.push({ verified: false, message: error.message });
        return undefined;
      }
      throw error;
    }
  }

  private async deleteAll(ids: number[]): Promise<void> {
    await Promise.all(
      ids.map((id) => {
        this.dapIds.delete(id);
        this.specs.delete(id);
        return this.client.command(`bp del ${id}`).catch(() => "");
      }),
    );
  }

  protected async setBreakPointsRequest(
    response: DebugProtocol.SetBreakpointsResponse,
    args: DebugProtocol.SetBreakpointsArguments,
  ): Promise<void> {
    try {
      const path = args.source.path ?? "";
      await this.deleteAll(this.sourceBreakpoints.get(path) ?? []);
      if (isBasicSource(path)) {
        response.body = { breakpoints: await this.setBasicBreakpoints(path, args) };
        this.sendResponse(response);
        return;
      }
      const ids: number[] = [];
      const breakpoints: DebugProtocol.Breakpoint[] = [];
      for (const bp of args.breakpoints ?? []) {
        const addrs = this.symbols.addressesForLine(path, bp.line);
        if (addrs.length === 0) {
          breakpoints.push({
            verified: false,
            line: bp.line,
            message: this.symbols.hasLabelLines
              ? "BeebAsm has no line information: put a label on this line"
              : "no code at this line in the symbol files",
          });
          continue;
        }
        // A macro used twice has one source line at several addresses.
        const id = await this.tryAdd(addrs[0], undefined, bp, breakpoints);
        if (id === undefined) {
          continue;
        }
        ids.push(id);
        for (const more of addrs.slice(1)) {
          const extra = await this.tryAdd(more, undefined, bp, []);
          if (extra !== undefined) {
            this.dapIds.set(extra, this.dapIds.get(id)!);
            ids.push(extra);
          }
        }
        breakpoints.push({
          id: this.dapIds.get(id),
          verified: true,
          line: bp.line,
        });
      }
      this.sourceBreakpoints.set(path, ids);
      response.body = { breakpoints };
      this.sendResponse(response);
    } catch (error) {
      this.fail(response, error);
    }
  }

  /** The BASIC program in the debugged file: dispatch address, lines in memory, source map. */
  private basic: { dispatch: Dispatch; path: string; sourceLine: Map<number, number>; lines: ProgramLine[] } | undefined;

  /**
   * Line breakpoints in a BASIC listing: each source line starting with a
   * line number that is in the program in memory becomes a conditional
   * breakpoint in the interpreter's dispatch loop.
   */
  private async setBasicBreakpoints(
    path: string,
    args: DebugProtocol.SetBreakpointsArguments,
  ): Promise<DebugProtocol.Breakpoint[]> {
    const wanted = args.breakpoints ?? [];
    const sourceLine = new Map<number, number>();
    let text = "";
    try {
      text = fs.readFileSync(path, "latin1");
    } catch {
      // Unsaved file: the editor's line numbers are all we have.
    }
    text.split(/\r?\n/).forEach((l, i) => {
      const n = lineNumberOf(l);
      if (n !== undefined) {
        sourceLine.set(n, i + 1);
      }
    });
    const none = (message: string): DebugProtocol.Breakpoint[] =>
      wanted.map((bp) => ({ verified: false, line: bp.line, message }));
    if (wanted.length === 0) {
      this.sourceBreakpoints.set(path, []);
      return [];
    }
    let dispatch: Dispatch | undefined;
    try {
      dispatch = this.basic?.dispatch ?? (await findDispatch(this.client));
    } catch (error) {
      return none((error as Error).message);
    }
    if (!dispatch) {
      return none("no BBC BASIC ROM found in the machine, so BASIC lines cannot be stopped at");
    }
    const lines = await readProgram(this.client, (a, n) => this.readBytes(a, n));
    this.basic = { dispatch, path, sourceLine, lines };
    const numbers = new Map(lines.map((l) => [l.number, l]));
    const ids: number[] = [];
    const out: DebugProtocol.Breakpoint[] = [];
    for (const bp of wanted) {
      const row = text.split(/\r?\n/)[bp.line - 1] ?? "";
      const number = lineNumberOf(row);
      const line = number === undefined ? undefined : numbers.get(number);
      if (number === undefined) {
        out.push({ verified: false, line: bp.line, message: "this line has no BASIC line number" });
      } else if (!line) {
        out.push({
          verified: false,
          line: bp.line,
          message: `line ${number} is not in the program in the machine: send the program first`,
        });
      } else if (bp.condition) {
        out.push({ verified: false, line: bp.line, message: "BASIC line breakpoints take no condition" });
      } else {
        const hits = /^\s*(\d+)\s*$/.exec(bp.hitCondition ?? "");
        const ignore = hits ? ` ignore=${Math.max(parseInt(hits[1], 10) - 1, 0)}` : "";
        const command = `bp add ${hex(dispatch.address, 4)} bank=${dispatch.bank}${ignore} if ${lineCondition(line, dispatch.style)}`;
        const id = parseInt(fields(await this.client.command(command)).id, 10);
        this.specs.set(id, { kind: "bp", addr: dispatch.address, line: command });
        this.dapIds.set(id, this.nextBreakpointId++);
        ids.push(id);
        out.push({ id: this.dapIds.get(id), verified: true, line: bp.line });
      }
    }
    this.sourceBreakpoints.set(path, ids);
    return out;
  }

  protected async setFunctionBreakPointsRequest(
    response: DebugProtocol.SetFunctionBreakpointsResponse,
    args: DebugProtocol.SetFunctionBreakpointsArguments,
  ): Promise<void> {
    try {
      await this.deleteAll(this.functionBreakpoints);
      this.functionBreakpoints = [];
      const breakpoints: DebugProtocol.Breakpoint[] = [];
      for (const bp of args.breakpoints) {
        const label = this.symbols.byName(bp.name);
        if (!label) {
          breakpoints.push({ verified: false, message: `no label ${bp.name}` });
          continue;
        }
        const id = await this.tryAdd(label.addr, label.bank, bp, breakpoints);
        if (id === undefined) {
          continue;
        }
        this.functionBreakpoints.push(id);
        breakpoints.push({ id: this.dapIds.get(id), verified: true });
      }
      response.body = { breakpoints };
      this.sendResponse(response);
    } catch (error) {
      this.fail(response, error);
    }
  }

  protected async setInstructionBreakpointsRequest(
    response: DebugProtocol.SetInstructionBreakpointsResponse,
    args: DebugProtocol.SetInstructionBreakpointsArguments,
  ): Promise<void> {
    try {
      await this.deleteAll(this.instructionBreakpoints);
      this.instructionBreakpoints = [];
      const breakpoints: DebugProtocol.Breakpoint[] = [];
      for (const bp of args.breakpoints) {
        const address =
          (parseInt(bp.instructionReference.replace(/^(0x|&|\$)/i, ""), 16) +
            (bp.offset ?? 0)) &
          0xffff;
        const id = await this.tryAdd(address, undefined, bp, breakpoints);
        if (id === undefined) {
          continue;
        }
        this.instructionBreakpoints.push(id);
        breakpoints.push({ id: this.dapIds.get(id), verified: true });
      }
      response.body = { breakpoints };
      this.sendResponse(response);
    } catch (error) {
      this.fail(response, error);
    }
  }

  // Threads, stack, variables.

  protected threadsRequest(response: DebugProtocol.ThreadsResponse): void {
    response.body = { threads: [new Thread(THREAD, this.cpu.toUpperCase())] };
    this.sendResponse(response);
  }

  protected async readBytes(address: number, length: number): Promise<Buffer> {
    const reply = await retryBusy(() =>
      this.client.command(`peek ${hex(address & 0xffff, 4)} ${length}`),
    );
    return Buffer.from(reply, "hex");
  }

  protected async registers(): Promise<Record<string, number>> {
    const f = fields(await retryBusy(() => this.client.command("regs full")));
    const out: Record<string, number> = {};
    for (const name of ["pc", "a", "x", "y", "s", "p"]) {
      out[name] = parseInt(f[name] ?? "0", 16);
    }
    return out;
  }

  private frameName(pc: number): string {
    const near = this.symbols.nearest(pc);
    if (!near) {
      return `&${hex(pc, 4)}`;
    }
    return near.offset === 0
      ? near.label.name
      : `${near.label.name}+${near.offset}`;
  }

  /** The BASIC line a stop at the interpreter's dispatch loop is about to run. */
  private async basicFrame(pc: number): Promise<StackFrame | undefined> {
    const b = this.basic;
    if (!b || pc !== b.dispatch.address) {
      return undefined;
    }
    const pointer = (await this.readBytes(0x0b, 2)).readUInt16LE(0);
    const line = lineAt(b.lines, pointer) ?? lineAt(await readProgram(this.client, (a, n) => this.readBytes(a, n)), pointer);
    if (!line) {
      return undefined;
    }
    const source = new Source(b.path.split("/").pop() ?? b.path, b.path);
    return new StackFrame(0, `BASIC line ${line.number}`, source, b.sourceLine.get(line.number) ?? 0, 0);
  }

  /** The GOSUB, PROC and FN calls in progress, innermost first. */
  private async basicCalls(s: number): Promise<StackFrame[]> {
    const b = this.basic!;
    const peek = (a: number, n: number): Promise<Buffer> => this.readBytes(a, n);
    const state = await readCallState(peek, s);
    const returns = await gosubReturns(peek, state.gosubs);
    const source = new Source(b.path.split("/").pop() ?? b.path, b.path);
    return callFrames(state, returns, b.lines).map(
      (c) => new StackFrame(0, c.name, source, b.sourceLine.get(c.line.number) ?? 0, 0),
    );
  }

  private makeFrame(id: number, pc: number, hint?: string): StackFrame {
    const line = this.symbols.lineForAddress(pc);
    const source = line
      ? new Source(
          line.file.split("/").pop() ?? line.file,
          this.resolveSource(line.file),
        )
      : undefined;
    const frame = new StackFrame(
      id,
      this.frameName(pc),
      source,
      line?.line ?? 0,
      0,
    ) as DebugProtocol.StackFrame;
    frame.instructionPointerReference = `0x${hex(pc, 4)}`;
    if (hint) {
      frame.presentationHint = hint as "subtle";
    }
    return frame;
  }

  private resolveSource(file: string): string {
    if (file.startsWith("/") || !this.sourceRoot) {
      return file;
    }
    return `${this.sourceRoot}/${file}`;
  }

  protected async stackTraceRequest(
    response: DebugProtocol.StackTraceResponse,
  ): Promise<void> {
    try {
      const regs = await this.registers();
      const frames = [this.makeFrame(0, regs.pc)];
      const basicFrame = await this.basicFrame(regs.pc).catch(() => undefined);
      if (basicFrame) {
        frames.unshift(basicFrame);
        frames.splice(1, 0, ...(await this.basicCalls(regs.s).catch(() => [])));
        frames.forEach((f, i) => (f.id = i));
      }
      const top = regs.s + 1;
      const length = Math.min(0x100 - top, 128);
      if (length >= 2) {
        const stack = await this.readBytes(0x100 + top, length);
        const returns: number[] = [];
        for (let i = 0; i + 1 < stack.length; i++) {
          returns.push(((stack[i + 1] << 8) | stack[i]) + 1);
        }
        const opcodes = await Promise.all(
          returns.map((ret) =>
            this.readBytes(ret - 3, 1).then((b) => b[0], () => -1),
          ),
        );
        for (let i = 0; i < returns.length && frames.length < MAX_FRAMES; ) {
          if (opcodes[i] === 0x20) {
            frames.push(this.makeFrame(frames.length, (returns[i] - 3) & 0xffff, "subtle"));
            i += 2;
          } else {
            i += 1;
          }
        }
      }
      response.body = { stackFrames: frames, totalFrames: frames.length };
      this.sendResponse(response);
    } catch (error) {
      this.fail(response, error);
    }
  }

  protected scopesRequest(response: DebugProtocol.ScopesResponse): void {
    response.body = {
      scopes: [
        new Scope("Registers", REGISTERS, false),
        new Scope("Flags", FLAGS, false),
        new Scope("Zero page", ZERO_PAGE, true),
        new Scope("Symbols", SYMBOLS, true),
        new Scope("Stack", STACK, true),
        new Scope("BASIC variables", BASIC_VARS, true),
      ],
    };
    this.sendResponse(response);
  }

  protected async variablesRequest(
    response: DebugProtocol.VariablesResponse,
    args: DebugProtocol.VariablesArguments,
  ): Promise<void> {
    try {
      response.body = { variables: await this.variables(args.variablesReference) };
      this.sendResponse(response);
    } catch (error) {
      this.fail(response, error);
    }
  }

  protected async variables(reference: number): Promise<DebugProtocol.Variable[]> {
    if (reference === REGISTERS || reference === FLAGS) {
      const regs = await this.registers();
      if (reference === REGISTERS) {
        return [
          this.variable("A", `&${hex(regs.a, 2)}`),
          this.variable("X", `&${hex(regs.x, 2)}`),
          this.variable("Y", `&${hex(regs.y, 2)}`),
          this.variable("S", `&${hex(regs.s, 2)}`),
          this.variable("PC", `&${hex(regs.pc, 4)}`),
          this.variable("P", `&${hex(regs.p, 2)}`),
        ];
      }
      return FLAG_NAMES.map((name, bit) => name === "-"
        ? undefined
        : this.variable(name, String(((regs.p >> bit) & 1) === 1)),
      ).filter((v): v is DebugProtocol.Variable => v !== undefined).reverse();
    }
    if (reference === ZERO_PAGE) {
      const bytes = await this.readBytes(0, 256);
      return Array.from(bytes, (b, i) => this.variable(`&${hex(i, 2)}`, `&${hex(b, 2)}`));
    }
    if (reference === STACK) {
      const regs = await this.registers();
      const page = await this.readBytes(0x100, 256);
      const rows = await stackRows(page, regs.s, this.symbols, async (address) =>
        (await this.readBytes(address, 1).catch(() => Buffer.alloc(1)))[0] === 0x20,
      );
      return rows.map((r) => {
        const item = this.variable(`&${hex(r.address, 4)}`, r.note ? `${r.value} ${r.note}` : r.value) as DebugProtocol.Variable;
        item.memoryReference = `0x${hex(r.address, 4)}`;
        return item;
      });
    }
    if (reference === BASIC_VARS) {
      return (await this.basicVariables()).map((v) => {
        const item = this.variable(v.name, v.value) as DebugProtocol.Variable;
        if (v.kind === "array") {
          item.memoryReference = `0x${hex(v.address, 4)}`;
        }
        return item;
      });
    }
    if (reference === SYMBOLS) {
      const labels = this.symbols.labels.slice(0, 500);
      const values = await Promise.all(
        labels.map((l) => this.readBytes(l.addr, 2).catch(() => Buffer.alloc(0))),
      );
      return labels.map((l, i) => {
        const v = values[i];
        const text = v.length < 2 ? "?" : `&${hex(v[0], 2)} (&${hex(v[0] | (v[1] << 8), 4)})`;
        const item = this.variable(l.name, text) as DebugProtocol.Variable;
        item.memoryReference = `0x${hex(l.addr, 4)}`;
        return item;
      });
    }
    return [];
  }

  private basicCache: BasicVariable[] | undefined;

  /** BASIC's variables, read once per stop. */
  protected async basicVariables(): Promise<BasicVariable[]> {
    this.basicCache ??= await readBasicVariables((a, n) => this.readBytes(a, n));
    return this.basicCache;
  }

  protected variable(name: string, value: string): DebugProtocol.Variable {
    return { name, value, variablesReference: 0 };
  }

  // Data breakpoints, exceptions, evaluate and register edits.

  /** The address an expression names, evaluated on the machine. */
  protected async addressOf(expression: string): Promise<number> {
    const text = translate(expression, this.symbols);
    const value = fields(await this.client.command(`eval ${text}`)).value;
    return parseInt(value, 16) & 0xffff;
  }

  protected async dataBreakpointInfoRequest(
    response: DebugProtocol.DataBreakpointInfoResponse,
    args: DebugProtocol.DataBreakpointInfoArguments,
  ): Promise<void> {
    try {
      const addr = await this.addressOf(args.name);
      const bytes = Math.min(Math.max(args.bytes ?? 1, 1), 256);
      response.body = {
        dataId: `${hex(addr, 4)}:${bytes}`,
        description: bytes === 1 ? `&${hex(addr, 4)}` : `&${hex(addr, 4)} (${bytes} bytes)`,
        accessTypes: ["read", "write", "readWrite"],
        canPersist: false,
      };
    } catch (error) {
      response.body = {
        dataId: null,
        description: error instanceof Error ? error.message : String(error),
      };
    }
    this.sendResponse(response);
  }

  protected async setDataBreakpointsRequest(
    response: DebugProtocol.SetDataBreakpointsResponse,
    args: DebugProtocol.SetDataBreakpointsArguments,
  ): Promise<void> {
    try {
      await Promise.all(
        this.dataBreakpoints.map((id) => {
          this.dapIds.delete(id);
          this.specs.delete(id);
          return this.client.command(`watch del ${id}`);
        }),
      );
      this.dataBreakpoints = [];
      const breakpoints: DebugProtocol.Breakpoint[] = [];
      for (const bp of args.breakpoints) {
        const [addrText, lenText] = bp.dataId.split(":");
        const length = parseInt(lenText ?? "1", 10) || 1;
        const kind = bp.accessType === "read" ? "r" : bp.accessType === "write" ? "w" : "rw";
        let when: string | undefined;
        if (bp.hitCondition?.trim()) {
          breakpoints.push({ verified: false, message: "hit counts are not supported on data breakpoints" });
          continue;
        }
        try {
          when = bp.condition?.trim() ? translate(bp.condition, this.symbols) : undefined;
          if (when !== undefined) {
            await this.client.command(`eval ${when}`);
          }
        } catch (error) {
          breakpoints.push({ verified: false, message: explain(error) });
          continue;
        }
        const { line, when: clientWhen } = watchCommand(
          `watch add ${addrText} ${length} ${kind}`,
          when,
          this.caps.has("wcond"),
        );
        const id = parseInt(fields(await this.client.command(line)).id, 10);
        this.specs.set(id, { kind: "watch", addr: parseInt(addrText, 16), line, when: clientWhen });
        this.dapIds.set(id, this.nextBreakpointId++);
        this.dataBreakpoints.push(id);
        breakpoints.push({ id: this.dapIds.get(id), verified: true });
      }
      response.body = { breakpoints };
      this.sendResponse(response);
    } catch (error) {
      this.fail(response, error);
    }
  }

  protected setExceptionBreakPointsRequest(
    response: DebugProtocol.SetExceptionBreakpointsResponse,
    args: DebugProtocol.SetExceptionBreakpointsArguments,
  ): void {
    this.breakOnJam = args.filters.includes("jam");
    this.sendResponse(response);
  }

  private static readonly SHORTCUTS = ["peek", "poke", "find", "trace", "regs", "dis", "type", "basic", "status", "run"];

  protected async evaluateRequest(
    response: DebugProtocol.EvaluateResponse,
    args: DebugProtocol.EvaluateArguments,
  ): Promise<void> {
    try {
      const text = args.expression.trim();
      const word = text.split(/\s+/)[0];
      if (args.context === "repl" && AcornSession.SHORTCUTS.includes(word)) {
        response.body = { result: await this.shortcut(text), variablesReference: 0 };
      } else {
        const work = bareLabel(text, this.symbols) ? undefined : workspaceName(text);
        if (work) {
          const v = await this.readBytes(work.addr, work.size);
          const n = work.size === 2 ? v[0] | (v[1] << 8) : v[0];
          response.body = {
            result: `&${hex(n, work.size * 2)} (${n})`,
            variablesReference: 0,
          };
          this.sendResponse(response);
          return;
        }
        const label = bareLabel(text, this.symbols);
        const basic = label || /^(A|X|Y|S|PC|P)$/i.test(text) || (args.context === "repl" && AcornSession.SHORTCUTS.includes(word))
          ? undefined
          : (await this.basicVariables().catch(() => [])).find((v) => v.name === text);
        if (basic) {
          response.body = { result: basic.value, variablesReference: 0 };
        } else if (label) {
          const v = await this.readBytes(label.addr, 2);
          response.body = {
            result: `&${hex(v[0], 2)} (&${hex(v[0] | (v[1] << 8), 4)})`,
            memoryReference: `0x${hex(label.addr, 4)}`,
            variablesReference: 0,
          };
        } else {
          const value = fields(
            await this.client.command(`eval ${translate(text, this.symbols)}`),
          ).value;
          response.body = {
            result: `&${value} (${parseInt(value, 16)})`,
            variablesReference: 0,
          };
        }
      }
      this.sendResponse(response);
    } catch (error) {
      this.fail(response, error);
    }
  }

  /** A server command typed in the debug console, with labels resolved. */
  private async shortcut(text: string): Promise<string> {
    const [word, ...rest] = text.split(/\s+/);
    const resolved = rest.map((w) => {
      try {
        return bareLabel(w, this.symbols) ? translate(w, this.symbols).slice(1) : w;
      } catch {
        return w;
      }
    });
    if (word === "find" && rest.length >= 3) {
      const pattern = rest.slice(2).join(" ");
      const quoted = /^"(.*)"$/.exec(pattern);
      const bytes = quoted ? Buffer.from(quoted[1], "latin1").toString("hex") : pattern;
      return this.client.command(`find ${resolved[0]} ${resolved[1]} ${bytes}`);
    }
    const line = [word, ...resolved].join(" ");
    if (word === "dis" || (word === "trace" && resolved[0] === "get")) {
      return (await this.client.payload(line)).toString("latin1").trimEnd();
    }
    if (word === "peek" && resolved.length === 1) {
      return this.client.command(`${line} 1`);
    }
    return this.client.command(line);
  }

  protected async setVariableRequest(
    response: DebugProtocol.SetVariableResponse,
    args: DebugProtocol.SetVariableArguments,
  ): Promise<void> {
    try {
      const word = args.value.trim().toLowerCase();
      const value =
        word === "true" ? 1 : word === "false" ? 0 : await this.addressOf(args.value);
      if (args.variablesReference === REGISTERS) {
        await this.client.command(`reg ${args.name} ${hex(value, 4)}`);
      } else if (args.variablesReference === FLAGS) {
        const regs = await this.registers();
        const bit = FLAG_NAMES.indexOf(args.name);
        const on = value !== 0;
        const p = on ? regs.p | (1 << bit) : regs.p & ~(1 << bit);
        await this.client.command(`reg P ${hex(p & 0xff, 2)}`);
        response.body = { value: String(on) };
        this.sendResponse(response);
        return;
      } else if (args.variablesReference === ZERO_PAGE) {
        const addr = parseInt(args.name.replace("&", ""), 16);
        await this.client.command(`poke ${hex(addr, 4)} ${hex(value & 0xff, 2)}`);
      } else {
        throw new Error("this value cannot be changed");
      }
      response.body = { value: `&${hex(value, args.name === "PC" ? 4 : 2)}` };
      this.sendResponse(response);
    } catch (error) {
      this.fail(response, error);
    }
  }

  // Disassembly and raw memory.

  private static reference(ref: string, offset = 0): number {
    const value = parseInt(ref.replace(/^(0x|&|\$)/i, ""), 16);
    if (Number.isNaN(value)) {
      throw new Error(`bad memory reference ${ref}`);
    }
    return (value + offset) & 0xffff;
  }

  private readonly disLines = async (address: number, count: number): Promise<Line[]> =>
    parseLines(
      (await this.client.payload(`dis ${hex(address, 4)} ${count}`)).toString("latin1"),
    );

  protected async disassembleRequest(
    response: DebugProtocol.DisassembleResponse,
    args: DebugProtocol.DisassembleArguments,
  ): Promise<void> {
    try {
      const base = AcornSession.reference(args.memoryReference, args.offset ?? 0);
      const skip = args.instructionOffset ?? 0;
      let lines: Line[] = [];
      if (skip < 0) {
        lines = await before(this.disLines, this.symbols, base, -skip);
      }
      const need = args.instructionCount - lines.length;
      if (need > 0) {
        const drop = Math.max(skip, 0);
        const fetched = await this.disLines(base, Math.min(need + drop, 64));
        lines = lines.concat(fetched.slice(drop, drop + need));
      }
      const resolve = args.resolveSymbols !== false;
      response.body = {
        instructions: lines.slice(0, args.instructionCount).map((l) => {
          const item: DebugProtocol.DisassembledInstruction = {
            address: `0x${hex(l.address, 4)}`,
            instructionBytes: l.bytes,
            instruction: l.text,
          };
          const label = resolve ? this.symbols.nearest(l.address) : undefined;
          if (label && label.offset === 0) {
            item.symbol = label.label.name;
          }
          const src = this.symbols.lineForAddress(l.address);
          if (src) {
            item.location = new Source(src.file.split("/").pop() ?? src.file, this.resolveSource(src.file));
            item.line = src.line;
          }
          if (l.guessed) {
            item.presentationHint = "invalid";
          }
          return item;
        }),
      };
      this.sendResponse(response);
    } catch (error) {
      this.fail(response, error);
    }
  }

  protected async readMemoryRequest(
    response: DebugProtocol.ReadMemoryResponse,
    args: DebugProtocol.ReadMemoryArguments,
  ): Promise<void> {
    try {
      const start = AcornSession.reference(args.memoryReference, args.offset ?? 0);
      const count = Math.min(args.count, 0x10000 - start);
      const parts: Buffer[] = [];
      for (let done = 0; done < count; done += 4096) {
        parts.push(await this.readBytes(start + done, Math.min(4096, count - done)));
      }
      const data = Buffer.concat(parts);
      response.body = {
        address: `0x${hex(start, 4)}`,
        data: data.toString("base64"),
        unreadableBytes: args.count - data.length,
      };
      this.sendResponse(response);
    } catch (error) {
      this.fail(response, error);
    }
  }

  protected async writeMemoryRequest(
    response: DebugProtocol.WriteMemoryResponse,
    args: DebugProtocol.WriteMemoryArguments,
  ): Promise<void> {
    try {
      const start = AcornSession.reference(args.memoryReference, args.offset ?? 0);
      const data = Buffer.from(args.data, "base64");
      if (start + data.length > 0x10000) {
        throw new Error("the write runs past &FFFF");
      }
      for (let done = 0; done < data.length; done += 100) {
        const chunk = data.subarray(done, done + 100);
        await this.client.command(`poke ${hex(start + done, 4)} ${chunk.toString("hex")}`);
      }
      response.body = { bytesWritten: data.length };
      this.sendResponse(response);
    } catch (error) {
      this.fail(response, error);
    }
  }

  /** Requests from the editor's own views, outside the debug protocol. */
  protected async customRequest(
    command: string,
    response: DebugProtocol.Response,
    args: any,
  ): Promise<void> {
    try {
      if (command === "acornTrace") {
        if (args?.action === "on") {
          await armTrace(this.client);
          this.traceArmed = true;
        } else if (args?.action === "off") {
          await disarmTrace(this.client);
          this.traceArmed = false;
        }
        const wanted = args?.action === "get" ? Math.min(Math.max(args.count ?? 64, 1), 256) : 0;
        const entries = wanted > 0 ? await readTrace(this.client, this.symbols, wanted) : [];
        response.body = { lines: entries.map(traceLine), where: entries.map((e) => e.where) };
        this.sendResponse(response);
        return;
      }
      if (command === "acornProfile") {
        const lacks = this.caps.missing("profile", "profile view");
        if (lacks !== "") {
          throw new Error(lacks);
        }
        const action = args?.action as string | undefined;
        if (action === "on" || action === "off" || action === "clear") {
          await this.client.command(`profile ${action}`);
          this.profileArmed = action === "on" ? true : action === "off" ? false : this.profileArmed;
        }
        const profile =
          action === "get" ? await readProfile(this.client, this.symbols, Math.min(Math.max(args?.count ?? 32, 1), 256)) : { total: 0, rows: [] };
        response.body = {
          total: profile.total,
          lines: profile.rows.map((r) => profileLine(r, profile.total)),
          sources: profile.rows.map((r) => (r.file ? { file: r.file, line: r.line } : null)),
        };
        this.sendResponse(response);
        return;
      }
      if (command === "acornHw") {
        const lacks = this.caps.missing("hw", "hardware register view");
        if (lacks !== "") {
          throw new Error(lacks);
        }
        const text = (await retryBusy(() => this.client.payload("hw all"))).toString("latin1");
        response.body = { groups: parseHardware(text) };
        this.sendResponse(response);
        return;
      }
      super.customRequest(command, response, args);
    } catch (error) {
      this.fail(response, error);
    }
  }

  protected async gotoTargetsRequest(
    response: DebugProtocol.GotoTargetsResponse,
    args: DebugProtocol.GotoTargetsArguments,
  ): Promise<void> {
    const addrs = this.symbols.addressesForLine(args.source.path ?? "", args.line);
    response.body = {
      targets: addrs.slice(0, 1).map((addr) => ({
        id: addr,
        label: `&${hex(addr, 4)}`,
        line: args.line,
      })),
    };
    this.sendResponse(response);
  }

  /** Move the program counter to the target and stay stopped there. */
  protected async gotoRequest(
    response: DebugProtocol.GotoResponse,
    args: DebugProtocol.GotoArguments,
  ): Promise<void> {
    try {
      await this.client.command(`reg PC ${hex(args.targetId, 4)}`);
      this.basicCache = undefined;
      const stop: Stop = { reason: "goto", pc: args.targetId, fields: {} };
      this.lastStop = stop;
      this.sendResponse(response);
      this.sendEvent(new StoppedEvent("goto", THREAD));
    } catch (error) {
      this.fail(response, error);
    }
  }

  protected async terminateRequest(
    response: DebugProtocol.TerminateResponse,
  ): Promise<void> {
    this.sendResponse(response);
    this.sendEvent(new TerminatedEvent());
  }

  /** Labels and registers that start the typed text, for the debug console. */
  protected completionsRequest(
    response: DebugProtocol.CompletionsResponse,
    args: DebugProtocol.CompletionsArguments,
  ): void {
    const head = args.text.slice(0, Math.max(args.column - 1, 0));
    const word = /[A-Za-z_.][A-Za-z0-9_.]*$/.exec(head)?.[0] ?? "";
    const wanted = word.toLowerCase();
    const names = [
      ...this.symbols.labels.map((l) => l.name),
      "A", "X", "Y", "S", "PC", "P", "ROM",
    ];
    const targets = names
      .filter((n) => wanted !== "" && n.toLowerCase().startsWith(wanted) && n !== word)
      .slice(0, 100)
      .map((label) => ({ label, start: args.column - 1 - word.length, length: word.length }));
    response.body = { targets };
    this.sendResponse(response);
  }

  protected async disconnectRequest(
    response: DebugProtocol.DisconnectResponse,
  ): Promise<void> {
    try {
      const all = [
        ...this.sourceBreakpoints.values(),
        this.functionBreakpoints,
        this.instructionBreakpoints,
      ].flat();
      if (this.stepBreakpoint !== undefined) {
        all.push(this.stepBreakpoint);
        this.stepBreakpoint = undefined;
      }
      await this.deleteAll(all);
      await Promise.all(
        this.dataBreakpoints.map((id) => this.client.command(`watch del ${id}`)),
      );
      if (this.traceArmed) {
        this.traceArmed = false;
        await disarmTrace(this.client);
      }
      if (this.profileArmed) {
        this.profileArmed = false;
        await this.client.command("profile off");
      }
      if (this.paused) {
        this.foreignResume = false;
        await this.client.command("resume");
      }
    } catch {
      // The machine is left as it is when the link is already gone.
    }
    this.ending = true;
    this.client?.close();
    this.sendResponse(response);
  }
}

function sameLine(
  a: { file: string; line: number },
  b: { file: string; line: number } | undefined,
): boolean {
  return b !== undefined && a.file === b.file && a.line === b.line;
}
