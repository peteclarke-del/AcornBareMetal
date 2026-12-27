import * as fs from "node:fs";
import * as os from "node:os";

/** Where a remembered password lives; VS Code SecretStorage fits this. */
export interface SecretStore {
  get(key: string): PromiseLike<string | undefined>;
  store(key: string, value: string): PromiseLike<void>;
  delete(key: string): PromiseLike<void>;
}

export interface PasswordTarget {
  host: string;
  port: number;
  /** A password given in a launch configuration (kept in memory only). */
  password?: string;
  passwordFile?: string;
  /** Name of the environment variable to read; default ACORN_PASSWORD. */
  passwordEnv?: string;
}

export interface PasswordPrompt {
  /** Ask for a password; `remember` says whether to keep it. */
  ask(key: string): PromiseLike<{ password: string; remember: boolean } | undefined>;
}

export const secretKey = (t: { host: string; port: number }): string =>
  `acorn.password:${t.host}:${t.port}`;

export function readPasswordFile(file: string): string {
  const path = file.replace(/^~(?=\/|$)/, os.homedir());
  try {
    return fs.readFileSync(path, "utf8").trim();
  } catch (error) {
    throw new Error(
      `cannot read the password file ${file}: ${(error as NodeJS.ErrnoException).code ?? error}`,
    );
  }
}

/**
 * The password for a target, from the first source that has one: the
 * configuration, a password file, the environment, the secret store, then a
 * prompt. A typed password is stored only when the person agrees.
 */
export async function resolvePassword(
  target: PasswordTarget,
  store: SecretStore,
  prompt: PasswordPrompt,
  env: NodeJS.ProcessEnv = process.env,
): Promise<string | undefined> {
  if (target.password !== undefined) {
    return target.password;
  }
  if (target.passwordFile) {
    return readPasswordFile(target.passwordFile);
  }
  const fromEnv = env[target.passwordEnv || "ACORN_PASSWORD"];
  if (fromEnv !== undefined && fromEnv !== "") {
    return fromEnv;
  }
  const key = secretKey(target);
  const kept = await store.get(key);
  if (kept !== undefined) {
    return kept;
  }
  const typed = await prompt.ask(`${target.host}:${target.port}`);
  if (typed === undefined) {
    return undefined;
  }
  if (typed.remember) {
    await store.store(key, typed.password);
  }
  return typed.password;
}

/**
 * As `resolvePassword`, then checks the password with `verify`. A stored
 * password that is refused is forgotten and the person is asked once more;
 * a refused password from any other source is an error to show.
 */
export async function resolveVerified(
  target: PasswordTarget,
  store: SecretStore,
  prompt: PasswordPrompt,
  verify: (password: string | undefined) => PromiseLike<void>,
  refused: (error: unknown) => boolean,
  env: NodeJS.ProcessEnv = process.env,
): Promise<string | undefined> {
  for (let tries = 0; ; tries++) {
    const password = await resolvePassword(target, store, prompt, env);
    try {
      await verify(password);
      return password;
    } catch (error) {
      const key = secretKey(target);
      if (!refused(error) || tries > 0 || (await store.get(key)) !== password) {
        throw error;
      }
      await store.delete(key);
    }
  }
}
