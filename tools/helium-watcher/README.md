# Helium watcher

A Cloudflare Worker that notices new stable Helium releases and starts zelium's update pipeline.
A cron trigger runs it every 10 minutes. It has no fetch handler, no routes and no workers.dev
address: nothing outside can reach it.

## What a tick does

1. Reads the latest stable release (`/releases/latest`, which leaves out drafts and pre-releases)
   of `imputnet/helium-linux` and `imputnet/helium-windows`, with the ETags of the last answers,
   so an unchanged release costs a 304.
2. Reads the commit of the `helium-linux` submodule on zelium's `main` and the helium-linux tag
   that points at it. When no tag does, GitHub's compare says whether a release contains that
   commit.
3. For a helium-linux release `X` newer than the pinned one (a.b.c.d compared as numbers), each
   once:
   - dispatches `warm-helium-cache.yml` on `zeliumhq/zelium-linux` (ref `main`,
     `helium-tag=X`);
   - posts `{"event":"helium-release","platform":"linux","tag":X,"url":…,"published_at":…}` to
     the T3 Code webhook, signed in `X-Zelium-Signature: sha256=<HMAC-SHA256 of the body>`.
4. When helium-windows has a stable release with the same tag `X`, dispatches
   `warm-helium-cache.yml` on `zeliumhq/zelium-windows` once. It does this also after zelium has
   already moved to `X`, as long as this watcher started `X` for Linux: Windows releases often
   come hours later.

Releases that are not newer than the pinned one are never acted on. An action is marked done
only when it succeeded (a 2xx). Retries run on the next tick after a backoff of 1, 2, 4, … minutes,
capped at an hour. A 404 from a dispatch means the workflow is not there yet and is only logged (as
a warning after ten tries).

Before acting, a tick records each action as tried, to be tried again in an hour, and replaces
that with the outcome afterwards. If KV fails in between, the action waits an hour instead of
being repeated on the next tick. If KV fails before, the tick does not act. A tick that is more than
30 seconds old starts no actions, so ticks do not overlap. Ticks read KV with the shortest cache
(30 s), so each sees the previous tick's write. Duplicates remain possible only when a request
times out after GitHub or T3 took it, so the warm-up workflows should not mind running twice
for a tag.

## ARMED

`ARMED` in `wrangler.jsonc` decides whether the watcher acts. With `"false"` it reads everything
and logs what it would do, such as

    would dispatch warm-helium-cache 0.23.3.1 for linux and windows, would notify T3

but dispatches nothing, posts nothing and marks nothing done. With `"warm-only"` it dispatches
only cache warm-ups. With `"true"` it also posts to T3. Switching from warm-only to true delivers
the pending notice if the release is still newer than the pin, without repeating the warm-ups.

## State

KV namespace `zelium-helium-watcher`, two keys:

- `state`: ETags, the last releases seen, the pinned commit and its tag, and each action with
  its tag (done, or failures and the time of the next try). Written only when it changes. If
  it is not valid JSON the watcher stops acting (starting over would repeat done actions); fix
  or delete the key.
- `status`: what the last tick logged, the Worker version and whether it was armed. Written
  when that changes, when the version changes and every 20 minutes, so its `at` shows that the
  cron runs.

To look at them:

    npx wrangler kv key get --remote --namespace-id <id> status

The Worker's logs are in the Cloudflare dashboard (Workers Logs are on), or
`npx wrangler tail zelium-helium-watcher`.

## Deploying

`.github/workflows/helium-watcher.yml` runs on pushes to main that touch this directory or the
workflow, and by hand. It typechecks, tests, finds or creates the KV namespace, deploys with the
Worker's secrets (`GH_TOKEN`, `T3_WEBHOOK_URL`, `T3_WEBHOOK_SECRET`, from the repository secrets
`HELIUM_WATCHER_GH_TOKEN`, `T3_WEBHOOK_URL`, `T3_WEBHOOK_SECRET`) and waits for the first tick
of the new version.

## Developing

    npm ci --ignore-scripts
    npm run typecheck
    npm test

The tests run the watcher's decisions against a fake GitHub, webhook and KV (`node --test`, Node
22.18 or newer). `npx wrangler dev --test-scheduled` runs it locally in workerd; with a token
in an env file (`--env-file`) and `ARMED` explicitly set to `"false"`, a request to `/__scheduled` runs
one tick against the real GitHub.
