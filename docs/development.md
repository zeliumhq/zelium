# Development

How zelium is put together and built day to day. The [README](../README.md) is for people who
want to run it.

## Repository layout

- `helium-linux/`: Helium's Linux packaging (submodule), with Helium itself in
  `helium-linux/helium-chromium/`.
- `patches/`: zelium's patch series (quilt `series`), applied after Helium's. New source files go
  into `chromium/` next to it, the way Helium keeps its own.
- `flags.dev.gn`: GN args of the development build, merged over Helium's.
- `docs/`: one file per feature, how it behaves and where its code is.
  [`dev-build.md`](dev-build.md) is about the development build itself.
- `design/`: HTML mockups the features were designed with.
- `branding/`: the logo, its generator and where its files go (`docs/branding.md`).
- `scripts/`: the build, packing and patch tools below.

## Running the development build

The development build runs on the instabox GUI machine through `igui` (the same machine and
virtual screen sonora uses): `scripts/ship` copies the files chrome needs at runtime there (gn's
runtime_deps, 1.1 GB the first time, then only what changed), `scripts/ship --libs` once installs
the system libraries gui's container image lacks, and `igui start scripts/zelium-gui` starts it,
with its profile in `~/zelium-run/profile` on that machine. `igui shot`, `click`, `type` and `key`
drive it; `igui stop` gives the machine back.

On a desktop, `scripts/pack` packs the same files with a launcher into
`.rbuild/dist/zelium-dev.tar.zst` (about 260 MB). Unpacked with
`tar --zstd -xf zelium-dev.tar.zst -C ~/.local/share`, `~/.local/share/zelium-dev/install` adds
"Zelium (dev)" to the application menu; it keeps its own profile in `~/.config/zelium-dev`.

## Building on the buildbox

`scripts/bb start` syncs the checkout to the buildbox and builds `chrome` in the background in the
checkout's own Chromium tree, `~/zelium/trees/<checkout>/src/out/Dev` (`scripts/bb path` names it).
`scripts/bb status`, `log`, `pause`, `resume` and `stop` control it, `scripts/bb trees` lists your
trees. Every clone and worktree gets its own tree, so builds of different branches never step on
each other; trees unused for a week are deleted.

A new tree does not start from scratch. `/home/.buildcache/zelium.dev/@main` holds a built tree of
the main branch for every user of the buildbox, and a new tree begins as a copy-on-write clone of
it, ready in a minute or two, that then builds only what its checkout changes. A successful build
of a checkout on `main` replaces that shared build when it is more than an hour old (or on another
Helium); `scripts/bb publish` replaces it at once. Siso records the files of a tree by absolute
path, so a copied tree gets that record rewritten for its own path first; without that, siso would
rebuild all of Chromium. A tree belongs to one Helium: after a Helium update it starts over, from
the shared build when that is on the same Helium, else from scratch (download, prune, patches).

Every start also brings zelium's own changes up to date in the tree: the patches applied last time
are reversed and the current `patches/series` applied (files that end up unchanged keep their
timestamps, so only real changes recompile), `chromium/` is copied in with Helium's mount tool,
`scripts/apply_branding.py` writes zelium's logo over Helium's (`docs/branding.md`), and
`scripts/apply_i18n.py` writes Helium's and zelium's translations into the tree's `.xtb` files,
both only the files whose content changes (`docs/translations.md`).

To work on a patch, `.src/` is a local git mirror of the Chromium files we touch (gitignored, the
list is `.src.list`). `master` is pristine Helium; every patch is a branch stacked in `series` order
(`branding`, then `defaults` on top of it, and so on), and `git -C .src diff <parent> <branch>`
gives its patch. Patches worked on in parallel get their own worktree in `.src-wt/<branch>`. A file
not yet in the mirror is fetched pristine from the buildbox
(`ssh buildbox tar -C $(scripts/bb path)/src -c <path> | tar -x -C .src-wt/<branch>`) and committed
on its own before it is edited, so the patch only carries our changes.

Patches apply without fuzz, so a hunk whose context moved after a Helium update is refused rather
than placed a few lines off. Before every build, `scripts/check_patches.py` compares the Helium
lines our patches remove with `patches/helium-removals`, and the build stops at any difference. A
conflict resolved against new Helium code can drop one of Helium's lines while everything still
applies, and this is where it shows up. When a removal is meant, `scripts/check_patches.py --write`
rewrites the list, and its diff in the commit names every Helium line we now take out.

The build runs the way sonora's do: on any CPU, with as many jobs as the buildbox's CPU quota allows
(12), at nice 0; downloads, copies and deletes run at the lowest CPU and I/O priority. Only one
zelium build runs on the buildbox at a time, whoever starts it; the others wait for it. A build
stops when the buildbox's memory runs short and continues once there is room again. `ZELIUM_CPUS` (a
taskset CPU list), `ZELIUM_JOBS`, `ZELIUM_NICE`, `ZELIUM_MEM_STOP_GIB` and `ZELIUM_MEM_RESUME_GIB`
change the limits.

## Keeping rebuilds small

A changed header rebuilds every file that includes it, and in Chromium that is soon a thousand files
and an hour of the buildbox. These rules keep zelium's changes from spreading:

- New strings go into `chromium/chrome/app/zelium_strings.grdp`, the messages of zelium's own
  `zelium_strings.grd`: its header is `chrome/grit/zelium_strings.h`, it has a pak per locale, and
  its IDs come last in `resource_ids.spec`, so a new string moves no other file's IDs. A string
  added to one of Chromium's grd files renumbers `chrome/grit/generated_resources.h`, which about
  850 files of the build include.
- Chromium's files call the features in `chromium/chrome/browser/ui/views/frame/zelium/` only
  through the headers in its `hooks/`: `common_hooks.h` for what many of them call, `<file>_hooks.h`
  for what one file calls alone. Each declaration there is a copy of one in a feature header
  (`sidebar_toolbar.h`, `powerbar.h`, ...), which keeps its documentation and is what zelium's own
  files include. A feature header changes with every change to its feature; a hooks header only when
  a function Chromium calls changes its signature, so the Chromium files around a feature don't
  rebuild with it. A copy that no longer matches fails at link time. For this, constants Chromium's
  files need become functions (`GetPageCardInset()`, not `kPageCardInset`), and types get headers of
  their own (`address_icons_mode.h`, `sidebar_row_state.h`, `window_controls_bar_layout.h`).
- Nothing more goes into Chromium's headers that many files include. `browser_view.h`, included by
  some 200 files of the build, has a friend and a member of zelium's and nothing else:
  `zelium::BrowserViewParts` (`chromium/chrome/browser/ui/views/frame/zelium/browser_view_parts.h`),
  one for each BrowserView. Zelium's state for a browser view and the code that needs BrowserView's
  private members go there, so browser_view.cc, which defines that code, is the only file to
  rebuild; what other files call is a function in a header of its own, as `zen_mode_reveal.h`. A
  new pref is named in a header of zelium's (`toolbar_place.h`, `unloaded_tabs_prefs.h`), not in
  `chrome/common/pref_names.h`, which about 1300 files include; the radius of the window's corners
  is still named there, as that line changes no more. A new color still goes into
  `chrome_color_id.h` (some 300 files): that is rare, and zelium has no range of color IDs of its
  own.
- `flags.dev.gn` sets `translate_genders=false`. The grammatical-gender copies of the locale paks
  are used on Android only; without them a changed string repacks one pak per locale, not four.
