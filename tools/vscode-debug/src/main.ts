import { DebugSession } from "@vscode/debugadapter";

import { AcornSession } from "./adapter.js";

DebugSession.run(AcornSession);
