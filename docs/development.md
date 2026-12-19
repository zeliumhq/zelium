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
- `scripts/`: the build, patch, branding and translation tools below.

## Building

`scripts/build SRC` builds the development build on your own computer. SRC is the Chromium tree
it works in, a directory outside the checkout. The first run makes that tree the way Helium's
build does: it downloads Chromium's source and Helium's dependencies (kept in
`~/.cache/zelium/downloads`), prunes the binaries, applies Helium's patches and adds Helium's
resources. That needs about 150 GiB of disk. Every run, the first included, then brings zelium's
changes up to date in the tree and builds `chrome` in `SRC/out/Dev`:

- the patches applied last time are reversed and the current `patches/series` applied
  (`scripts/sync_patches.py`). Files that end up unchanged keep their timestamps, so only real
  changes recompile;
- `chromium/` is copied in with Helium's mount tool;
- `scripts/apply_branding.py` writes zelium's logo over Helium's (`docs/branding.md`);
- `scripts/apply_i18n.py` writes Helium's and zelium's translations into the tree's `.xtb` files,
  only those whose content changes (`docs/translations.md`);
- the GN args are Helium's `flags.gn`, then `helium-linux/flags.linux.gn`, then `flags.dev.gn`,
  later files winning.

The machine needs Linux on x86-64 and what Helium's build image installs
(`helium-linux/docker/build.Dockerfile`, Debian trixie): the development packages listed there,
Python 3 with Pillow and requests, and NSS, which tools that run during the build link against.
The toolchain comes with the source. A first build compiles about 47 000 files, which took 13 hours
of a 4-core CI runner's time. After that a change rebuilds only what it touches. `ZELIUM_JOBS`
sets the number of compile jobs, and memory is what usually limits it: plan on 2 GiB a job.

A tree belongs to one Helium. After the checkout moves to a new Helium, `scripts/build` refuses the
old tree, and the next build starts in a new directory.

## Running it

The browser is `SRC/out/Dev/zelium`. Give it a profile of its own, so an installed Helium or
Chromium is left alone, and leave hardware video decoding off as the packaged development build
does (`docs/dev-build.md` says why):

```sh
SRC/out/Dev/zelium --user-data-dir=$HOME/.config/zelium-local \
  --disable-accelerated-video-decode --disable-accelerated-video-encode
```

## Working on a patch

`.src/` is a local git mirror of the Chromium files we touch (gitignored, the list is
`.src.list`). `master` is pristine Helium. Every patch is a branch stacked in `series` order
(`branding`, then `defaults` on top of it, and so on), and `git -C .src diff <parent> <branch>`
gives its patch. Patches worked on in parallel get their own worktree in `.src-wt/<branch>`. A file
not yet in the mirror is copied pristine from a tree with Helium's patches only (one made by
`scripts/build` before zelium's are applied, or with them reversed) and committed on its own before
it is edited, so the patch only carries our changes.

Patches apply without fuzz, so a hunk whose context moved after a Helium update is refused rather
than placed a few lines off. Before every build, `scripts/check_patches.py` compares the Helium
lines our patches remove with `patches/helium-removals`, and the build stops at any difference. A
conflict resolved against new Helium code can drop one of Helium's lines while everything still
applies, and this is where it shows up. When a removal is meant, `scripts/check_patches.py --write`
rewrites the list, and its diff in the commit names every Helium line we now take out.

## Keeping rebuilds small

A changed header rebuilds every file that includes it, and in Chromium that is soon a thousand files
and an hour of building. These rules keep zelium's changes from spreading:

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
