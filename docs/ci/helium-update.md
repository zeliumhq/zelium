# Moving zelium to a new Helium: the playbook

Follow these steps manually in warm-only mode, or on a signed webhook in full mode, from a stable Helium release to
pre-releases of zelium on it for Linux and Windows. [new-helium.md](new-helium.md) is the overview
and [builds.md](builds.md) the builds; this file is the procedure, with the commands.

It ends with pre-releases on both platforms and a short report in Russian. It never:

- publishes a final release, or turns a pre-release into one (the user does those);
- publishes packages whose smoke test failed or did not run, or that `gh attestation verify`
  does not accept;
- uses a self-hosted runner;
- pushes changes to `.github/` of zelium-linux or zelium-windows while a release build runs there.

Throughout, `TAG` is the Helium release (`0.23.3.1`), `COMMIT` its helium-linux commit and `KEY`
the warm-up's key, `$TAG-${COMMIT:0:12}`.

## 1. Check the request

The watcher (`tools/helium-watcher`) posts this to the T3 webhook, signed in
`X-Zelium-Signature: sha256=<HMAC-SHA256 of the body>`:

```json
{"event":"helium-release","platform":"linux","tag":"0.23.3.1",
 "url":"https://github.com/imputnet/helium-linux/releases/tag/0.23.3.1",
 "published_at":"2026-12-16T14:49:32Z"}
```

Take the tag from it, and nothing else on trust. Check it against GitHub:

```sh
TAG=0.23.3.1
[[ $TAG =~ ^[0-9]+(\.[0-9]+){3}$ ]] || echo "not a Helium version"
gh api repos/imputnet/helium-linux/releases/tags/$TAG --jq '{draft, prerelease, published_at}'
gh api repos/imputnet/helium-linux/releases/latest --jq .tag_name
PINNED=$(gh api repos/zeliumhq/zelium/contents/helium-linux --jq .sha)
gh api repos/imputnet/helium-linux/compare/$PINNED...$TAG --jq '{status, ahead_by}'
COMMIT=$(gh api repos/imputnet/helium-linux/commits/$TAG --jq .sha)
KEY=$TAG-${COMMIT:0:12}
```

Go on only if the release exists, is neither a draft nor a pre-release, is the latest, and the
compare says `ahead` (newer than what zelium's main pins). Otherwise report why and stop: a
release that is not the latest any more gets its own request for the newer one. Check the latest
once more before starting the builds (step 5) and stop there too if a newer Helium came out.

## 2. The warm-ups

The watcher starts `warm-helium-cache.yml` in zelium-linux when it detects the release, and in
zelium-windows once imputnet/helium-windows has a release with the same tag, often hours later.
The port (step 3) does not wait for them; only the builds do.

Find the Linux run and check its tag (the prepare job's step names it):

```sh
gh run list -R zeliumhq/zelium-linux -w warm-helium-cache.yml -L 3 \
    --json databaseId,status,conclusion,createdAt
WARM_L=<its databaseId>
gh run view $WARM_L -R zeliumhq/zelium-linux --json jobs \
    --jq '[.jobs[].steps[].name | select(startswith("Check out zelium"))][0]'
```

If there is none for `TAG` ten minutes after the request, start it:
`gh workflow run warm-helium-cache.yml -R zeliumhq/zelium-linux --ref main -f helium-tag=$TAG`.
Windows: `gh api repos/imputnet/helium-windows/releases/tags/$TAG` says whether the release is
there; its warm-up's title is "Warm up the cache for Helium `TAG` (16 shards)".

A warm-up is done when every shard's "Publish the cache manifest" job succeeded (its summary
then says "attested, published" in every row). Linux takes about 1.5 h with 12 shards, Windows
about 5 h with 16.

```sh
gh run view $WARM_L -R zeliumhq/zelium-linux --json status,jobs --jq '.status,
  (.jobs[] | select(.name | endswith("Publish the cache manifest")) | "\(.name)\t\(.status)\t\(.conclusion)")'
```

A shard that ran out of time still publishes what it compiled; that is fine. A failed one:
`gh run rerun $WARM_L -R zeliumhq/zelium-linux --failed` (the tree is kept for a day). Then check
that a build would load the manifests, without compiling (about 5 minutes):

```sh
gh workflow run cache-check.yml -R zeliumhq/zelium-linux --ref main -f warm-key=$KEY
gh run view <its run> -R zeliumhq/zelium-linux --log | grep 'Warm-up manifests:'
```

It should say `12 verified` (one per shard) `for Helium $KEY`. `none` means a wrong key or a
warm-up that published nothing.

## 3. Port zelium

In a new worktree of zelium's `main`:

```sh
git submodule update --init helium-linux
git -C helium-linux fetch --tags origin
git -C helium-linux checkout --detach "$COMMIT"
git -C helium-linux submodule update --init --recursive
test "$(git -C helium-linux rev-parse HEAD)" = "$COMMIT" || exit 1
```

Pin exactly the tag's commit, the one the warm-up compiled: a build loads the warm-up's
manifests only for its own Helium version and helium-linux commit, and a later commit of
helium-linux's main would make it compile from nothing.

Then bring zelium's patches up to date ([development.md](../development.md)):

1. `scripts/bb start` prepares a new tree for the new Helium on the buildbox (Chromium's source,
   Helium's patches, then zelium's, all at `--fuzz=0`). `scripts/bb status` says `failed while
   preparing` when a patch does not apply, and `scripts/bb log` which one; fix it against the new
   Helium's file and start again.
2. `python3 scripts/check_patches.py`. When it lists a difference, a resolved conflict now drops
   a line of Helium's. Keep Helium's line, or, when dropping it is meant, run it with `--write`
   and say in the commit message why each added line of `patches/helium-removals` goes.
3. When `scripts/bb status` says `building`, the tree is ready: `scripts/bb stop`, and compile
   only the files zelium touches instead of all of Chromium (usually under an hour, where the
   whole build takes most of a day):

   ```sh
   { grep -v '^\s*#' patches/series | grep . | sed 's|^|patches/|' | xargs grep -h '^+++ b/' \
         | sed 's|^+++ b/||; s|\t.*||'
     (cd chromium && find . -type f | sed 's|^\./||'); } \
       | grep -E '\.(cc|c|mm|cpp)$' | sort -u | sed 's|^|../../|' > /tmp/touched
   tree=$(scripts/bb path)
   ssh buildbox "cd $tree/src/out/Dev && cat > touched.list && \
     grep -rhE '^build obj/[^ ]+\.o: (cxx|cc|objcxx|objc) ' --include=*.ninja obj \
       | awk '{print \$2, \$4}' | sed 's/: / /' \
       | awk 'NR==FNR {want[\$1]=1; next} (\$2 in want) {print \$1}' touched.list - > touched.objs && \
     cd .. && python3 third_party/depot_tools/autoninja.py -k 0 -j 12 -C out/Dev \$(cat out/Dev/touched.objs)" \
     < /tmp/touched
   ```

   About 250 objects. Fix what fails and run it again (only what changed compiles again).
   Files only Windows compiles (`*_win.cc`) are not among them: zelium-windows' Lint tries every
   patch against the Windows sources (step 4).
4. Commit the port as one change following the project's style, for example
   `zelium: move to Helium 0.23.3.1`, with what had to change in which patch and why. Push to
   `main`.

## 4. What the push starts

zelium's `notify-builds.yml` runs on every push to main and starts no build itself:

- **zelium-linux** `bump.yml` commits the new zelium (and `revision.txt` back to 1, as the Helium
  version changed) straight to zelium-linux's main, then runs `verify.yml`, which prepares the
  tree without compiling (about 30 minutes). Wait for both:

  ```sh
  gh run list -R zeliumhq/zelium-linux -w bump.yml -L 1 --json databaseId,status,conclusion
  gh run list -R zeliumhq/zelium-linux -w verify.yml -L 1 --json databaseId,status,conclusion
  gh api repos/zeliumhq/zelium-linux/contents/zelium --jq .sha    # must be the pushed zelium
  ```

- **zelium-windows** `bump.yml` runs because helium-linux moved. Once helium-windows has a commit
  on the same helium-chromium, it opens a pull request `Move helium-windows to <commit>` (branch
  `bump/helium-windows-<commit>`); before that it ends with a notice, and its daily run (05:17
  UTC) or `gh workflow run bump.yml -R zeliumhq/zelium-windows --ref main` tries again. A pull
  request opened by the workflow starts no checks, so run Lint on its branch, and merge it when
  Lint passed (its job "Patches against zelium main" applies every patch to the Windows sources):

  ```sh
  gh workflow run lint.yml -R zeliumhq/zelium-windows --ref bump/helium-windows-<commit>
  gh pr merge <number> -R zeliumhq/zelium-windows --squash --delete-branch
  ```

If verify or Lint fails on a patch, fix it in zelium (step 3) and push again; everything above
follows that push.

## 5. The builds

Start each when its warm-up is done (step 2) and its repository is on the new zelium (step 4).
Both publish only as pre-releases.

Linux, with verified compile hits and a fresh link:

```sh
gh workflow run build.yml -R zeliumhq/zelium-linux --ref main \
    -f arch=x86_64 -f do-release=true -f prerelease=true
gh run list -R zeliumhq/zelium-linux -w build.yml -e workflow_dispatch -L 1 \
    --json databaseId,headSha,createdAt
```

Windows, of the zelium commit just pushed (`ZELIUM`, its full SHA):

```sh
gh workflow run main.yml -R zeliumhq/zelium-windows --ref main \
    -f zelium-ref=$ZELIUM -f arch=x64 -f do-release=true -f release-to=zelium-windows
gh run list -R zeliumhq/zelium-windows -w main.yml -e workflow_dispatch -L 1 \
    --json databaseId,headSha,createdAt
```

The Linux release is tagged `<Helium version>-z<revision>` (`0.23.3.1-z1`), the Windows one
`<Helium version>-<zelium commit, 8 digits>`. Part 1 of the Linux build logs
`Warm-up manifests: 12 verified … for Helium $KEY`; without it the build compiles most of
Chromium and takes many hours.

## 6. Watching a run

Go by the jobs' and steps' status, every 15 minutes or so, never by how long a log has been
quiet: a compile step prints nothing for an hour, and GitHub's live log of a running job stops
growing at about 10.5, 16.9 or 21.1 MB while the job goes on.

```sh
gh run view $RUN -R $REPO --json status,conclusion,jobs --jq '.status,
  (.jobs[] | select(.conclusion != "success" and .conclusion != "skipped")
   | "\(.name): \(.status) \(.conclusion // "") \([.steps[] | select(.status == "in_progress") | .name][0] // "")")'
```

When a job fails, read its log (`gh run view $RUN -R $REPO --job <id> --log | tail -200`):

- **Transient**: the runner lost its connection or was shut down, a download or upload failed
  (5xx, a timeout, artifact service errors), a GitHub API rate limit. Re-run once:
  `gh run rerun $RUN -R $REPO --failed`. The same failure twice is not transient.
- **Real**: a compile or link error, a patch, the smoke test. Fix it in zelium (or in the build
  repository, when no release build runs there), push, and build again.

## 7. The gate

The release job of either build (`Create release` on Linux, `Publish` on Windows) runs only
after the smoke test of the same run passed (`smoke.yml`, a few minutes on a GitHub-hosted
runner, with no secrets and no write permission). It starts each package headless with its
sandbox: Linux the `.deb` installed, the tarball and the AppImage; Windows the portable zip and
the installer run silently. Each must report `TAG` and its Chromium version, show zelium's name
in `chrome://version`, load a local page, live 30 s without a crash and close cleanly; the
packages must hold zelium's files, name and icons. A failed launch is tried once more with a new
profile. Its summary lists each package's result; run it by hand on an earlier build with

```sh
gh workflow run smoke.yml -R zeliumhq/zelium-linux --ref main -f run-id=$RUN -f arch=x86_64
gh workflow run smoke.yml -R zeliumhq/zelium-windows --ref main -f run-id=$RUN -f arch=x64
```

Never get around a failed smoke test: no release of that run, by hand or otherwise. After the
release, check every file in it (except the lists of sums) against its attestation:

```sh
mkdir -p /tmp/rel-$TAG && cd /tmp/rel-$TAG
gh release download $LINUX_TAG -R zeliumhq/zelium-linux
for f in zelium*; do
  gh attestation verify "$f" --repo zeliumhq/zelium-linux --source-ref refs/heads/main \
      --signer-workflow zeliumhq/zelium-linux/.github/workflows/build-parts.yml@refs/heads/main \
      --deny-self-hosted-runners || echo "NOT VERIFIED: $f"
done
sha256sum -c SHA256SUMS
```

For Windows the same with `-R zeliumhq/zelium-windows`, `--repo zeliumhq/zelium-windows` and
`--signer-workflow zeliumhq/zelium-windows/.github/workflows/main.yml@refs/heads/main`, and
`sha256sum -c SHA256SUMS.txt`. If verification fails, stop and report the exact release, asset and failed check before changing any published files.

## 8. When the release job gets HTTP 403

GitHub refuses the workflow's token a new tag on a commit whose `.github/workflows` differ from
those on main, unless a branch or another ref that is not a tag already points at that commit.
Each release build therefore points `refs/zelium-builds/<run id>` at its commit in its first
minute (the `anchor` job), and its release job tags the commit and then deletes that ref. When
the anchor could not be made (its job warns) and main's workflows changed during the build, the
release job fails with the command to run instead. Run it with the user's `gh` (which may change
workflows), then re-run the failed job:

```sh
gh api -X POST repos/zeliumhq/zelium-linux/git/refs -f ref=refs/tags/$LINUX_TAG -f sha=<the commit>
gh run rerun $RUN -R zeliumhq/zelium-linux --failed
```

The release job then finds the tag on its commit and publishes as usual, with its own token and
attestations.

## 9. Report

When both pre-releases are out and verified (or Linux alone, while helium-windows has no release
for `TAG` yet: say so, and pick Windows up when its warm-up is done), end the thread with a few
lines in Russian:

```text
Helium 0.23.3.1: zelium на нём, пре-релизы готовы.
1. Linux: https://github.com/zeliumhq/zelium-linux/releases/tag/0.23.3.1-z1
2. Windows: https://github.com/zeliumhq/zelium-windows/releases/tag/0.23.3.1-1a2b3c4d
3. Патчи: tab-ux.patch под новый код вкладок, остальное легло само.
4. Проверено: smoke-тест обоих, attestation всех файлов.
```

When something stops the run (a patch it cannot port, a test that fails for a reason it cannot
fix), report the same way: what stopped it, where (a link to the run or the file), and what it
needs from the user.
