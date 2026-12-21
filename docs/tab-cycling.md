# Tab cycling

Ctrl+Tab goes through the tabs in the order they were last used, and while Ctrl is held a row of
previews in the middle of the window shows where it is, as in Zen. All three
parts came on 2026-12-16: the order on by default, a tab opened with a middle click as the next one,
and Zen's preview drawn in zelium's own style.

Code in `chromium/chrome/browser/ui/views/frame/zelium/tab_cycler.{h,cc}` (the cycle) and
`tab_cycle_preview.{h,cc}` (the card). Patch `patches/zelium/tab-cycling.patch` sends Helium's
`TabStripModel::SelectMRUTab()` there; the default is in `patches/zelium/defaults.patch`.

## The order

Helium has the setting, "Cycle tabs in recently used order" (`helium.browser.mru_tab_cycling`,
off in Helium). zelium turns it on (see [defaults.md](defaults.md)). With it off, Ctrl+Tab goes to
the next tab in the strip as before, and nothing below applies.

The order is the active tab, then the others by `WebContents::GetLastActiveTimeTicks()`, newest
first (`GetCycleOrder()` in `tab_cycler.cc`). Chromium sets that time when a tab is shown, and to
the time it was made for a tab never shown. Helium sorted all the tabs by it, the active one
included, and that broke the middle click case. A link opened with a middle click is newer
than the moment the active tab was shown, so it sorted first, the active tab second, and the first
Ctrl+Tab "went" to the tab already in sight. Nothing happened, and the new tab came last. With the
active tab put first, the new tab is the next one: Ctrl+Tab goes there at once, as in Firefox and
Zen. Several links opened in a row come newest first.

Hibernated Essentials and the tabs of other workspaces are left out, as in Helium's cycling
(`EraseSkippedTabs()`, `IsHiddenByWorkspace()`).

## Holding Ctrl

Helium activated each tab as Ctrl+Tab passed it. Now the presses move a selection in the preview
and nothing is activated until Ctrl is released, as in Firefox and Zen: passing a tab doesn't load
it, and an unloaded tab is woken only when it is chosen.

- The first press starts the cycle, with the next tab selected. A quick Ctrl+Tab switches on
  Ctrl's release without the card flashing up: the card comes 150 ms after the first press with
  Ctrl still held, or at once with the second press.
- Ctrl+Shift+Tab goes back, and wraps around to the tab used longest ago.
- A click on a preview activates that tab. Escape, a click anywhere else, and the window losing the
  focus end the cycle on the tab it began with.
- A tab that closes during the cycle leaves it. With one tab left the cycle ends.
- Another tab activated by something else while Ctrl is held, such as a workspace switch with
  Ctrl+1 to Ctrl+9, ends the cycle where that put it: the order it began with is stale.
- Escape works where the desktop leaves Ctrl+Esc to the window. Xfce, for one, opens its
  applications menu with it, which takes the focus and ends the cycle.
- The powerbar closes when a cycle starts, as it would with the tab switch.

Ctrl's release is seen by a monitor of the window's events (`views::EventMonitor`), as Helium's
`TabCyclingEventHandler` saw it. Should it be missed, the next key without Ctrl ends the cycle
too, and the selection is activated. Ctrl+Tab remapped to a key without Ctrl in the keyboard
shortcuts page has no Ctrl to hold: it activates the previous tab at once
(`IsCtrlHeld()`, which looks at the key event the window is dispatching). That needs the browser
to have the key while the window dispatches it, as it has Ctrl+Tab, a key reserved for the
browser. A remapped key the page gets first comes back to the browser after its dispatch, is
taken for Ctrl+Tab, and its cycle waits for the next key, a click or the focus leaving. macOS
has no aura dispatcher to look at, so there every press is taken for Ctrl+Tab, and the first key
event without Ctrl ends the cycle.

## The card

The card is a child of the browser view with a layer, over every other overlay, the find bar
included (`BrowserOverlayRole::kTabCyclePreview`, see `browser_overlays.h`). It is drawn in one
`OnPaint()`, no child views: the card, its shadow and the tabs over it. A step repaints the tabs
the selection left and came to, the pointer the tab it left and the one it is over, a preview
coming in its own tab, each with the part of the card under it; the whole card is drawn again as
it comes up, gets another size, shows other tabs or the theme changes. A move alone takes the
layer as it is.

The tabs stay in the card's layer for their titles: they are subpixel antialiased, which blends
each colour channel with the card under them. On 2026-12-21 the row briefly had a layer of its
own, so a step wouldn't raster the card's shadow again, and the titles were drawn into its
transparent pixels as the powerbar's rows were, whose text came out heavier, with coloured
fringes ([powerbar.md](powerbar.md)).

| | |
| --- | --- |
| Previews | 176 × 110 (16:10), cropped from the page's top, corners of 6 px, a hairline in the text's colour at 10% |
| Title | the favicon and the tab's title under the preview, elided; the selected one in the text's colour, the others dimmed |
| Selection | the omnibox's selected row fill around the preview and the title, corners of 10 px; hovered tabs get the hovered row fill |
| Card | the powerbar's background, shadow and motion (100 ms in from 96%, 80 ms fade out), 8 px around the row, corners of 18 px |
| Count | up to 7, as Firefox's panel, fewer in a narrow window; the row scrolls with the selection |

The corners are concentric: the card's 18, less 8 to the selection's fill, is 10, less 4 to the
preview, is 6.

The previews are Chromium's tab thumbnails, the ones its hover cards show (`ThumbnailTabHelper`,
on in Helium with `TabHoverCardImages`). The card subscribes to each tab's thumbnail while it is
up, which has Chromium capture a loaded tab that has none yet. The active tab's thumbnail is the
one from when it was last left, so a cycle captures it anew as it starts
(`CaptureThumbnailOnTabBackgrounded()`). A tab with no thumbnail, such as one restored at startup
and never loaded, shows its favicon on a plain fill.
