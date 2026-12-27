/** Where a remembered password lives; VS Code SecretStorage fits this. */
export interface SecretStore {
  get(key: string): PromiseLike<string | undefined>;
  store(key: string, value: string): PromiseLike<void>;
  delete(key: string): PromiseLike<void>;
}

export interface PasswordTarget {
  host: string;
  port: number;
}

export interface PasswordPrompt {
  /** Ask for a password; `remember` says whether to keep it. */
  ask(key: string): PromiseLike<{ password: string; remember: boolean } | undefined>;
}

export const secretKey = (t: { host: string; port: number }): string =>
  `acorn.password:${t.host}:${t.port}`;

export const passwordRefusal = (target: PasswordTarget): string =>
  `No control port password for ${target.host}:${target.port}. Run 'Acorn: Set control password' or enter it when asked.`;

/** Configuration keys that would put a password in a workspace file. */
export const PASSWORD_CONFIG_KEYS = ["password", "passwordFile", "passwordEnv"] as const;

/** The first password key a launch configuration carries, if any. */
export function configPasswordKey(config: Record<string, unknown>): string | undefined {
  return PASSWORD_CONFIG_KEYS.find((k) => config[k] !== undefined);
}

/**
 * The password for a target: the secret store, else a prompt. It never comes
 * from a configuration or a workspace file. A typed password is stored only
 * when the person agrees. Cancelling the prompt throws, saying what to do.
 */
export async function resolvePassword(
  target: PasswordTarget,
  store: SecretStore,
  prompt: PasswordPrompt,
): Promise<string> {
  const key = secretKey(target);
  const kept = await store.get(key);
  if (kept !== undefined) {
    return kept;
  }
  const typed = await prompt.ask(`${target.host}:${target.port}`);
  if (typed === undefined) {
    throw new Error(passwordRefusal(target));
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
  verify: (password: string) => PromiseLike<void>,
  refused: (error: unknown) => boolean,
): Promise<string> {
  for (let tries = 0; ; tries++) {
    const password = await resolvePassword(target, store, prompt);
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
