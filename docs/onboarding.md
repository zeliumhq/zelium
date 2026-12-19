# The onboarding

Patch `onboarding`, new files in `chromium/components/helium_onboarding/src/zelium/`, and two
lines of `branding/resources.txt`. The mockup is [`design/onboarding.html`](../design/onboarding.html),
agreed on 2026-12-18 with three changes that the code has and the mockup doesn't: the password
managers are one list of rows, the title of every step between Welcome and Finish is in the same
place, and Welcome is larger (a 28 px title under a 72 px logo).

The first-run wizard, chrome://setup, is Helium's: imputnet/helium-onboarding (GPL-3.0), a
Svelte and Vite app that Helium's `deps.ini` unpacks into `components/helium_onboarding/` with
its `node_modules`, and that the build turns into a WebUI with `vite build` and grit. Out of the
box it is Helium's: its logo, Instrument Sans, a gradient shimmer behind the pages, large rounded
cards, and a floating pill for Back and Next. zelium keeps the flow, the markup, the strings and
what each choice does, and changes the look to that of its settings pages
([webui-design.md](webui-design.md)).

## What changes

- The logo. Welcome, Finish and the middle of the import step's browsers show zelium's lotus
  (`branding/svg/icon.svg`, which `scripts/apply_branding.py` writes to `src/zelium/lotus.svg`)
  where Helium shows its own; the services step has a cloud where it has Helium's logo. The tab's
  icon is `branding/png/product_logo_128.png` over Helium's `public/favicon.png`.
- The background is plain: no gradient shimmer (`App.svelte`), and a faint glow behind the logo
  on Welcome and Finish.
- Inter instead of Instrument Sans, from `chrome://resources/inter/` as in the settings pages;
  the page's CSP allows fonts from chrome://resources.
- Each step is a 560 px column 64 px under the top, its header a 28 px icon tile beside a 20 px
  title. The import step puts its row of browsers under the header rather than above it, so the
  title doesn't move from step to step.
- Choices are cards of rows with hairlines between them, as on chrome://settings: a radio in
  front of a search engine or of the default browser's yes and no, a checkbox in front of a
  profile, a switch after a service. The password managers are one card too, with an outline
  Install button and a muted Installed.
- Back and Next are in a bar along the bottom of the window, with one segment between them for
  each step this run shows (`PageNavigation.svelte`, with the skip rules of
  `onboarding-flow.ts`): turning Helium services off drops the password managers' step, and the
  count follows. Next is the primary button: near-black in light, near-white in dark, no brand
  color.
- The page title is "Zelium Setup" (`index.html`). The other strings come from
  `helium_onboarding_strings.grdp` through grit, which writes Zelium for Helium
  ([product-name.md](product-name.md)); "Helium services" stays, as they are Helium's.

## How the code is laid out

`src/zelium/zelium.css` holds the design: the tokens of `cr_elements/zelium_tokens.css` (which
the onboarding doesn't load, as it is not a Polymer or Lit page) mapped onto the names of
Helium's design system, `@imput/helium-prism`, and then the rules for each part. `main.ts` loads
it after prism's styles and `app.css`, so a rule of equal weight wins; the rules that change a
Svelte component's own styles start at `#app`, which outranks Svelte's scoped class selectors.
Prism's buttons, cards and `.selected` are global styles; its Toggle, Checkbox and Tooltip are
components with scoped styles, which is why their rules start at `#app` too.

The patch touches as little of Helium's markup as it can: the logo components in three pages, the
graphic's middle icon, the shimmer in `App.svelte`, the steps in `PageNavigation.svelte` (and
the export of the skip rules they use), and the CSS import. Everything else is CSS, so a new version of Helium's onboarding mostly needs the
selectors checked, not the patch redone.

Two changes to `BUILD.gn` are for incremental builds, which Helium's own builds don't do here:

- It lists the files zelium adds or patches as inputs of the `vite build` action. Helium's
  inputs name `src` and `public`, directories, and a directory is newer only when an entry in it
  is added or removed: without the list, a build after a change to `zelium.css` or a patched page
  would keep the old bundle.
- Vite runs with `--emptyOutDir`. The output, `gen/components/helium_onboarding/dist`, is
  outside the project, which Vite doesn't empty by itself, and the bundle's file names carry a
  hash: every rebuild left the last one's files in place, and the generated `.grd`, which lists
  everything there, went past the 48 resource IDs it has (`IdRangeOverflow` in grit).

## The import lock dialog

Patch `import-lock-dialog`. Importing from Zen or Firefox while it runs, or Chrome's extensions
while Chrome runs, opens "Import profile still in use" over the page. Helium's importer (Brave's
code) makes it a child widget of the page's native view, and a child widget takes its focus
manager from the window above it. A crash on 2026-12-19 came from a page whose native view was in
no window: the dialog had no focus manager, and `DialogClientView::SetupLayout()` dereferenced it
as the dialog was built, in the onboarding's import step from Zen and from Chrome alike. It did
not happen again on a fresh profile or on a copy of a long-used one.

`ImportLockDialogView::Show()` now hangs the dialog from the page only when a window with a focus
manager is above it, then tries the browser window, and with neither opens it as a window of its
own, as Chromium's own importer does.

## Working on it

The onboarding runs outside the browser with Vite's dev server, which is the fast way to change
it:

1. Copy `components/helium_onboarding/` out of a build tree (it has `node_modules` and the
   generated `src/lib/strings.ts`).
2. Put zelium's `src/zelium/` files and `branding/svg/icon.svg` (as `src/zelium/lotus.svg`) in,
   and apply `patches/zelium/onboarding.patch` with `patch -p3`.
3. Run `node node_modules/vite/bin/vite.js` in it and open the address it prints. The strings
   are the grdp's English ones with Helium in them, and the font falls back unless Inter is
   served next to the page; the browser calls answer with fixed data (`chrome-send-polyfill`).

In the browser, chrome://setup opens on a new profile, or by its address on any profile.
