// The Worker: a cron trigger runs the watcher every 10 minutes. It has no fetch handler, no
// routes and no workers.dev address, so nothing outside can reach it.

import { tick, type Store } from "./watcher.ts";

export interface Env {
  STATE: KVNamespace;
  VERSION?: WorkerVersionMetadata;
  /** "true" to dispatch and notify; "warm-only" for cache jobs alone, otherwise dry-run. */
  ARMED?: string;
  GH_TOKEN?: string;
  T3_WEBHOOK_URL?: string;
  T3_WEBHOOK_SECRET?: string;
}

// Each tick must see what the previous one wrote: KV keeps reads cached in a location for
// cacheTtl seconds, and 30 is the shortest it allows.
const READ_CACHE_TTL_SECONDS = 30;

export default {
  async scheduled(controller, env) {
    const store: Store = {
      get: (key) => env.STATE.get(key, { cacheTtl: READ_CACHE_TTL_SECONDS }),
      put: (key, value) => env.STATE.put(key, value),
    };
    await tick({
      fetch: (input, init) => fetch(input, init),
      store,
      now: controller.scheduledTime,
      armed: env.ARMED === "true" || env.ARMED === "warm-only",
      warmOnly: env.ARMED === "warm-only",
      version: env.VERSION?.id ?? "unknown",
      ghToken: env.GH_TOKEN?.trim(),
      t3Url: env.T3_WEBHOOK_URL?.trim(),
      t3Secret: env.T3_WEBHOOK_SECRET?.trim(),
      log(level, message) {
        if (level === "error") console.error(message);
        else if (level === "warn") console.warn(message);
        else console.log(message);
      },
    });
  },
} satisfies ExportedHandler<Env>;
