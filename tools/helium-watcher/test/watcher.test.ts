import assert from "node:assert/strict";
import { createHmac } from "node:crypto";
import { describe, it } from "node:test";

import {
  STATE_KEY,
  STATUS_KEY,
  USER_AGENT,
  tick,
  type Deps,
  type State,
  type Status,
} from "../src/watcher.ts";

const MINUTE = 60_000;
const START = Date.parse("2026-12-17T12:00:00Z");
const PIN_0_23_0_1 = "06097161ed8de8502f82d49afbacfa78f259da76";
const PIN_0_23_3_1 = "83f1451d2e01c4ac05805efda5a3232b807dcd61";
const UNTAGGED = "1111111111111111111111111111111111111111";
const GH_TOKEN = "github_pat_test";
const T3_URL = "https://t3.example/hooks/zelium";
const T3_SECRET = "0123456789abcdef";
const WOULD_ALL =
  "would dispatch warm-helium-cache 0.23.3.1 for linux and windows, would notify T3";

interface Call {
  method: string;
  url: string;
  headers: Record<string, string>;
  body?: string;
}

interface Release {
  tag_name: string;
  html_url?: string;
  published_at?: string;
  draft?: boolean;
  prerelease?: boolean;
}

/** GitHub, the T3 webhook and KV as the watcher sees them, all changeable between ticks. */
class World {
  releases: { linux?: Release | number; windows?: Release | number } = {
    linux: release("0.23.3.1", "linux"),
    windows: release("0.23.3.1", "windows"),
  };
  pin: string | number = PIN_0_23_0_1;
  tags: Array<[string, string]> = [
    ["0.23.3.1", PIN_0_23_3_1],
    ["0.23.1.1", "9949b8b0e65b0e1d649b388e3b66e9fae335a22e"],
    ["0.23.0.1", PIN_0_23_0_1],
  ];
  compareStatus = "ahead";
  dispatch: Record<"linux" | "windows", number> = { linux: 204, windows: 204 };
  webhook = 202;
  failNetwork = new Set<string>();

  kv = new Map<string, string>();
  writes: string[] = [];
  /** Which writes to fail, counted from 1 over the world's life. */
  failWrites = new Set<number>();
  sleeps: number[] = [];
  calls: Call[] = [];
  logs: Array<[string, string]> = [];
  now = START;

  deps(overrides: Partial<Deps> = {}): Deps {
    return {
      fetch: (input, init) => this.fetch(input, init),
      store: {
        get: async (key) => this.kv.get(key) ?? null,
        put: async (key, value) => {
          this.writes.push(key);
          if (this.failWrites.has(this.writes.length)) throw new Error("KV write failed");
          this.kv.set(key, value);
        },
      },
      now: this.now,
      armed: true,
      version: "v1",
      ghToken: GH_TOKEN,
      t3Url: T3_URL,
      t3Secret: T3_SECRET,
      log: (level, message) => this.logs.push([level, message]),
      sleep: async (ms) => {
        this.sleeps.push(ms);
      },
      ...overrides,
    };
  }

  /** Runs a tick, then moves the clock a minute on. Returns only this tick's calls. */
  async tick(overrides: Partial<Deps> = {}): Promise<{ lines: string[]; calls: Call[] }> {
    const first = this.calls.length;
    const logs = this.logs.length;
    let lines: string[];
    try {
      lines = await tick(this.deps(overrides));
    } catch {
      lines = this.logs.slice(logs).map(([, message]) => message);
    }
    this.now += MINUTE;
    return { lines, calls: this.calls.slice(first) };
  }

  state(): State {
    return JSON.parse(this.kv.get(STATE_KEY)!) as State;
  }

  status(): Status {
    return JSON.parse(this.kv.get(STATUS_KEY)!) as Status;
  }

  private async fetch(input: RequestInfo | URL, init?: RequestInit): Promise<Response> {
    const url = String(input);
    const headers = Object.fromEntries(new Headers(init?.headers).entries());
    const method = init?.method ?? "GET";
    const call: Call = { method, url, headers };
    if (typeof init?.body === "string") call.body = init.body;
    this.calls.push(call);
    if ([...this.failNetwork].some((part) => url.includes(part)))
      throw new TypeError("network down");

    if (url === T3_URL) return new Response(null, { status: this.webhook });
    const path = url.replace("https://api.github.com/", "");
    const conditional = (body: unknown) => {
      const text = JSON.stringify(body);
      const etag = `W/"${createHmac("sha256", "etag").update(text).digest("hex").slice(0, 16)}"`;
      if (headers["if-none-match"] === etag) return new Response(null, { status: 304 });
      return Response.json(body, { headers: { etag } });
    };

    let match = /^repos\/imputnet\/helium-(linux|windows)\/releases\/latest$/.exec(path);
    if (match) {
      const value = this.releases[match[1] as "linux" | "windows"];
      if (value === undefined) return Response.json({ message: "Not Found" }, { status: 404 });
      if (typeof value === "number") return Response.json({ message: "boom" }, { status: value });
      return conditional(value);
    }
    if (path === "repos/zeliumhq/zelium/contents/helium-linux?ref=main") {
      if (typeof this.pin === "number")
        return Response.json({ message: "boom" }, { status: this.pin });
      return conditional({ type: "submodule", name: "helium-linux", sha: this.pin });
    }
    match = /^repos\/imputnet\/helium-linux\/tags\?per_page=100&page=(\d+)$/.exec(path);
    if (match) {
      const page = Number(match[1]);
      const tags = this.tags.slice((page - 1) * 100, page * 100);
      return Response.json(tags.map(([name, sha]) => ({ name, commit: { sha } })));
    }
    match =
      /^repos\/imputnet\/helium-linux\/compare\/([0-9a-f]{40})\.\.\.([^?]+)\?per_page=1$/.exec(
        path,
      );
    if (match) return Response.json({ status: this.compareStatus });
    match =
      /^repos\/zeliumhq\/zelium-(linux|windows)\/actions\/workflows\/warm-helium-cache\.yml\/dispatches$/.exec(
        path,
      );
    if (match && method === "POST") {
      const status = this.dispatch[match[1] as "linux" | "windows"];
      if (status === 204) return new Response(null, { status });
      return Response.json(
        { message: status === 404 ? "Not Found" : "Unexpected inputs provided" },
        { status },
      );
    }
    return Response.json({ message: `unexpected ${method} ${url}` }, { status: 500 });
  }
}

function release(tag: string, platform: "linux" | "windows"): Release {
  return {
    tag_name: tag,
    html_url: `https://github.com/imputnet/helium-${platform}/releases/tag/${tag}`,
    published_at: platform === "linux" ? "2026-12-16T14:49:32Z" : "2026-12-16T15:22:02Z",
    draft: false,
    prerelease: false,
  };
}

const posts = (calls: Call[]) => calls.filter((call) => call.method === "POST");
const dispatched = (calls: Call[]) =>
  posts(calls)
    .filter((call) => call.url.includes("/dispatches"))
    .map((call) => `${/zelium-(linux|windows)/.exec(call.url)![1]} ${call.body}`);
const notified = (calls: Call[]) => posts(calls).filter((call) => call.url === T3_URL);

describe("disarmed", () => {
  it("says what it would do, sends nothing and marks nothing done", async () => {
    const world = new World();
    const { lines, calls } = await world.tick({ armed: false });

    assert.deepEqual(lines, [
      "helium-linux 0.23.3.1, helium-windows 0.23.3.1, zelium pins 0.23.0.1",
      WOULD_ALL,
    ]);
    assert.deepEqual(posts(calls), []);
    assert.deepEqual(world.state().actions, {});
    assert.equal(world.status().armed, false);
    assert.deepEqual(world.status().lines, lines);

    // It goes on saying so every tick, and an armed tick afterwards does the work.
    assert.deepEqual((await world.tick({ armed: false })).lines.at(-1), WOULD_ALL);
    const armed = await world.tick();
    assert.equal(dispatched(armed.calls).length, 2);
    assert.equal(notified(armed.calls).length, 1);
  });

  it("names only what is left", async () => {
    const world = new World();
    world.releases.windows = release("0.23.1.1", "windows");
    assert.equal(
      (await world.tick({ armed: false })).lines.at(-1),
      "would dispatch warm-helium-cache 0.23.3.1 for linux, would notify T3",
    );
  });
});

describe("cache warm-ups only", () => {
  it("dispatches each job once and leaves the T3 notice pending", async () => {
    const world = new World();
    const first = await world.tick({ warmOnly: true });
    assert.equal(dispatched(first.calls).length, 2);
    assert.deepEqual(notified(first.calls), []);
    assert.deepEqual(posts((await world.tick({ warmOnly: true })).calls), []);
    assert.equal(world.state().actions["notify-t3 0.23.3.1"], undefined);
    const enabled = await world.tick();
    assert.equal(notified(enabled.calls).length, 1);
    assert.deepEqual(dispatched(enabled.calls), []);
  });
});

describe("armed", () => {
  it("dispatches both warm-ups and notifies T3 once, signed", async () => {
    const world = new World();
    const { calls } = await world.tick();

    assert.deepEqual(dispatched(calls), [
      'linux {"ref":"main","inputs":{"helium-tag":"0.23.3.1"}}',
      'windows {"ref":"main","inputs":{"helium-tag":"0.23.3.1"}}',
    ]);
    const [notice] = notified(calls);
    assert.ok(notice);
    assert.deepEqual(JSON.parse(notice.body!), {
      event: "helium-release",
      platform: "linux",
      tag: "0.23.3.1",
      url: "https://github.com/imputnet/helium-linux/releases/tag/0.23.3.1",
      published_at: "2026-12-16T14:49:32Z",
    });
    const expected = createHmac("sha256", T3_SECRET).update(notice.body!).digest("hex");
    assert.equal(notice.headers["x-zelium-signature"], `sha256=${expected}`);
    assert.equal(notice.headers["content-type"], "application/json");
    assert.equal(notice.headers["authorization"], undefined, "the GitHub token must not go to T3");

    const done = world.state().actions;
    assert.deepEqual(Object.keys(done).sort(), [
      "notify-t3 0.23.3.1",
      "warm-linux 0.23.3.1",
      "warm-windows 0.23.3.1",
    ]);
    assert.ok(Object.values(done).every((entry) => entry.done === "2026-12-17T12:00:00.000Z"));

    // Later ticks do nothing more, and do not even read the pin again.
    const again = await world.tick();
    assert.deepEqual(posts(again.calls), []);
    assert.ok(again.calls.every((call) => !call.url.includes("contents/helium-linux")));
    assert.deepEqual(again.lines, [
      "helium-linux 0.23.3.1, helium-windows 0.23.3.1: nothing to do, everything for 0.23.3.1 is done",
    ]);
  });

  it("calls GitHub with the token, a User-Agent and the stored ETags", async () => {
    const world = new World();
    await world.tick({ armed: false });
    const { calls } = await world.tick({ armed: false });
    const github = calls.filter((call) => call.url.startsWith("https://api.github.com/"));
    assert.ok(github.length > 0);
    for (const call of github) {
      assert.equal(call.headers["authorization"], `Bearer ${GH_TOKEN}`);
      assert.equal(call.headers["user-agent"], USER_AGENT);
      assert.match(call.headers["if-none-match"] ?? "", /^W\/"/, call.url);
    }
    assert.doesNotMatch(USER_AGENT, /sleebu|zxsleebu/i);
  });

  it("does nothing for a release that is not newer than the pin", async () => {
    for (const [tag, pin] of [
      ["0.23.3.1", PIN_0_23_3_1],
      ["0.23.0.1", PIN_0_23_0_1],
      ["0.23.0.1", PIN_0_23_3_1],
    ] as const) {
      const world = new World();
      world.releases.linux = release(tag, "linux");
      world.releases.windows = release(tag, "windows");
      world.pin = pin;
      const { lines, calls } = await world.tick();
      assert.deepEqual(posts(calls), [], `${tag} against ${pin}`);
      assert.match(lines.at(-1)!, /^nothing to do: helium-linux .* is not newer than the pinned/);
    }
  });

  it("compares numerically, not as text", async () => {
    const world = new World();
    world.tags.push(["0.9.9.9", UNTAGGED]);
    world.pin = UNTAGGED;
    world.releases.linux = release("0.10.0.1", "linux");
    world.releases.windows = release("0.10.0.1", "windows");
    const { calls } = await world.tick();
    assert.equal(dispatched(calls).length, 2);
  });

  it("ignores a release whose tag is not a.b.c.d, and a draft or pre-release", async () => {
    for (const linux of [
      release("v0.24.0.1", "linux"),
      { ...release("0.24.0.1", "linux"), prerelease: true },
      { ...release("0.24.0.1", "linux"), draft: true },
    ]) {
      const world = new World();
      world.releases.linux = linux;
      const { calls } = await world.tick();
      assert.deepEqual(posts(calls), []);
    }
  });
});

describe("retries", () => {
  it("treats a missing warm-up workflow as not yet, and backs off to an hour", async () => {
    const world = new World();
    world.dispatch.linux = 404;
    const first = await world.tick();
    assert.equal(dispatched(first.calls).length, 2);
    assert.equal(notified(first.calls).length, 1);
    const entry = world.state().actions["warm-linux 0.23.3.1"]!;
    assert.equal(entry.done, undefined);
    assert.equal(entry.failures, 1);
    assert.ok(
      world.logs.some(
        ([level, message]) =>
          level === "info" && message.includes("404, the workflow is not there yet"),
      ),
    );
    assert.ok(!world.logs.some(([level]) => level === "error"));

    // Tried on the next tick, then after 2, 4, ... minutes, capped at an hour.
    const tries: number[] = [];
    for (let i = 0; i < 24 * 60; i++) {
      const { calls } = await world.tick();
      if (dispatched(calls).length > 0) tries.push((world.now - MINUTE - START) / MINUTE);
      assert.deepEqual(notified(calls), [], "T3 is notified only once");
    }
    assert.deepEqual(tries.slice(0, 7), [1, 3, 7, 15, 31, 63, 123]);
    const gaps = tries.slice(1).map((at, i) => at - tries[i]!);
    assert.ok(Math.max(...gaps) <= 60, "never waits more than an hour");
    assert.ok(tries.length < 40, `tried ${tries.length} times in a day`);
    // After ten tries it is no longer only "not yet".
    assert.ok(world.logs.some(([level, message]) => level === "warn" && message.includes("404")));

    // Once the workflow is there, it is dispatched on the next try and then left alone.
    world.dispatch.linux = 204;
    world.now = world.state().actions["warm-linux 0.23.3.1"]!.nextAt!;
    const fixed = await world.tick();
    assert.deepEqual(dispatched(fixed.calls), [
      'linux {"ref":"main","inputs":{"helium-tag":"0.23.3.1"}}',
    ]);
    assert.ok(world.state().actions["warm-linux 0.23.3.1"]!.done);
    assert.deepEqual(posts((await world.tick()).calls), []);
  });

  it("logs other dispatch failures as errors and retries them", async () => {
    const world = new World();
    world.dispatch.windows = 422;
    await world.tick();
    assert.ok(
      world.logs.some(
        ([level, message]) =>
          level === "error" && message.includes("422 Unexpected inputs provided"),
      ),
    );
    assert.equal(world.state().actions["warm-windows 0.23.3.1"]!.failures, 1);
    world.dispatch.windows = 204;
    const { calls } = await world.tick();
    assert.deepEqual(dispatched(calls), [
      'windows {"ref":"main","inputs":{"helium-tag":"0.23.3.1"}}',
    ]);
  });

  it("retries the T3 notice on its own when the webhook fails", async () => {
    const world = new World();
    world.webhook = 503;
    await world.tick();
    assert.equal(world.state().actions["notify-t3 0.23.3.1"]!.failures, 1);
    assert.ok(world.state().actions["warm-linux 0.23.3.1"]!.done);

    world.webhook = 302;
    const redirected = await world.tick();
    assert.equal(notified(redirected.calls).length, 1);
    assert.deepEqual(dispatched(redirected.calls), []);
    assert.equal(
      world.state().actions["notify-t3 0.23.3.1"]!.failures,
      2,
      "a redirect is not success",
    );

    world.webhook = 200;
    world.now += 2 * MINUTE;
    await world.tick();
    assert.ok(world.state().actions["notify-t3 0.23.3.1"]!.done);
  });

  it("counts a network error as a failure", async () => {
    const world = new World();
    world.failNetwork.add("t3.example");
    await world.tick();
    const entry = world.state().actions["notify-t3 0.23.3.1"]!;
    assert.equal(entry.failures, 1);
    assert.match(entry.lastError!, /network down/);
  });

  it("does not notify T3 without its secrets, but still warms", async () => {
    const world = new World();
    const { calls } = await world.tick({ t3Secret: undefined });
    assert.deepEqual(notified(calls), []);
    assert.equal(dispatched(calls).length, 2);
    assert.match(world.state().actions["notify-t3 0.23.3.1"]!.lastError!, /not set/);
  });

  it("does nothing without a GitHub token", async () => {
    const world = new World();
    const { lines, calls } = await world.tick({ ghToken: undefined });
    assert.deepEqual(calls, []);
    assert.match(lines[0]!, /GH_TOKEN is not set/);
  });
});

describe("Windows", () => {
  it("is warmed once when its release of the tag comes out later", async () => {
    const world = new World();
    world.releases.windows = release("0.23.1.1", "windows");
    const first = await world.tick();
    assert.deepEqual(
      dispatched(first.calls).map((call) => call.split(" ")[0]),
      ["linux"],
    );
    const waiting = await world.tick();
    assert.deepEqual(posts(waiting.calls), []);
    assert.match(waiting.lines.at(-1)!, /waiting for helium-windows 0.23.3.1/);

    world.releases.windows = release("0.23.3.1", "windows");
    const later = await world.tick();
    assert.deepEqual(dispatched(later.calls), [
      'windows {"ref":"main","inputs":{"helium-tag":"0.23.3.1"}}',
    ]);
    assert.deepEqual(notified(later.calls), []);
    assert.deepEqual(posts((await world.tick()).calls), []);
  });

  it("is still warmed when zelium moved to the tag before Windows released it", async () => {
    const world = new World();
    world.releases.windows = release("0.23.1.1", "windows");
    await world.tick();
    world.pin = PIN_0_23_3_1;
    world.releases.windows = release("0.23.3.1", "windows");
    const { calls } = await world.tick();
    assert.deepEqual(dispatched(calls), [
      'windows {"ref":"main","inputs":{"helium-tag":"0.23.3.1"}}',
    ]);
  });

  it("is not warmed for a tag zelium already pins when the watcher never started it", async () => {
    const world = new World();
    world.pin = PIN_0_23_3_1;
    const { calls } = await world.tick();
    assert.deepEqual(posts(calls), []);
  });

  it("is not warmed for a Windows release that Linux does not have", async () => {
    const world = new World();
    world.releases.linux = release("0.23.0.1", "linux");
    world.releases.windows = release("0.23.3.1", "windows");
    const { calls } = await world.tick();
    assert.deepEqual(posts(calls), []);
  });
});

describe("pin", () => {
  it("uses GitHub's compare when no tag points at the pinned commit", async () => {
    for (const [status, acts] of [
      ["ahead", true],
      ["identical", false],
      ["behind", false],
      ["diverged", false],
    ] as const) {
      const world = new World();
      world.pin = UNTAGGED;
      world.compareStatus = status;
      const { lines, calls } = await world.tick();
      assert.ok(
        calls.some((call) => call.url.includes(`/compare/${UNTAGGED}...0.23.3.1?per_page=1`)),
      );
      assert.equal(dispatched(calls).length, acts ? 2 : 0, status);
      assert.match(lines[0]!, /zelium pins 111111111111$/);
    }
  });

  it("acts on nothing when the pin cannot be read", async () => {
    const world = new World();
    world.pin = 500;
    const { calls } = await world.tick();
    assert.deepEqual(posts(calls), []);
  });

  it("looks the pinned tag up once per pinned commit", async () => {
    const world = new World();
    await world.tick({ armed: false });
    const { calls } = await world.tick({ armed: false });
    assert.ok(calls.every((call) => !call.url.includes("/tags?")));
  });
});

describe("state", () => {
  it("keeps using the last release seen when GitHub fails", async () => {
    const world = new World();
    await world.tick({ armed: false });
    world.releases.linux = 502;
    world.failNetwork.add("helium-windows");
    const { lines, calls } = await world.tick();
    assert.equal(dispatched(calls).length, 2);
    assert.ok(lines.some((line) => line.includes("502 boom")));
  });

  it("writes 72 status records per quiet day on the ten-minute schedule", async () => {
    const world = new World();
    for (let i = 0; i < 144; i++) {
      world.now = START + i * 10 * MINUTE;
      const { calls } = await world.tick({ armed: false });
      assert.deepEqual(posts(calls), []);
    }
    assert.equal(world.writes.filter((key) => key === STATUS_KEY).length, 72);
    assert.equal(world.writes.filter((key) => key === STATE_KEY).length, 1);
  });

  it("writes KV only when something changed, and a heartbeat every 20 minutes", async () => {
    const world = new World();
    await world.tick({ armed: false });
    assert.deepEqual(world.writes, [STATE_KEY, STATUS_KEY]);
    world.writes = [];
    for (let i = 0; i < 19; i++) await world.tick({ armed: false });
    assert.deepEqual(world.writes, []);
    await world.tick({ armed: false });
    assert.deepEqual(world.writes, [STATUS_KEY]);

    // A new version of the Worker writes its status on its first tick.
    world.writes = [];
    await world.tick({ armed: false, version: "v2" });
    assert.deepEqual(world.writes, [STATUS_KEY]);
    assert.equal(world.status().version, "v2");
  });

  it("refuses to act on a broken state rather than forget what is done", async () => {
    for (const broken of ["{not json", "null", '{"releases":{}}']) {
      const world = new World();
      world.kv.set(STATE_KEY, broken);
      const { lines, calls } = await world.tick();
      assert.deepEqual(calls, []);
      assert.equal(world.kv.get(STATE_KEY), broken);
      assert.match(lines[0]!, /the stored state is not valid/);
      assert.deepEqual(world.status().lines, lines);
    }
  });

  it("records actions as tried before trying them, a second before the next write", async () => {
    const world = new World();
    await world.tick();
    // state (taken on), state (done), status
    assert.deepEqual(world.writes, [STATE_KEY, STATE_KEY, STATUS_KEY]);
    assert.equal(world.sleeps.length, 1);
    assert.ok(world.sleeps[0]! > 1_000 && world.sleeps[0]! <= 1_100, String(world.sleeps[0]));
  });

  it("waits an hour, not a minute, when it cannot record how an action went", async () => {
    const world = new World();
    world.failWrites.add(2);
    const first = await world.tick();
    assert.equal(dispatched(first.calls).length, 2);
    assert.ok(first.lines.some((line) => line.includes("saving the state failed")));

    for (let i = 0; i < 59; i++) {
      assert.deepEqual(posts((await world.tick()).calls), [], `minute ${i + 1}`);
    }
    const hourLater = await world.tick();
    assert.equal(dispatched(hourLater.calls).length, 2);
    assert.equal(notified(hourLater.calls).length, 1);
    assert.deepEqual(posts((await world.tick()).calls), []);
  });

  it("does not act when it cannot record the actions first", async () => {
    const world = new World();
    world.failWrites.add(1);
    const { lines, calls } = await world.tick();
    assert.deepEqual(posts(calls), []);
    assert.ok(
      lines.some((line) => line.includes("recording the actions before taking them failed")),
    );
    // The next tick acts.
    assert.equal(dispatched((await world.tick()).calls).length, 2);
  });

  it("does not start actions in a tick that got late", async () => {
    const world = new World();
    let now = 0;
    const clock = () => (now += 40_000);
    const { lines, calls } = await world.tick({ clock });
    assert.deepEqual(posts(calls), []);
    assert.ok(lines.includes("this tick ran late: leaving the actions to the next one"));
  });

  it("forgets actions for releases older than the pin", async () => {
    const world = new World();
    world.kv.set(
      STATE_KEY,
      JSON.stringify({
        releases: {},
        actions: { "notify-t3 0.22.7.1": { done: "2026-11-01T00:00:00.000Z" } },
      }),
    );
    await world.tick();
    assert.deepEqual(Object.keys(world.state().actions).sort(), [
      "notify-t3 0.23.3.1",
      "warm-linux 0.23.3.1",
      "warm-windows 0.23.3.1",
    ]);
  });
});
