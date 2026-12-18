// One tick of the Helium release watcher: everything it decides and does, with the outside world
// (GitHub, the T3 Code webhook, KV, the clock) handed in, so that tests can stand in for it.

import { compareVersions, parseVersion, type Version } from "./version.ts";

export const USER_AGENT =
  "zelium-helium-watcher (+https://github.com/zeliumhq/zelium/tree/main/tools/helium-watcher)";
export const WARM_WORKFLOW = "warm-helium-cache.yml";

const GITHUB_API = "https://api.github.com";
const HELIUM = { linux: "imputnet/helium-linux", windows: "imputnet/helium-windows" } as const;
const BUILD_REPO = { linux: "zeliumhq/zelium-linux", windows: "zeliumhq/zelium-windows" } as const;
// zelium's main pins Helium through this submodule.
const ZELIUM = "zeliumhq/zelium";
const PIN_PATH = "helium-linux";
// How many pages of helium-linux tags to search for the pinned commit.
const TAG_PAGES = 3;

const FETCH_TIMEOUT_MS = 10_000;
// The status record is rewritten after this interval, so that it shows the watcher is alive.
const HEARTBEAT_MS = 20 * 60_000;
// Retry on the first scheduled tick after the backoff expires.
const MAX_RETRY_MINUTES = 60;
// A dispatch that keeps getting 404 is logged as a warning from this many tries on (~5 hours).
const QUIET_FAILURES = 10;
// Before acting, a tick records each action as tried, to be tried again after this long. The
// tick replaces that with how it went; only a tick that dies or cannot write KV in between leaves
// it standing, and then the action waits instead of being repeated on the next tick.
const CLAIM_MS = 60 * 60_000;
// A tick that got this late does not start actions, so that it cannot overlap the next one.
const LATE_MS = 30_000;
// KV takes one write a second to a key.
const KV_WRITE_GAP_MS = 1_100;

export const STATE_KEY = "state";
export const STATUS_KEY = "status";

type Platform = keyof typeof HELIUM;
type Action = "warm-linux" | "warm-windows" | "notify-t3";
type Relation = "newer" | "same" | "older" | "diverged";
type Level = "info" | "warn" | "error";

export interface Release {
  tag: string;
  url: string;
  publishedAt: string;
}

interface CachedRelease extends Release {
  etag?: string;
}

interface ActionState {
  /** When the action succeeded. */
  done?: string;
  failures?: number;
  /** Not to be tried again before this time (ms since the epoch). */
  nextAt?: number;
  lastError?: string;
}

/** Everything the watcher remembers between ticks, kept as one JSON value in KV. */
export interface State {
  releases: Partial<Record<Platform, CachedRelease>>;
  /** The commit of helium-linux that zelium's main pins, and the ETag it came with. */
  pin?: { sha: string; etag?: string };
  /** The helium-linux tag that points at the pinned commit; null when none does. */
  pinTag?: { sha: string; tag: string | null };
  /** How a release relates to a pinned commit that no tag points at, from GitHub's compare. */
  pinRelation?: { sha: string; tag: string; relation: Relation };
  /** Keyed by `<action> <tag>`. */
  actions: Record<string, ActionState>;
}

/** What the last tick decided, kept in KV for the deploy workflow and for people to look at. */
export interface Status {
  at: string;
  version: string;
  armed: boolean;
  lines: string[];
}

export interface Store {
  get(key: string): Promise<string | null>;
  put(key: string, value: string): Promise<void>;
}

export interface Deps {
  fetch: typeof fetch;
  store: Store;
  /** The tick's scheduled time, in ms since the epoch. */
  now: number;
  /** Off, the watcher only says what it would do. */
  armed: boolean;
  /** Leave the webhook pending while dispatching only the cache jobs. */
  warmOnly?: boolean;
  /** The running Worker version, recorded in the status. */
  version: string;
  ghToken?: string;
  t3Url?: string;
  t3Secret?: string;
  log(level: Level, message: string): void;
  /** Defaults to Date.now. */
  clock?: () => number;
  /** Defaults to setTimeout. */
  sleep?: (ms: number) => Promise<void>;
}

type Say = (level: Level, message: string) => void;

/** One tick's world: its dependencies, its state and how to save it. */
interface Tick {
  deps: Deps;
  state: State;
  say: Say;
  /** Writes the state to KV if it changed since the last write. */
  save(): Promise<void>;
  clock(): number;
  startedAt: number;
}

/** Runs one tick. Returns the lines it logged. */
export async function tick(deps: Deps): Promise<string[]> {
  const lines: string[] = [];
  const say: Say = (level, message) => {
    deps.log(level, message);
    lines.push(message);
  };

  const clock = deps.clock ?? Date.now;
  const startedAt = clock();
  let failure: unknown;

  const state = parseState(await deps.store.get(STATE_KEY));
  if (state) {
    const t: Tick = { deps, state, say, save: saver(deps, state, clock), clock, startedAt };
    try {
      await decideAndAct(t);
    } catch (error) {
      failure = error;
      say("error", `the tick failed: ${describeError(error)}`);
    }
    // Saved also when the tick failed half way, so that an action that went through stays done.
    try {
      await t.save();
    } catch (error) {
      failure ??= error;
      say("error", `saving the state failed: ${describeError(error)}`);
    }
  } else {
    // Starting over would forget which actions are done, and repeat them.
    say("error", `the stored ${STATE_KEY} is not valid: not acting until it is fixed or deleted`);
  }

  try {
    await saveStatus(deps, lines);
  } catch (error) {
    failure ??= error;
    deps.log("error", `saving the status failed: ${describeError(error)}`);
  }
  if (failure !== undefined) throw failure;
  return lines;
}

/** Writes the state when it changed, keeping writes to the key a second apart. */
function saver(deps: Deps, state: State, clock: () => number): () => Promise<void> {
  const sleep = deps.sleep ?? ((ms) => new Promise<void>((resolve) => setTimeout(resolve, ms)));
  let saved = JSON.stringify(state);
  let savedAt = -Infinity;
  return async () => {
    const text = JSON.stringify(state);
    if (text === saved) return;
    const wait = savedAt + KV_WRITE_GAP_MS - clock();
    if (wait > 0) await sleep(wait);
    await deps.store.put(STATE_KEY, text);
    saved = text;
    savedAt = clock();
  };
}

async function decideAndAct(t: Tick): Promise<void> {
  const { deps, state, say } = t;
  if (!deps.ghToken) {
    say("error", "GH_TOKEN is not set: cannot read anything from GitHub");
    return;
  }

  const [linux, windows] = await Promise.all([
    readRelease(deps, state, "linux", say),
    readRelease(deps, state, "windows", say),
  ]);
  if (!linux) {
    say("warn", "no stable helium-linux release known yet");
    return;
  }
  const tag = linux.tag;
  const version = parseVersion(tag);
  if (!version) {
    say("warn", `helium-linux ${tag} is not a version of the form a.b.c.d: ignored`);
    return;
  }
  const releases = `helium-linux ${tag}, helium-windows ${windows?.tag ?? "unknown"}`;

  const done = (action: Action) => state.actions[actionKey(action, tag)]?.done !== undefined;
  const windowsHasTag = windows?.tag === tag;
  if (deps.warmOnly) say("info", "cache warm-ups only: T3 disabled");
  const open: Action[] = (["warm-linux", "warm-windows", "notify-t3"] as const).filter(
    (action) =>
      !done(action) &&
      !(deps.warmOnly && action === "notify-t3") &&
      (action !== "warm-windows" || windowsHasTag),
  );
  if (open.length === 0) {
    say(
      "info",
      `${releases}: nothing to do, ` +
        (windowsHasTag ? `everything for ${tag} is done` : `waiting for helium-windows ${tag}`),
    );
    return;
  }

  const pinSha = await readPin(deps, state, say);
  if (!pinSha) return;
  const pinned = await relateToPin(deps, state, pinSha, tag, version, say);
  if (!pinned) return;
  say("info", `${releases}, zelium pins ${pinned.name}`);
  prune(state, pinned.version);

  // A release is acted on only when it is newer than what zelium pins. The one exception: when
  // zelium already moved to it because of this watcher, a Windows release that comes out later
  // still gets its cache warmed.
  const started = done("warm-linux") || done("notify-t3");
  const allowed = (action: Action) =>
    pinned.relation === "newer" ||
    (action === "warm-windows" && pinned.relation === "same" && started);
  const todo = open.filter(allowed);
  if (todo.length === 0) {
    if (pinned.relation === "diverged") {
      say("warn", `helium-linux ${tag} and the pinned ${pinned.name} have diverged: not acting`);
    } else {
      say("info", `nothing to do: helium-linux ${tag} is not newer than the pinned ${pinned.name}`);
    }
    return;
  }

  const due = todo.filter(
    (action) => (state.actions[actionKey(action, tag)]?.nextAt ?? 0) <= deps.now,
  );
  for (const action of todo.filter((action) => !due.includes(action))) {
    const entry = state.actions[actionKey(action, tag)]!;
    say(
      "info",
      `${describeAction(action, tag)}: next try at ${new Date(entry.nextAt!).toISOString()} ` +
        `after ${entry.failures} failed (last: ${entry.lastError})`,
    );
  }
  if (due.length === 0) return;

  if (!deps.armed) {
    say("info", wouldLine(due, tag));
    return;
  }
  if (t.clock() - t.startedAt > LATE_MS) {
    say("warn", "this tick ran late: leaving the actions to the next one");
    return;
  }

  // Recorded as tried before trying, so that a tick that cannot record how it went does not
  // leave them to be repeated on the next one.
  const before = new Map(due.map((action) => [action, state.actions[actionKey(action, tag)]]));
  for (const [action, previous] of before) {
    state.actions[actionKey(action, tag)] = {
      failures: previous?.failures ?? 0,
      nextAt: deps.now + CLAIM_MS,
      lastError: "a tick took it on and did not record how it went",
    };
  }
  try {
    await t.save();
  } catch (error) {
    for (const [action, previous] of before) {
      if (previous) state.actions[actionKey(action, tag)] = previous;
      else delete state.actions[actionKey(action, tag)];
    }
    say(
      "error",
      `recording the actions before taking them failed (${describeError(error)}): not acting`,
    );
    return;
  }
  for (const action of due) {
    await perform(deps, state, action, linux, say);
  }
}

/** "would dispatch warm-helium-cache 0.23.3.1 for linux and windows, would notify T3" */
function wouldLine(due: Action[], tag: string): string {
  const platforms = (["linux", "windows"] as const).filter((p) => due.includes(`warm-${p}`));
  const parts: string[] = [];
  if (platforms.length > 0) {
    parts.push(
      `would dispatch ${WARM_WORKFLOW.replace(/\.yml$/, "")} ${tag} for ${platforms.join(" and ")}`,
    );
  }
  if (due.includes("notify-t3")) {
    parts.push(platforms.length > 0 ? "would notify T3" : `would notify T3 of helium-linux ${tag}`);
  }
  return parts.join(", ");
}

function describeAction(action: Action, tag: string): string {
  switch (action) {
    case "warm-linux":
      return `${WARM_WORKFLOW} ${tag} on ${BUILD_REPO.linux}`;
    case "warm-windows":
      return `${WARM_WORKFLOW} ${tag} on ${BUILD_REPO.windows}`;
    case "notify-t3":
      return `T3 notice of helium-linux ${tag}`;
  }
}

function actionKey(action: Action, tag: string): string {
  return `${action} ${tag}`;
}

interface Outcome {
  ok: boolean;
  /** An expected failure that is only logged, such as a workflow that does not exist yet. */
  quiet?: boolean;
  error?: string;
}

async function perform(deps: Deps, state: State, action: Action, linux: Release, say: Say) {
  const key = actionKey(action, linux.tag);
  let outcome: Outcome;
  try {
    outcome =
      action === "notify-t3"
        ? await notifyT3(deps, linux)
        : await dispatchWarm(deps, action === "warm-linux" ? "linux" : "windows", linux.tag);
  } catch (error) {
    outcome = { ok: false, error: describeError(error) };
  }

  if (outcome.ok) {
    state.actions[key] = { done: new Date(deps.now).toISOString() };
    say("info", `done: ${describeAction(action, linux.tag)}`);
    return;
  }
  const previous = state.actions[key];
  const failures = (previous?.failures ?? 0) + 1;
  const minutes = Math.min(MAX_RETRY_MINUTES, 2 ** (failures - 1));
  state.actions[key] = {
    failures,
    nextAt: deps.now + minutes * 60_000,
    lastError: outcome.error,
  };
  say(
    !outcome.quiet ? "error" : failures < QUIET_FAILURES ? "info" : "warn",
    `${describeAction(action, linux.tag)}: ${outcome.error}; retry eligible in ${minutes} min`,
  );
}

async function dispatchWarm(deps: Deps, platform: Platform, tag: string): Promise<Outcome> {
  const response = await github(
    deps,
    `repos/${BUILD_REPO[platform]}/actions/workflows/${WARM_WORKFLOW}/dispatches`,
    { method: "POST", body: JSON.stringify({ ref: "main", inputs: { "helium-tag": tag } }) },
  );
  if (response.ok) return { ok: true };
  if (response.status === 404) {
    return {
      ok: false,
      quiet: true,
      error: "404, the workflow is not there yet (or the token cannot see the repository)",
    };
  }
  return { ok: false, error: `${response.status} ${await githubMessage(response)}` };
}

async function notifyT3(deps: Deps, release: Release): Promise<Outcome> {
  if (!deps.t3Url || !deps.t3Secret) {
    return { ok: false, error: "T3_WEBHOOK_URL or T3_WEBHOOK_SECRET is not set" };
  }
  const body = JSON.stringify({
    event: "helium-release",
    platform: "linux",
    tag: release.tag,
    url: release.url,
    published_at: release.publishedAt,
  });
  const response = await deps.fetch(deps.t3Url, {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
      "User-Agent": USER_AGENT,
      "X-Zelium-Signature": `sha256=${await hmacSha256Hex(deps.t3Secret, body)}`,
    },
    body,
    // A redirect would hand the signed body to somewhere else: refuse it.
    redirect: "manual",
    signal: AbortSignal.timeout(FETCH_TIMEOUT_MS),
  });
  await response.body?.cancel();
  // Only the status: the webhook's URL and answers stay out of the logs.
  if (response.status >= 200 && response.status < 300) return { ok: true };
  return { ok: false, error: `the webhook answered ${response.status}` };
}

export async function hmacSha256Hex(secret: string, message: string): Promise<string> {
  const encoder = new TextEncoder();
  const key = await crypto.subtle.importKey(
    "raw",
    encoder.encode(secret),
    { name: "HMAC", hash: "SHA-256" },
    false,
    ["sign"],
  );
  const signature = new Uint8Array(await crypto.subtle.sign("HMAC", key, encoder.encode(message)));
  return Array.from(signature, (byte) => byte.toString(16).padStart(2, "0")).join("");
}

/** The latest stable release of a Helium repository, or the last one seen when GitHub fails. */
async function readRelease(
  deps: Deps,
  state: State,
  platform: Platform,
  say: Say,
): Promise<Release | undefined> {
  const cached = state.releases[platform];
  const repo = HELIUM[platform];
  let response: Response;
  try {
    response = await github(deps, `repos/${repo}/releases/latest`, { etag: cached?.etag });
  } catch (error) {
    say("warn", `${repo}: reading the latest release failed (${describeError(error)})`);
    return cached;
  }
  if (response.status === 304 && cached) {
    await response.body?.cancel();
    return cached;
  }
  if (!response.ok) {
    say(
      "warn",
      `${repo}: reading the latest release failed (${response.status} ${await githubMessage(response)})`,
    );
    return cached;
  }
  const body = (await response.json()) as Record<string, unknown>;
  const tag = body.tag_name;
  if (typeof tag !== "string" || body.draft === true || body.prerelease === true) {
    say("warn", `${repo}: the latest release is not a stable release with a tag: ignored`);
    return cached;
  }
  const release: CachedRelease = {
    tag,
    url:
      typeof body.html_url === "string"
        ? body.html_url
        : `https://github.com/${repo}/releases/tag/${tag}`,
    publishedAt: typeof body.published_at === "string" ? body.published_at : "",
  };
  const etag = response.headers.get("etag");
  if (etag) release.etag = etag;
  state.releases[platform] = release;
  return release;
}

/** The helium-linux commit zelium's main pins, or the last one seen when GitHub fails. */
async function readPin(deps: Deps, state: State, say: Say): Promise<string | undefined> {
  const cached = state.pin;
  let response: Response;
  try {
    response = await github(deps, `repos/${ZELIUM}/contents/${PIN_PATH}?ref=main`, {
      etag: cached?.etag,
    });
  } catch (error) {
    say("warn", `${ZELIUM}: reading the ${PIN_PATH} pin failed (${describeError(error)})`);
    return cached?.sha;
  }
  if (response.status === 304 && cached) {
    await response.body?.cancel();
    return cached.sha;
  }
  if (!response.ok) {
    say(
      "warn",
      `${ZELIUM}: reading the ${PIN_PATH} pin failed (${response.status} ${await githubMessage(response)})`,
    );
    return cached?.sha;
  }
  const body = (await response.json()) as Record<string, unknown>;
  if (
    body.type !== "submodule" ||
    typeof body.sha !== "string" ||
    !/^[0-9a-f]{40}$/.test(body.sha)
  ) {
    say("error", `${ZELIUM}: ${PIN_PATH} on main is not a submodule: not acting`);
    return undefined;
  }
  const etag = response.headers.get("etag");
  state.pin = etag ? { sha: body.sha, etag } : { sha: body.sha };
  return body.sha;
}

interface Pinned {
  relation: Relation;
  /** The pinned tag, or the start of the pinned commit when no tag points at it. */
  name: string;
  /** The pinned version, when the pinned commit is a release. */
  version?: Version;
}

/** How a helium-linux release relates to the pinned commit; undefined when that is not known. */
async function relateToPin(
  deps: Deps,
  state: State,
  sha: string,
  tag: string,
  version: Version,
  say: Say,
): Promise<Pinned | undefined> {
  if (state.pinTag?.sha !== sha) {
    try {
      state.pinTag = { sha, tag: await findTag(deps, sha) };
    } catch (error) {
      say(
        "warn",
        `${HELIUM.linux}: looking up the tag of ${sha.slice(0, 12)} failed (${describeError(error)})`,
      );
      return undefined;
    }
  }
  const pinnedTag = state.pinTag.tag;
  const pinnedVersion = pinnedTag === null ? null : parseVersion(pinnedTag);
  if (pinnedTag !== null && pinnedVersion) {
    const order = compareVersions(version, pinnedVersion);
    return {
      relation: order > 0 ? "newer" : order === 0 ? "same" : "older",
      name: pinnedTag,
      version: pinnedVersion,
    };
  }

  // No release tag points at the pinned commit: let GitHub say whether the release contains it.
  const name = sha.slice(0, 12);
  const known = state.pinRelation;
  if (known?.sha === sha && known.tag === tag) return { relation: known.relation, name };
  let response: Response;
  try {
    response = await github(
      deps,
      `repos/${HELIUM.linux}/compare/${sha}...${encodeURIComponent(tag)}?per_page=1`,
    );
  } catch (error) {
    say("warn", `${HELIUM.linux}: comparing ${name} with ${tag} failed (${describeError(error)})`);
    return undefined;
  }
  if (!response.ok) {
    say(
      "warn",
      `${HELIUM.linux}: comparing ${name} with ${tag} failed (${response.status} ${await githubMessage(response)})`,
    );
    return undefined;
  }
  const status = ((await response.json()) as Record<string, unknown>).status;
  const relation: Relation | undefined =
    status === "ahead"
      ? "newer"
      : status === "identical"
        ? "same"
        : status === "behind"
          ? "older"
          : status === "diverged"
            ? "diverged"
            : undefined;
  if (!relation) {
    say("warn", `${HELIUM.linux}: comparing ${name} with ${tag} gave an unknown status`);
    return undefined;
  }
  state.pinRelation = { sha, tag, relation };
  return { relation, name };
}

/** The helium-linux tag that points at a commit, or null when none does. Throws when GitHub fails. */
async function findTag(deps: Deps, sha: string): Promise<string | null> {
  for (let page = 1; page <= TAG_PAGES; page++) {
    const response = await github(deps, `repos/${HELIUM.linux}/tags?per_page=100&page=${page}`);
    if (!response.ok) throw new Error(`${response.status} ${await githubMessage(response)}`);
    const tags = (await response.json()) as Array<{ name?: unknown; commit?: { sha?: unknown } }>;
    // Several tags can point at one commit: the newest version wins.
    let best: { name: string; version: Version } | undefined;
    for (const tag of tags) {
      if (tag.commit?.sha !== sha || typeof tag.name !== "string") continue;
      const version = parseVersion(tag.name);
      if (version && (!best || compareVersions(version, best.version) > 0)) {
        best = { name: tag.name, version };
      }
    }
    if (best) return best.name;
    if (tags.length < 100) break;
  }
  return null;
}

/** Forgets actions for releases older than the pinned one: nothing can happen to them anymore. */
function prune(state: State, pinned: Version | undefined) {
  if (!pinned) return;
  for (const key of Object.keys(state.actions)) {
    const version = parseVersion(key.slice(key.indexOf(" ") + 1));
    if (!version || compareVersions(version, pinned) < 0) delete state.actions[key];
  }
}

function github(
  deps: Deps,
  path: string,
  options: { method?: string; body?: string; etag?: string | undefined } = {},
): Promise<Response> {
  const headers: Record<string, string> = {
    Accept: "application/vnd.github+json",
    Authorization: `Bearer ${deps.ghToken}`,
    "User-Agent": USER_AGENT,
    "X-GitHub-Api-Version": "2022-11-28",
  };
  if (options.etag) headers["If-None-Match"] = options.etag;
  if (options.body !== undefined) headers["Content-Type"] = "application/json";
  return deps.fetch(`${GITHUB_API}/${path}`, {
    method: options.method ?? "GET",
    headers,
    body: options.body,
    signal: AbortSignal.timeout(FETCH_TIMEOUT_MS),
  });
}

/** The message of a GitHub error response, short. */
async function githubMessage(response: Response): Promise<string> {
  let text = "";
  try {
    text = await response.text();
    const message = (JSON.parse(text) as { message?: unknown }).message;
    if (typeof message === "string") text = message;
  } catch {
    // Not JSON: the text itself, if any.
  }
  return text.replace(/\s+/g, " ").trim().slice(0, 200);
}

function describeError(error: unknown): string {
  if (error instanceof Error) return `${error.name}: ${error.message}`.slice(0, 200);
  return String(error).slice(0, 200);
}

/** The stored state; a fresh one when there is none, null when what is stored is not valid. */
function parseState(text: string | null): State | null {
  if (text === null) return { releases: {}, actions: {} };
  try {
    const value = JSON.parse(text) as Partial<State> | null;
    if (
      value &&
      typeof value === "object" &&
      value.releases &&
      typeof value.releases === "object" &&
      value.actions &&
      typeof value.actions === "object"
    ) {
      return value as State;
    }
  } catch {
    // Handled below.
  }
  return null;
}

async function saveStatus(deps: Deps, lines: string[]) {
  const status: Status = {
    at: new Date(deps.now).toISOString(),
    version: deps.version,
    armed: deps.armed,
    lines,
  };
  let previous: Partial<Status> | null = null;
  try {
    previous = JSON.parse((await deps.store.get(STATUS_KEY)) ?? "null") as Partial<Status> | null;
  } catch {
    previous = null;
  }
  const changed =
    !previous ||
    previous.version !== status.version ||
    previous.armed !== status.armed ||
    JSON.stringify(previous.lines) !== JSON.stringify(status.lines) ||
    !(deps.now - Date.parse(previous.at ?? "") < HEARTBEAT_MS);
  if (changed) await deps.store.put(STATUS_KEY, JSON.stringify(status));
}
