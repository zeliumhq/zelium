# Unloaded tabs

A tab that isn't loaded, because it was hibernated, discarded for memory, or restored with the
session and not opened yet, shows its icon faded and grey: a tab row at 50% opacity in grayscale
(Helium's `ui/tab-icon.patch`), an Essentials tile at 70% opacity and 60% saturation
(`docs/essentials-behaviour.md`, "Tile states"). The user asked for a way to turn that off, for the
rows and for the Essentials apart (2026-12-10): "добавь пожалуйста два тоггла: обесцвечивать
unloaded tabs / обесцвечивать unloaded essentials".

Settings → Appearance → Layout:

| Setting | Pref | Default |
| --- | --- | --- |
| Dim unloaded tabs | `zelium.dim_unloaded_tabs` | on |
| Dim unloaded Essentials | `zelium.dim_unloaded_essentials` | on; shown with the vertical layout, the only one with Essentials |

"Dim" and not "grey out" or "desaturate": the icon loses opacity as well as colour, and the
Essentials keep some of theirs.

With a setting off the icon is painted as that of a loaded tab:

- An unloaded Essential is painted as a loaded one in full: the plate instead of the empty well with
  the hairline, the loaded hover, the plate under a dark icon at full strength
  (`ShowsHibernated()` in `essentials_tile.cc`). The first version changed the icon alone and kept
  the well, as the Essential's way to say it is asleep without colour; the user rejected that the
  same day: "оно НЕ рисует им бекграунд который у них есть когда они загружены".
- The first setting covers every icon that isn't an Essential's: tab rows of the vertical strip,
  tabs of the horizontal one, pinned tabs.

How it is done:

- `chromium/chrome/browser/ui/views/frame/zelium/unloaded_tabs.{h,cc}`: a watcher owned by the
  browser view reads the two prefs (`chromium/chrome/browser/ui/tabs/zelium/unloaded_tabs_prefs.h`)
  and sets a property on the browser view.
- `zelium::GetEssentialIconFlags()` (`essentials_tab_icon.cc`), which `TabIcon` already asks for
  the favicon's paint flags, finds that property among the icon's ancestors. `TabIcon` knows
  nothing of profiles or prefs.
- A change repaints every view of the window that paints to a layer of its own, not the browser
  view alone: `View::SchedulePaint()` doesn't reach such views, and the tabs are among them. The
  first build changed the icons only once the pointer went over them.
- No patch of its own. The prefs are registered in `chrome/browser/ui/tabs/zelium/tab_strip_prefs.h`
  and allowed to settings in `settings_private/zelium_prefs.h`, the rows are in
  `zelium_layout_page.html.ts` and the strings in `zelium_settings_strings.h`, all of them reached
  through hooks that earlier patches add.

Verified in the VM (2026-12-10): a hibernated YouTube row and an unloaded Hacker News Essential, the
four combinations of the two settings, each change showing at once; the values survive a restart.
An Essential that came back unloaded after a restart: with its setting off the tile has the plate
of a loaded one and its icon at full strength, with it on the well and the faded icon.

Not verified: the horizontal tab strip, a second window open while the setting changes, incognito
(it reads the main profile's prefs through its own), dark theme. A tab that is being dragged in a
window of its own has no browser view above it, so its icon would be dimmed during the drag whatever
the setting says (from the review, not tried).

Reviewed by Claude Sonnet 5.5 (medium) on 2026-12-10: nothing above low. An unlisted header
(`unloaded_tabs_prefs.h` is in no `BUILD.gn`) and the order of one `#include` were left.
