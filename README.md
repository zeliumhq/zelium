<div align="center">

<h1>Zelium</h1>

<p align="center">
  <a href="https://github.com/zeliumhq/zelium/releases/tag/dev">Download</a>
  ·
  <a href="docs">Docs</a>
  ·
  <a href="docs/development.md">Development</a>
</p>

[![License](https://img.shields.io/badge/license-GPL--3.0-blue?style=flat-square)](./LICENSE)
![Platform](https://img.shields.io/badge/platform-Linux_x64-blue?style=flat-square)
![Status](https://img.shields.io/badge/status-alpha-orange?style=flat-square)

### A native, sidebar-first browser

Zen's and Arc's way of browsing on [Helium](https://github.com/imputnet/helium), built in Chromium's
own **native** UI.
</div>

> [!WARNING]
> **Zelium is in early development.**
>
> It runs on Linux only and has no releases yet. The development build follows every commit on
> `main`, so expect bugs, and settings that move between builds.

## Features

- **Compact layout.** No toolbar across the top: the address field, navigation and the app menu
  sit at the top of the sidebar, extensions at its foot, and the page takes the window's full
  height. A layout with the toolbar across the top is one setting away.
- **Workspaces**, each with its own tabs, switched with the dots at the foot of the sidebar or
  Ctrl+1 to Ctrl+9.
- **Essentials**: a grid of tiles for the web apps you keep open, the same in every workspace.
  Closing one only unloads it, and a double click takes it back to its home page.
- **Tree tabs** in the manner of Sidebery, off by default.
- **Powerbar**: Ctrl+T opens the address field in a panel over the page. A tab opens only when
  you go somewhere.
- **Ctrl+Tab** goes through the tabs in the order they were last used, with a row of their
  previews while Ctrl is held. A link opened with a middle click is the next one.
- **Compact mode**: Ctrl+S hides the sidebar, and it slides over the page when the pointer reaches
  the window's edge.
- **Media player** at the foot of the sidebar: what plays in another tab, with play/pause at hand
  and a progress bar, track skipping, mute and picture-in-picture under the pointer.
- **Redesigned pages**: settings, history, downloads and extensions in Zelium's own design.

Underneath it is Helium, with its privacy defaults and uBlock Origin built in.

## Installation

### Linux

Download `zelium-dev.tar.zst` from the [development build](https://github.com/zeliumhq/zelium/releases/tag/dev),
unpack it and add it to the application menu:

```sh
tar --zstd -xf zelium-dev.tar.zst -C ~/.local/share
~/.local/share/zelium-dev/install
```

It shows up as **Zelium (dev)** and keeps its profile in `~/.config/zelium-dev`, so an installed
Helium or Chromium is left alone. To remove it, delete `~/.local/share/zelium-dev` and
`~/.local/share/applications/zelium-dev.desktop`.

The development build is a component build: it is slower than a release build and runs
without hardware video decoding ([why](docs/dev-build.md)).

## Building

Zelium is a patch series on top of Helium's Linux build: `patches/series` applies after Helium's
patches, new source files in `chromium/` are copied into the tree, and `flags.dev.gn` adds to
Helium's GN flags. `scripts/build` builds the development build on your own computer
([docs/development.md](docs/development.md)). Release builds run on GitHub Actions in zelium-linux
and zelium-windows ([docs/ci](docs/ci/README.md) says how).

Each feature has a page in [docs](docs) on how it behaves and where its code is.

## Credits

Zelium stands on the work of other projects:

- [Helium](https://github.com/imputnet/helium) by imput, with
  [ungoogled-chromium](https://github.com/ungoogled-software/ungoogled-chromium) and
  [Chromium](https://www.chromium.org/) beneath it: the whole browser Zelium changes.
- [Zen](https://github.com/zen-browser/desktop), [Arc](https://arc.net) and
  [Sidebery](https://github.com/mbnuqw/sidebery): the ideas for the layout, workspaces, Essentials
  and tree tabs.
- [Argon](https://github.com/Act0r1/helium-spaces) and
  [Stedding](https://github.com/ysalitrynskyi/stedding-browser): workspaces and Essentials on
  Chromium, studied before writing Zelium's.

Zelium uses Helium's online services (extension downloads, component updates) as Helium does.

## License

Copyright (C) 2026 The zelium Authors.

Zelium is free software, released under the [GNU General Public License version 3](LICENSE).
Code from other projects keeps its license: Chromium's is BSD-3-Clause, with its third-party
components under their own; Helium's is GPL-3.0; ungoogled-chromium's is BSD-3-Clause.

Zelium is an independent project, not affiliated with or endorsed by imput (Helium), the Zen
Browser team or The Browser Company (Arc).
