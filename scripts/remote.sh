#!/usr/bin/env bash
# Runs on the buildbox, called through scripts/bb. Keeps one Chromium tree per checkout, with
# Helium's and zelium's patches, and builds it in the development configuration (flags.dev.gn),
# within limits that leave room for everything else on the host:
# - CPU: the build runs as sonora's do: on any CPU, as many jobs as `nproc` counts (the buildbox's
#   CPU quota, 12 of the host's 16 threads), at nice 0 (ZELIUM_NICE). At nice 19 on CPUs 8-15 a
#   cargo build of sonora beside it left it a third of its speed. ZELIUM_CPUS pins it to some CPUs
#   (taskset's list), ZELIUM_JOBS sets the jobs. Housekeeping (copies, downloads, deletes) runs at
#   the lowest CPU and I/O priority.
# - Memory: the buildbox has 24 GiB for all its builds. When its anonymous memory passes
#   ZELIUM_MEM_STOP_GIB the build is stopped, and it continues where it stopped once usage has
#   stayed below ZELIUM_MEM_RESUME_GIB for a minute.
# - One zelium build at a time on the whole buildbox, whichever user and tree it is for; the others
#   wait for the slot.
#
# Layout, with this script in <tree>/repo/scripts:
#   ~/zelium/trees/<checkout>/repo    the checkout, synced by scripts/bb
#   ~/zelium/trees/<checkout>/src     its Chromium tree, built in out/Dev
#   ~/zelium/trees/<checkout>/state   build log, state, locks
#   ~/zelium/{venv,hostlibs,download_cache}   shared by the user's trees
#   /home/.buildcache/zelium.dev/@main         the shared main build (ZELIUM_SHARED)
#
# The shared main build is a built tree of the main branch that every user of the buildbox can
# start from: a new tree is a copy-on-write clone of it (cp --reflink on btrfs), ready in a minute
# or two instead of hours, and builds only what its checkout changes. A successful build of a
# checkout on main replaces it when it is missing, on another Helium, or older than
# ZELIUM_PUBLISH_MINUTES; `publish` replaces it at once. Without a shared main build on the same
# Helium, a new tree starts from the user's last used tree on it, and failing that from scratch.
set -uo pipefail
umask 002

tree=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
home=$(dirname "$(dirname "$tree")")
checkout=$(basename "$tree")
repo=$tree/repo
src=$tree/src
state=$tree/state
platform=$repo/helium-linux
helium=$platform/helium-chromium
downloads=$home/download_cache
trash=$home/trash
out=out/Dev
log=$state/build.log
main_branch=main

# Sent by scripts/bb: the branch of the checkout, the Helium commits it is on, and where it is.
branch=${ZELIUM_BRANCH:-}
base=${ZELIUM_BASE:-}
origin=${ZELIUM_ORIGIN:-}

cpus=${ZELIUM_CPUS:-}
pin=()
[[ -n $cpus ]] && pin=(taskset -c "$cpus")
jobs=${ZELIUM_JOBS:-$("${pin[@]}" nproc)}
nice_level=${ZELIUM_NICE:-0}
stop_gib=${ZELIUM_MEM_STOP_GIB:-19}
resume_gib=${ZELIUM_MEM_RESUME_GIB:-13}
min_free_gib=150
publish_minutes=${ZELIUM_PUBLISH_MINUTES:-60}
keep_days=${ZELIUM_KEEP_DAYS:-7}

shared=${ZELIUM_SHARED:-/home/.buildcache/zelium.dev}
if mkdir -p "$shared" 2>/dev/null && [[ -w $shared ]]; then
  slot=$shared/.slot
else
  shared=''
  slot=$home/.slot
fi
main=$shared/@main

mkdir -p "$state"

say() { printf '%s %s\n' "$(date '+%F %T')" "$*"; }
die() { say "error: $*" >&2; exit 1; }
set_state() { printf '%s\n' "$*" > "$state/state"; }
# Runs a command on the build's CPUs at the lowest CPU and I/O priority.
low() { "${pin[@]}" nice -n 19 ionice -c 3 "$@"; }
anon_gib() { awk '$1 == "anon" { printf "%d", $2 / 1073741824 }' /sys/fs/cgroup/memory.stat; }
alive() { [[ -n $(ps -o stat= -p "$1" 2>/dev/null | grep -v '^Z') ]]; }
guard_pid() {
  local pid
  pid=$(cat "$state/guard.pid" 2>/dev/null) && alive "$pid" && echo "$pid"
}
ago() {
  local s=$(($(date +%s) - $1))
  if ((s < 3600)); then echo "$((s / 60)) min ago"
  elif ((s < 2 * 86400)); then echo "$((s / 3600)) h ago"
  else echo "$((s / 86400)) days ago"
  fi
}
# A value of the shared main build's info file: by, from, branch, base.
main_info() { sed -n "s/^$1=//p" "$main/info" 2>/dev/null; }
main_base() { cat "$main/src/.zelium-base" 2>/dev/null; }

# Deletes paths in the background at the lowest priority. The locks on fds 6-8 are not passed on,
# so a deletion never keeps a tree or the build slot locked.
delete_later() {
  nohup setsid "${pin[@]}" nice -n 19 ionice -c 3 rm -rf -- "$@" \
    > /dev/null 2>&1 < /dev/null 6>&- 7>&- 8>&- &
}

# Moves a tree or a tree's src out of the way and deletes it in the background.
retire() {
  mkdir -p "$trash" || return 1
  local to
  to=$trash/$(basename "$(dirname "$1")").$(basename "$1").$$.$RANDOM
  mv -T "$1" "$to" || return 1
  delete_later "$to"
}

# Prints the src to start a new tree from: the shared main build when it is on the same Helium,
# else the user's most recently used tree on it, preferring one that no build holds. Waiting for a
# busy tree still beats building Chromium from scratch.
pick_seed() {
  if [[ -n $shared && -f $main/info && $(main_base) == "$base" ]]; then
    echo "$main/src"
    return 0
  fi
  local free='' free_time=0 busy='' busy_time=0 other t
  for other in "$home"/trees/*/; do
    other=${other%/}
    [[ $other != "$tree" && -f $other/src/.zelium-stamped ]] || continue
    [[ $(cat "$other/src/.zelium-base" 2>/dev/null) == "$base" ]] || continue
    t=$(stat -c %Y "$other/state/last-used" 2>/dev/null) || continue
    if (exec 5>>"$other/state/lock" && flock -n -s 5); then
      if ((t > free_time)); then free=$other free_time=$t; fi
    elif ((t > busy_time)); then
      busy=$other busy_time=$t
    fi
  done
  if [[ -n $free ]]; then echo "$free/src"; elif [[ -n $busy ]]; then echo "$busy/src"; fi
  return 0
}

# Fills the missing $src with a copy-on-write clone of a built tree, when there is one. The copy
# holds a shared lock on what it copies: @main's lock, which a publish takes to swap it, or the
# other tree's lock, which its build holds.
seed() {
  local from lock tmp=$tree/src.seed.$$
  from=$(pick_seed)
  [[ -n $from ]] || return 0
  if [[ $from == "$main/src" ]]; then
    lock=$shared/.lock
    say "copying the shared main build of $(main_info by)/$(main_info from) ($(main_info branch)," \
      "$(ago "$(stat -c %Y "$main/info")"))"
  else
    lock=$(dirname "$from")/state/lock
    say "copying the tree of $(basename "$(dirname "$from")")"
  fi
  exec 7>>"$lock"
  while ! flock -s -w 10 7; do
    set_state "preparing: waiting to copy $(basename "$(dirname "$from")"), which is busy"
  done
  set_state "preparing: copying a built tree"
  rm -rf "$tmp"
  if low cp -a --reflink=always --no-preserve=ownership "$from" "$tmp"; then
    mv -T "$tmp" "$src"
  else
    say "the copy failed, starting from scratch"
    rm -rf "$tmp"
  fi
  exec 7>&-
}

# Siso records every file of a tree by absolute path, so in a copied or moved tree it would take
# every file for new and rebuild all of Chromium. The record is rewritten for the tree's current
# path instead (.zelium-root names the path it is for), and only what really differs rebuilds.
# A few generators (V8's inspector protocol) also write absolute paths into their depfiles, which
# siso reads on every build; they are rewritten too. Otherwise the generator finds its inputs
# missing and reruns, and V8, the WebUI code caches and everything after them rebuild (~250 steps).
# A rewritten depfile gets a new timestamp: with the old one siso trusts its record of the file and
# reads only as many bytes as it had, cutting the longer paths short.
relocate() {
  local was
  was=$(cat "$src/.zelium-root" 2>/dev/null) || was=''
  [[ $was == "$src" ]] && return 0
  if [[ -n $was && -d $src/$out ]]; then
    say "pointing siso's records of the files from $was to $src"
    local siso=$src/third_party/siso/cipd/siso
    if [[ -f $src/$out/.siso_fs_state ]]; then
      (cd "$src" && "$siso" fs export -C "$out" | python3 -c '
import sys
old, new = sys.argv[1:]
for line in sys.stdin:
    sys.stdout.write(line.replace(f"\"{old}/", f"\"{new}/").replace(f"\"{old}\"", f"\"{new}\""))
' "$was" "$src" | "$siso" fs import -C "$out") || return 1
    fi
    (cd "$src/$out" && { grep -rlZ -F --include='*.d' "$was/" . || [[ $? == 1 ]]; } | python3 -c '
import sys
old, new = sys.argv[1:]
for name in filter(None, sys.stdin.buffer.read().split(b"\0")):
    with open(name, "r+b") as f:
        data = f.read().replace(f"{old}/".encode(), f"{new}/".encode())
        f.seek(0)
        f.write(data)
        f.truncate()
' "$was" "$src") || return 1
  fi
  echo "$src" > "$src/.zelium-root"
}

prepare() {
  # Helium's tools need Pillow and requests (its Docker image installs them); a venv keeps them off
  # the buildbox's system Python. Its bin goes first on PATH, so the build's python3 sees them too.
  if [[ ! -x $home/venv/bin/python3 ]]; then
    say "creating $home/venv"
    python3 -m venv "$home/venv" && "$home/venv/bin/pip" install -q pillow requests || return 1
  fi
  export PATH=$home/venv/bin:$PATH

  # Host tools that run during the build (root_store_tool, signer_set_tool) link against NSS, which
  # the buildbox doesn't have; the sysroot's copies are link-time stubs. Arch's packages are unpacked
  # into a private directory instead of being installed on the shared machine.
  if [[ ! -f $home/hostlibs/libnss3.so ]]; then
    say "unpacking NSS into $home/hostlibs"
    rm -rf "$home/hostlibs" && mkdir -p "$home/hostlibs/pkg" || return 1
    local url
    for url in $(pacman -Sp nss nspr); do
      curl -sSfL "$url" | tar --zstd -x -C "$home/hostlibs/pkg" usr/lib || return 1
    done
    mv "$home/hostlibs/pkg/usr/lib/"* "$home/hostlibs/" && rm -rf "$home/hostlibs/pkg" || return 1
  fi
  export LD_LIBRARY_PATH=$home/hostlibs${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}

  # A tree belongs to one Helium (so one Chromium); after a Helium update it starts over.
  if [[ -d $src && -f $src/.zelium-base && $(<"$src/.zelium-base") != "$base" ]]; then
    say "the tree is on Helium $(<"$src/.zelium-base"), the checkout on $base: starting it over"
    retire "$src" || return 1
  fi
  [[ -d $src ]] || seed

  if [[ ! -f $src/.zelium-unpacked ]]; then
    local free_gib
    free_gib=$(df --output=avail -BG "$home" | tail -1 | tr -dc 0-9)
    if ((free_gib < min_free_gib)); then
      say "only $free_gib GiB free on the disk, need $min_free_gib"
      return 1
    fi
    say "downloading and unpacking Chromium $(cat "$helium/chromium_version.txt")"
    set_state "preparing: downloading and unpacking Chromium"
    rm -rf "$src" && mkdir -p "$src" && echo "$base" > "$src/.zelium-base" || return 1
    # -i takes every argument up to the next option, so -c has to come after it.
    low python3 "$helium/utils/downloads.py" retrieve --hide-progress-bar \
      -i "$helium/downloads.ini" "$platform/downloads.ini" -c "$downloads" || return 1
    low python3 "$helium/utils/downloads.py" unpack \
      -i "$helium/downloads.ini" "$platform/downloads.ini" -c "$downloads" "$src" || return 1
    low python3 "$helium/utils/downloads.py" retrieve --hide-progress-bar \
      -i "$helium/deps.ini" -c "$downloads" || return 1
    low python3 "$helium/utils/downloads.py" unpack -i "$helium/deps.ini" -c "$downloads" "$src" || return 1
    touch "$src/.zelium-unpacked"
  fi
  if [[ ! -f $src/.zelium-patched ]]; then
    say "pruning binaries and applying patches"
    low python3 "$helium/utils/prune_binaries.py" --keep-build-dependencies "$src" "$helium/pruning.list" || return 1
    low python3 "$helium/utils/patches.py" apply "$src" "$helium/patches" || return 1
    touch "$src/.zelium-patched"
  fi
  if [[ ! -f $src/.zelium-stamped ]]; then
    say "adding Helium's resources and version"
    low python3 "$helium/utils/generate_resources.py" "$helium/resources/generate_resources.txt" "$helium/resources" || return 1
    low python3 "$helium/utils/replace_resources.py" "$helium/resources/helium_resources.txt" "$helium/resources" "$src" || return 1
    # helium_version.py appends to chrome/VERSION, so it must run exactly once per tree.
    low python3 "$helium/utils/helium_version.py" --tree "$helium" --platform-tree "$platform" --chromium-tree "$src" || return 1
    touch "$src/.zelium-stamped"
  fi
  relocate || return 1

  # zelium's own patches change while we work on them, so they are synced on every start: the
  # previous version is reversed and the current one applied, and our new files are copied in. The
  # record of what is applied lives in the tree, so it travels with every copy of it.
  say "syncing zelium's patches and files"
  python3 "$repo/scripts/check_patches.py" || return 1
  python3 "$repo/scripts/sync_patches.py" "$src" "$repo/patches" "$src/.zelium-applied" || return 1
  if [[ -d $repo/chromium ]]; then
    python3 "$helium/utils/mount.py" mount -d "$repo/chromium" "$src" || return 1
  fi
  # zelium's logo goes over the one Helium's resources put in (docs/branding.md).
  python3 "$repo/scripts/apply_branding.py" "$src" || return 1
  # Helium's translations and zelium's own go into the tree's .xtb files. A file is written only
  # when its content changes, so a sync that changes nothing repacks nothing (docs/translations.md).
  say "applying translations"
  python3 "$repo/scripts/apply_i18n.py" --tree "$src" --quiet || return 1

  say "writing GN args for $out"
  mkdir -p "$src/$out"
  # Later files override earlier ones; GN rejects a second assignment, so merge by key.
  python3 - "$helium/flags.gn" "$platform/flags.linux.gn" "$repo/flags.dev.gn" > "$src/$out/args.gn.new" <<'EOF' || return 1
import sys
args = {}
for path in sys.argv[1:]:
    for line in open(path, encoding='utf-8'):
        line = line.split('#', 1)[0].strip()
        if line:
            key, _, value = line.partition('=')
            args[key.strip()] = value.strip()
print(''.join(f'{key}={value}\n' for key, value in args.items()), end='')
EOF
  local regen=
  if cmp -s "$src/$out/args.gn.new" "$src/$out/args.gn"; then
    rm "$src/$out/args.gn.new"
  else
    mv "$src/$out/args.gn.new" "$src/$out/args.gn"
    regen=1
  fi
  # Only for a new out directory and for new args: the build regenerates build.ninja by itself
  # when a BUILD.gn or .gni file changed ("rebuild manifest" in its log). gn gen took 4-5 s of
  # every start, 13-91 s on a busy machine, and rewrote build.ninja, after which scripts/ship
  # asked gn for the runtime files again.
  if [[ -n $regen || ! -s "$src/$out/build.ninja" ]]; then
    (cd "$src" && low ./buildtools/linux64/gn gen "$out" --fail-on-unused-args) || return 1
  fi
}

# Waits while the build is paused or the buildbox is short of memory. After a stop for memory it
# also waits for usage to stay low for a minute, so the build does not flap.
wait_for_room() {
  local calm=$1
  while :; do
    if [[ -f $state/pause ]]; then
      set_state paused
      calm=0
    elif (($(anon_gib) >= resume_gib)); then
      set_state "waiting for memory: the buildbox uses $(anon_gib) GiB"
      calm=0
    elif ((calm >= 60)); then
      return
    else
      ((calm += 10))
    fi
    sleep 10
  done
}

# Takes the buildbox's zelium build slot on fd 8. Returns 1 when the build is paused while it waits.
take_slot() {
  exec 8>>"$slot"
  while ! flock -n 8; do
    if [[ -f $state/pause ]]; then
      exec 8>&-
      return 1
    fi
    set_state "queued: $(cat "$slot.owner" 2>/dev/null || echo 'another tree') is building"
    sleep 10
  done
  printf '%s/%s since %s\n' "$(id -un)" "$checkout" "$(date '+%F %T')" > "$slot.owner"
}
free_slot() { exec 8>&-; }

stop_build() {
  local pid=$1
  kill -INT -- "-$pid" 2>/dev/null
  for _ in {1..30}; do
    alive "$pid" || break
    sleep 1
  done
  kill -KILL -- "-$pid" 2>/dev/null
  wait "$pid" 2>/dev/null
}

# Holds the tree's lock on fd 6 for as long as this process lives. A publish or a copy of the tree
# holds it for a minute or two, so a build waits for it; with `quiet` the state is left alone.
lock_tree() {
  exec 6>>"$state/lock"
  while ! flock -n 6; do
    [[ ${1:-} == quiet ]] || set_state "waiting: the tree is being copied"
    sleep 5
  done
}

guard() {
  echo $$ > "$state/guard.pid"
  local pid=
  trap 'rm -f "$state/guard.pid" "$state/build.pid"' EXIT
  trap '[[ -n $pid ]] && stop_build "$pid"; set_state stopped; say "stopped"; exit 0' TERM INT
  lock_tree

  set_state preparing
  prepare || { set_state "failed while preparing"; exit 1; }

  local calm=60
  while :; do
    wait_for_room "$calm"
    take_slot || continue
    set_state building
    say "building chrome with $jobs jobs on ${cpus:-any CPU} at nice $nice_level"
    (cd "$src" && SISO_PATH=$src/third_party/siso/cipd/siso exec setsid \
      "${pin[@]}" nice -n "$nice_level" ionice -c 2 \
      python3 third_party/depot_tools/autoninja.py -k 0 -j "$jobs" -C "$out" chrome) &
    pid=$!
    echo "$pid" > "$state/build.pid"

    local reason=
    while alive "$pid"; do
      if [[ -f $state/pause ]]; then
        reason=paused
      elif (($(anon_gib) >= stop_gib)); then
        reason="the buildbox uses $(anon_gib) GiB"
      fi
      [[ -n $reason ]] && break
      # Every second: the state says "done" only once this loop sees siso gone, and a small
      # build is over in 15-25 s, so a longer sleep is a good part of the wait for it.
      sleep 1
    done
    if [[ -n $reason ]]; then
      say "stopping the build: $reason"
      stop_build "$pid"
      pid=
      free_slot
      calm=0
      continue
    fi

    wait "$pid"
    local status=$?
    pid=
    free_slot
    touch "$state/last-used"
    if ((status == 0)); then
      set_state "done"
      say "build finished"
      if wants_publish; then
        # In its own process, so a new start of this tree only waits for the copy to finish.
        nohup setsid bash "$repo/scripts/remote.sh" _publish >> "$log" 2>&1 < /dev/null 6>&- 7>&- 8>&- &
      fi
      exit 0
    fi
    set_state "failed with status $status"
    say "build failed with status $status"
    exit "$status"
  done
}

# A build of the main branch replaces a shared main build that is missing, on another Helium or
# older than ZELIUM_PUBLISH_MINUTES.
wants_publish() {
  [[ -n $shared && $branch == "$main_branch" ]] || return 1
  [[ -f $main/info && $(main_base) == "$base" ]] || return 0
  (($(date +%s) - $(stat -c %Y "$main/info") >= publish_minutes * 60))
}

# Makes a copy of this tree the shared main build. The tree's lock keeps a new build out of it
# while it is copied; @main is swapped under its own lock, which every copy from it holds shared.
# `publish auto`, run after a build, checks again whether it is still wanted once it has the tree,
# since another build of the tree may have come first and published already.
publish() {
  [[ -n $shared ]] || { say "no shared directory to publish to"; return 1; }
  lock_tree quiet
  if [[ $(cat "$state/state" 2>/dev/null) != done* ]]; then
    say "not publishing: the last build of this tree did not finish"
    return 1
  fi
  if [[ ${1:-} == auto ]] && ! wants_publish; then
    return 0
  fi
  set_state "done; publishing it as the shared main build"
  say "publishing this tree as the shared main build"
  local me next old
  me=$(id -un)
  for old in "$shared"/@main.next."$me".*; do
    [[ -d $old ]] && ! alive "${old##*.}" && rm -rf "$old"
  done
  next=$shared/@main.next.$me.$$
  mkdir -p "$next" || return 1
  if ! low cp -a --reflink=always --no-preserve=ownership "$src" "$next/src"; then
    rm -rf "$next"
    set_state "done"
    return 1
  fi
  # The other users copy it and may replace it later: readable files, writable folders for the
  # group (wheel, from the setgid shared directory).
  low find "$next" ! -type l \( -type d ! -perm -g+w -o ! -perm -g+r \) -exec chmod g+rw {} +
  printf 'by=%s\nfrom=%s\nbranch=%s\nbase=%s\n' "$me" "$checkout" "$branch" "$base" > "$next/info"
  exec 7>>"$shared/.lock"
  if ! flock -w 1800 7; then
    say "@main stays busy, not publishing"
    rm -rf "$next"
    set_state "done"
    return 1
  fi
  if [[ -d $main ]]; then
    mv --exchange -T "$next" "$main"
  else
    mv -T "$next" "$main"
  fi
  exec 7>&-
  [[ -d $next ]] && delete_later "$next"
  set_state "done"
  say "published as the shared main build"
}

# Deletes the user's trees unused for ZELIUM_KEEP_DAYS, and what an earlier deletion left behind.
prune() {
  local other last now
  now=$(date +%s)
  for other in "$home"/trees/*/; do
    other=${other%/}
    [[ -d $other && $other != "$tree" ]] || continue
    last=$(stat -c %Y "$other/state/last-used" 2>/dev/null || stat -c %Y "$other")
    ((now - last > keep_days * 86400)) || continue
    mkdir -p "$other/state"
    # A tree that is building or being copied holds its lock.
    (exec 5>>"$other/state/lock" && flock -n 5) || continue
    say "deleting the tree $(basename "$other"), unused for $keep_days days"
    retire "$other"
  done
  if [[ -d $trash ]] && ! pgrep -u "$(id -u)" -f "rm -rf -- $trash/" > /dev/null; then
    local left=("$trash"/*)
    [[ -e ${left[0]} ]] && delete_later "${left[@]}"
  fi
}

start() {
  local pid
  [[ -n $base ]] || die "no Helium commit given; run this through scripts/bb"
  if pid=$(guard_pid); then
    say "already running (pid $pid)"
    status
    return
  fi
  printf '%s\n' "$branch" > "$state/branch"
  printf '%s\n' "$origin" > "$state/origin"
  touch "$state/last-used"
  rm -f "$state/pause"
  prune >> "$log" 2>&1
  say "=== start" >> "$log"
  nohup setsid bash "$repo/scripts/remote.sh" _guard >> "$log" 2>&1 < /dev/null &
  sleep 2
  status
}

status() {
  local progress
  echo "tree:    ${tree#"$HOME"/} (${branch:-detached head}, Helium ${base:-?})"
  echo "state:   $(cat "$state/state" 2>/dev/null || echo 'never started')$(guard_pid > /dev/null || echo ' (not running)')"
  progress=$(tail -c 200000 "$log" 2>/dev/null | tr '\r' '\n' | grep -E '^\[[0-9]+/[0-9]+\]' | tail -1 | cut -c1-110)
  [[ -n $progress ]] && echo "last:    $progress"
  if [[ -f $slot ]] && ! flock -n "$slot" true; then
    echo "slot:    $(cat "$slot.owner" 2>/dev/null) is building"
  else
    echo "slot:    free"
  fi
  if [[ -f $main/info ]]; then
    echo "main:    $(main_info by)/$(main_info from) ($(main_info branch)), $(ago "$(stat -c %Y "$main/info")")$(
      [[ -n $base && $(main_base) != "$base" ]] && echo ", on Helium $(main_base)")"
  else
    echo "main:    no shared main build yet"
  fi
  echo "memory:  buildbox anon $(anon_gib) GiB (stop at $stop_gib, resume below $resume_gib, limit 24)"
  echo "cpus:    $jobs jobs on ${cpus:-any CPU} at nice $nice_level"
  echo "disk:    $(df -h --output=avail "$home" | tail -1 | tr -d ' ') free"
}

trees() {
  local other name
  for other in "$home"/trees/*/; do
    other=${other%/}
    [[ -d $other ]] || continue
    name=$(basename "$other")
    printf '%-24s %-12s %-14s %s\n' "$name$([[ $other == "$tree" ]] && echo ' *')" \
      "$(cat "$other/state/branch" 2>/dev/null)" \
      "$(stat -c %Y "$other/state/last-used" 2>/dev/null | { read -r t && ago "$t"; })" \
      "$(cat "$other/state/state" 2>/dev/null) $(cat "$other/state/origin" 2>/dev/null)"
  done
}

case ${1:-status} in
  start) start ;;
  status) status ;;
  log) tail -c 400000 "$log" | tr '\r' '\n' | tail -n "${2:-40}" ;;
  pause) touch "$state/pause" && say "pausing; progress is kept, resume with: scripts/bb resume" ;;
  resume) rm -f "$state/pause" && say "resuming" ;;
  stop)
    if pid=$(guard_pid); then
      kill -TERM "$pid"
      say "stopping (pid $pid)"
    else
      say "nothing is running"
    fi
    ;;
  publish)
    [[ -n $base ]] || die "no Helium commit given; run this through scripts/bb"
    guard_pid > /dev/null && die "a build of this tree is running; publish once it is done"
    publish
    ;;
  trees) trees ;;
  _guard) guard ;;
  _publish) publish auto ;;
  *) die "unknown command: $1 (start, status, log, pause, resume, stop, publish, trees)" ;;
esac
