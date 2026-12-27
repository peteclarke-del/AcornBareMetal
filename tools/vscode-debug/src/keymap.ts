/** Key names the control port's `key` command takes, by `KeyboardEvent.code`. */
const NAMED: Record<string, string> = {
  Enter: "return",
  NumpadEnter: "return",
  Space: "space",
  Backspace: "delete",
  Delete: "delete",
  Escape: "escape",
  Tab: "tab",
  ArrowLeft: "left",
  ArrowRight: "right",
  ArrowUp: "up",
  ArrowDown: "down",
  ShiftLeft: "shift",
  ShiftRight: "shift",
  ControlLeft: "ctrl",
  ControlRight: "ctrl",
  CapsLock: "caps_lock",
  End: "copy",
  Minus: "-",
  Equal: "=",
  BracketLeft: "[",
  BracketRight: "]",
  Semicolon: ";",
  Quote: "'",
  Backslash: "\\",
  Comma: ",",
  Period: ".",
  Slash: "/",
  Backquote: "`",
};

/** The control-port key name for a DOM key code, or undefined if the machine has no such key. */
export function keyName(code: string): string | undefined {
  const letter = /^Key([A-Z])$/.exec(code);
  if (letter) {
    return letter[1].toLowerCase();
  }
  const digit = /^(?:Digit|Numpad)(\d)$/.exec(code);
  if (digit) {
    return digit[1];
  }
  const fn = /^F(\d{1,2})$/.exec(code);
  if (fn && parseInt(fn[1], 10) <= 12) {
    return `f${fn[1]}`;
  }
  return NAMED[code];
}

/**
 * Turns key events into `key NAME 0|1` commands and remembers what is held,
 * so a lost focus can release every key and none stays stuck down.
 */
export class KeyPress {
  private readonly held = new Set<string>();

  constructor(private readonly send: (line: string) => void) {}

  event(code: string, down: boolean): void {
    const name = keyName(code);
    if (name === undefined) {
      return;
    }
    if (down) {
      if (this.held.has(code)) {
        return;
      }
      this.held.add(code);
    } else if (!this.held.delete(code)) {
      return;
    }
    // Left and right Shift are one key to the machine: it changes with the first down and the last up.
    const others = [...this.held].filter((c) => keyName(c) === name).length;
    if (down ? others === 1 : others === 0) {
      this.send(`key ${name} ${down ? 1 : 0}`);
    }
  }

  releaseAll(): void {
    for (const code of [...this.held]) {
      this.event(code, false);
    }
  }
}
