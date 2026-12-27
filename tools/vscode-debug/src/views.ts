import * as vscode from "vscode";

/** A flat or two-level list of text rows that a view shows. */
export interface Row {
  label: string;
  description?: string;
  /** Opens this source line when the row is clicked. */
  source?: { file: string; line: number };
  children?: Row[];
}

/** A tree view over rows that the owner replaces and refreshes. */
export class RowTree implements vscode.TreeDataProvider<Row> {
  private readonly changed = new vscode.EventEmitter<void>();
  readonly onDidChangeTreeData = this.changed.event;
  rows: Row[] = [];

  set(rows: Row[]): void {
    this.rows = rows;
    this.changed.fire();
  }

  getTreeItem(row: Row): vscode.TreeItem {
    const item = new vscode.TreeItem(
      row.label,
      row.children ? vscode.TreeItemCollapsibleState.Expanded : vscode.TreeItemCollapsibleState.None,
    );
    item.description = row.description;
    if (row.source) {
      item.command = {
        command: "vscode.open",
        title: "Open source",
        arguments: [
          vscode.Uri.file(row.source.file),
          { selection: new vscode.Range(row.source.line - 1, 0, row.source.line - 1, 0) },
        ],
      };
    }
    return item;
  }

  getChildren(row?: Row): Row[] {
    return row ? (row.children ?? []) : this.rows;
  }
}

/** Ask the running Acorn debug session for something, or null when none runs. */
export async function sessionRequest<T>(command: string, args: object): Promise<T | null> {
  const session = vscode.debug.activeDebugSession;
  if (!session || session.type !== "acorn-pi") {
    return null;
  }
  return (await session.customRequest(command, args)) as T;
}

/** Call `refresh` each time an Acorn session stops. */
export function onStop(refresh: () => void): vscode.Disposable {
  return vscode.debug.registerDebugAdapterTrackerFactory("acorn-pi", {
    createDebugAdapterTracker: () => ({
      onDidSendMessage: (m: { type?: string; event?: string }) => {
        if (m.type === "event" && m.event === "stopped") {
          refresh();
        }
      },
    }),
  });
}
