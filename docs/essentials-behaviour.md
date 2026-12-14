# Essentials

Essentials are the grid of favicon tiles at the top of the sidebar, under the address field. They show
in every workspace and every window: the handful of web apps you keep running, like mail, calendar
and chat. This document fixes how they behave and look before any code is written. The mockup is
[`design/essentials-mockup.html`](../design/essentials-mockup.html), and the recommended design
in it is **D · Lumen**.

Sources were checked on 2026-12-08:

- Zen's source at commit
  [`902bc2f`](https://github.com/zen-browser/desktop/tree/902bc2ff351c4d462caed0cf087385471405d15a)
  (links below are relative to it), Zen's docs, issues, PRs and release notes.
- Arc's help centre, read through archive.org because resources.arc.net blocks scripts, and Arc's
  release notes.
- Helium's pins in `helium-linux/helium-chromium`.

Where a claim comes from a user report rather than the vendor, it says so.

## Decision summary

| Topic | Zen | Arc | zelium |
| --- | --- | --- | --- |
| What an Essential is | a pinned tab with `zen-essential` | a "Favorite" tab | a Helium persistent pin |
| Max count | 12, pref `zen.tabs.essentials.max` | 12 per profile | 12, hidden pref |
| Columns | up to 4, balanced | depends on width | 3–5 by width, balanced rows |
| Close (Ctrl+W) | unload, reset to home, switch away | closes the tab, the tile stays | hibernate; the next activation loads home |
| Middle-click | meant to unload | nothing (user report) | hibernate |
| Double-click | reset to home | reset to home | reset to home |
| Back to home | menu, shortcut, double-click | menu, double-click | home button in the address field, menu, shortcut, double-click |
| Links to other sites | Glance (peek) | Peek | new tab (Helium); peek later |
| Loaded vs unloaded | barely visible (icon at 50%) | no indicator, a common complaint | empty well, plate or card |
| Unread or attention | dot under the icon, from `(n)` in the title, Twilight only | badges for a few sites | dot in the top corner |
| Audio | small speaker over the icon | animated notes | small equaliser under the icon |
| Workspaces | every space, or per container (default on) | every space | every space |
| Windows | one shared instance (window sync, 1.18+) | one instance (tab handoff) | a copy per window (Helium); hibernate idle copies later |
| Profiles | per profile | per profile | per profile |
| Ctrl+1…8 | Essentials counted first | Favorites counted first | Essentials counted first (Chromium order) |

## The model: Essentials are Helium's persistent pins

Helium already ships everything an Essential needs, in `patches/helium/core/pins/*` and
`chrome/browser/ui/tabs/helium_pins_*`:

- **One pin list per profile.** It lives in prefs, and every normal window holds a copy of every
  pin. Missing copies are added hibernated (`helium_pins_service.h`: "Each window has its own tab for
  every pin, a copy of the pin"). Order, pinned URL and splits are kept in sync across windows.
- **Hibernate on close.** Closing a pin discards it instead
  (`HandleUserClosingTabs`). When a hibernated pin is activated again it loads its pinned URL rather
  than its last page (`ScheduleHibernation`, `return_on_activation`). Hibernated pins are never woken
  just to replace a closed tab (`WouldShowHibernatedPin` in `DetermineNewSelectedIndex`).
- **Pinned URL.** It is captured when the tab is pinned, and follows the first commit if the tab
  was pinned mid-redirect. The tab context menu has "Return to pinned URL" and "Use current URL as
  pinned URL" (`pinned-url.patch`).
- **Links that leave the pin.** A user-gesture navigation to another origin opens in a new tab
  (`IsOutsidePin`, `helium_pins_navigation_throttle.cc`). POSTs, history navigations, reloads and
  script redirects stay in the pin.
- **Drag to pin.** Dragging a tab over the pinned area pins it (`drag-to-pin.patch`).
- **A grid already.** The vertical strip lays pins out in rows of square tiles, at least 42 DIP wide,
  inside an outlined container (`pins-ui.patch`).
- **Containers.** With Brave's containers patch, a pin reopens in its container
  (`brave/containers/pinned-tabs.patch`).
- **Incognito and guest windows** get their own in-memory pin list, which starts empty
  (`pin-sync.patch`).

**Decision.** An Essential is a Chromium-pinned tab whose window keeps persistent pins
(`helium_pins::IsPersistentPin`). zelium renames the UI ("Pin" becomes "Add to Essentials"),
restyles the pinned container into the grid below and adds a few commands. It does not build a
second pin system.

Zen's per-workspace "pinned tabs" (pinned rows under the space name) are a different, later concept.
They arrive with workspaces (Argon's port), stored as tab extra data, and are not Chromium-pinned.

The "Keep pinned tabs across windows and sessions" setting (`helium.browser.persistent_pins`,
default on) becomes "Keep Essentials in every window". When it is off, each window has its own
pinned tabs, drawn the same way but closed like ordinary tabs.

## Layout

The grid sits 8 DIP under the address field and spans the same width: the sidebar's inner width,
that is the sidebar width minus 2 × 8 DIP padding. The space name follows 12 DIP below the grid.

### Tile

| | Lumen (recommended) | Zen, for reference |
| --- | --- | --- |
| Height | 44 DIP | 46 px (`#zen-essentials { --tab-min-height: 46px }`) |
| Width | stretched to fill the row | stretched (`1fr`) |
| Corner radius | 12 DIP | `--border-radius-medium` with a superellipse |
| Gap | the strip side padding (6 DIP compact, 8 DIP spacious), so gaps match the margins | 4 px |
| Icon | 20 DIP, centred | 16 px favicon |

Favicons are usually 16 px, or 32 px on HiDPI. Use the largest bitmap the favicon service has for
the page (touch icons through `LargeIconService` when cached). If the best bitmap is smaller than
20 DIP at the device scale, draw it at 16 DIP rather than upscale it. A page without a favicon gets
Helium's square NTP monogram.

In the dark theme, a mostly dark, monochrome favicon gets a light 20 DIP rounded plate behind it at
76% icon size: code hosts and news sites otherwise vanish. The luminance check runs once per
favicon change. The mockup's "Dark icon" cell shows this.

### Columns and rows

```
inner   = sidebar width − 16
columns = clamp(floor((inner + gap) / (48 + gap)), 3, 5)    // gap = 8
rows    = ceil(n / columns)
columns = ceil(n / rows)                                    // balance: no row has 2+ empty cells
```

| Sidebar width | Max per row | 8 Essentials | 12 Essentials |
| --- | --- | --- | --- |
| 200–228 DIP | 3 | 3 + 3 + 2 | 3 × 4 |
| 232–284 DIP | 4 | 4 + 4 | 4 × 3 |
| 288–320 DIP | 5 | 4 + 4 | 4 × 3 |

Columns have equal widths and the last row starts at the left. With one or two Essentials the
tiles stretch across the row, as in Zen and Arc.

Balancing copies Zen's "hack types" (`ZenSpaceManager.mjs`, `data-hack-type`): 5 tiles become
3 + 2 and 6 or 9 tiles use 3 columns, so no row is left with a single tile. Zen caps rows at four
tiles (`minmax(max(23.7%, …), 1fr)` in `vertical-tabs.css`). zelium allows five, because its
sidebar is often wider than Zen's default, and the balancing still turns 8 into 4 + 4.

Zen [refused](https://github.com/zen-browser/desktop/pull/8678) a per-row setting as "deliberately
structured and tightly tuned". zelium follows that: no columns setting, the width decides.

### Limit and overflow

- At most 12 Essentials per profile, a hidden pref `zelium.essentials.max`. Zen and Arc both use
  12:
  - Zen: [`prefs/zen/zen.yaml`](https://github.com/zen-browser/desktop/blob/902bc2ff351c4d462caed0cf087385471405d15a/prefs/zen/zen.yaml),
    introduced in 1.12.3b.
  - Arc: raised from 8 to 12 in its January 2023 release notes.
- Zen's maintainer gave two reasons in [PR 8441](https://github.com/zen-browser/desktop/pull/8441):
  essentials overflow the window, and people "misusing this feature as pinned tabs rather than
  highly important apps". Both apply here: 12 tiles at 3 columns are already 200 DIP high.
- At the limit, "Add to Essentials" is disabled and shows "12 / 12", as Zen does
  (`tab-context-zen-add-essential-badge`).
- A tab dragged over a full grid gets no slot. The grid draws a 1.5 DIP dashed outline in the
  danger colour and the line "Essentials are full · 12 of 12" appears under it.
- More than 12 can still arrive, from an older profile, a changed pref or session restore. Such
  Essentials are kept, never dropped, and nothing more can be added until the count is below the
  limit (Zen behaves the same, [issue 8900](https://github.com/zen-browser/desktop/issues/8900)).
- Reordering is always allowed, also at 12/12. Zen blocked it until 1.21.10b
  ([issue 14726](https://github.com/zen-browser/desktop/issues/14726)).
- The grid never scrolls on its own. The tab tree below it scrolls.

### Empty grid

With no Essentials the grid takes no space. While a tab is being dragged, a 64 DIP dashed drop zone
reading "Drag tabs here · Essentials stay in every space" appears in its place. Zen shows a similar
promo while dragging into an empty grid (`ZenEssentialsPromo.mjs`). The mockup shows the zone at
rest only to illustrate it (set Essentials to 0).

### Collapsed sidebar

In the icon-only strip, Essentials become one column of square tiles (the strip's tab size, as
Helium's collapsed pins today), separated from the tabs by a hairline. Zen does the same
(`grid-template-columns: 1fr`).

## Tile states

These are the tiles with the depth effect on (`zelium.tab_depth`). By default every tile is filled
flat as Zen does and the active one is tinted by its favicon. [`tab-rows.md`](tab-rows.md) has
both, the spacing of the grid and its corners.

Each state has its own channel, so states combine without colliding:

- **Fill** says whether the Essential is alive: empty well, plate or card.
- **Icon treatment** says asleep: dimmed and desaturated.
- **Top-right corner:** attention.
- **Under the icon:** media.

Colour is never the only signal.

| State | Source in Chromium/Helium | Lumen (light / dark) |
| --- | --- | --- |
| Hibernated | `helium_pins::IsHibernated()`: discarded, or restored and not loaded | no fill; 1 DIP inset hairline `fg/11%` / `white/12%`; icon at 70% opacity, 60% saturation (after a restart most tiles are hibernated; at 50% / 25% the whole grid read as disabled) |
| Loaded | otherwise | plate `white/55%` / `white/8.5%` with a 0.5 DIP shadow / top highlight; icon at full strength |
| Hover | mouse over | hibernated: wash `fg/4.5%`, icon at 75%; loaded: plate `white/68%` / `white/13%` |
| Active | active tab of the window | card `#fff` / `white/20%` with the tab-row card shadow (same as the active tab row); faint favicon-tinted glow at the bottom edge |
| Pressed | mouse down | the hover fill one step darker; no movement |
| Loading | `TabNetworkState` | Chromium's `TabIcon` throbber ring around the icon, as in tab rows (Zen hides it; waking a hibernated tile needs feedback) |
| Playing audio | `TabAlertState::AUDIO_PLAYING` | 3-bar equaliser, 2 DIP bars 2 DIP apart, up to 8 DIP high, 5 DIP above the bottom edge; the icon moves up 4 DIP; static bars under reduced motion |
| Muted | `AUDIO_MUTING` | a 10 DIP speaker-with-slash in the same place |
| Camera, mic or screen capture | `MEDIA_RECORDING`, `VIDEO_CAPTURING`, `DESKTOP_CAPTURING` | Chromium's red capture glyph in the same place; it wins over audio |
| Attention | `TabIcon` attention (`kTabWantsAttentionStatus`, `kBlockedWebContents`), or an unread count in the title | 6 DIP accent dot, 6 DIP from the top and right edges; hidden while the tile is active |
| Crashed | sad tab | sad-tab icon; a click reloads |
| Drop slot | drag in progress | dashed 1.5 DIP accent border, accent fill at 10%, same size as a tile |
| Focused | keyboard focus | 2 DIP accent focus ring, 1 DIP outside the tile |

**Unread count.** A title starting with `(n)` or `(n+)`, where n is digits with consistent
thousands separators, followed by a space. This matches Zen's unread dot
([PR 16438](https://github.com/zen-browser/desktop/pull/16438) and
[`browser_essential_unread_dot.js`](https://github.com/zen-browser/desktop/blob/902bc2ff351c4d462caed0cf087385471405d15a/src/zen/tests/tabs/browser_essential_unread_dot.js),
which accepts "(3)" and "(99+)" and rejects "(3 unread)" and "(1,234.567)"). The dot clears when
the count leaves the title. Opening the tile clears `TabWantsAttention`, not the count.

**Hover card.** A tile has no label, so Chromium's tab hover card does the naming: title, host, and
"Hibernated" or the memory use. Arc users complain about icon-only tiles
([reddit](https://www.reddit.com/r/ArcBrowser/comments/17c4nxk/)); the hover card is the answer, not
labels.

**Why these and not Zen's:**

- Zen fades only explicitly unloaded tabs, to 50%: `browser.tabs.fadeOutExplicitlyUnloadedTabs`
  in [`prefs/firefox/browser.yaml`](https://github.com/zen-browser/desktop/blob/902bc2ff351c4d462caed0cf087385471405d15a/prefs/firefox/browser.yaml).
  Its close shortcut then removes the `discarded` attribute again (`ZenPinnedTabManager.mjs`,
  `onCloseTabShortcut`), so an unloaded Essential looks almost like a loaded one. Users notice
  ([discussion 12914](https://github.com/zen-browser/desktop/discussions/12914)).
- Arc has no indicator at all, a recurring complaint
  ([reddit](https://www.reddit.com/r/ArcBrowser/comments/1c9w2fp/)).
- With hibernate-on-close, most Essentials are asleep after a restart. The grid should show that
  honestly and light up as they are used.

## Interaction

### Pointer

| Input | Result |
| --- | --- |
| Click | Activates the Essential. A hibernated one loads its home URL. Clicking the active one does nothing. |
| Middle-click | Hibernates it: the same as Ctrl+W, without switching if it isn't active. Zen intends the same ([issue 15509](https://github.com/zen-browser/desktop/issues/15509)); Arc does nothing. |
| Double-click | Takes it back to its home URL, as in Zen and Arc. The first version did nothing here, because Zen users reset by accident ([discussion 16965](https://github.com/zen-browser/desktop/discussions/16965)). The user asked for Zen's double-click on 2026-12-12 ("то же самое для essentials только там это дабл клик"). The strip's event handler does it on the second release, `WorkspaceStrip::OnMouseEvent()`. |
| Ctrl+click, Shift+click | Chromium's tab multi-selection, so Unload and Remove from Essentials work on several tiles. |
| Right-click, Menu key, Shift+F10 | The context menu below. |
| Drag | A 5 DIP threshold, then the tile lifts (card fill, larger shadow, 1.04 scale) and a drop slot opens at the insertion point. |

### Close and unload

Ctrl+W on an active Essential hibernates it and activates another tab with Helium's existing rule:
a loaded tab, never a hibernated pin, a New Tab if nothing is left
(`helium_pins::ActivateReplacementTab`). The next activation loads the home URL. This equals Zen's
default `reset-unload-switch`
([`prefs/zen/workspaces.yaml`](https://github.com/zen-browser/desktop/blob/902bc2ff351c4d462caed0cf087385471405d15a/prefs/zen/workspaces.yaml)).

Arc keeps the last page instead, per a [user report](https://www.reddit.com/r/ArcBrowser/comments/12cr3r0/).
zelium follows Helium and Zen: an Essential is an app with a home, and a stale deep page on return
is a known Arc complaint.

There is no "Close" for an Essential. The menu says "Unload". Zen removed Close for essentials
and declined a PR to bring it back, because "essentials shouldn't really be closed"
([PR 15924](https://github.com/zen-browser/desktop/pull/15924)).
Removing is a separate, explicit action.

### Home URL and navigating away

- Every Essential has a **home URL**: Helium's pinned URL.
- Navigating within the same origin stays in the Essential, and its current URL drifts from home.
  Fragment-only changes count as home, as Zen's `#isPinnedUrl` does.
- A user-gesture link to another origin opens a new foreground tab. That is Helium's
  `IsOutsidePin` today; once zelium has a peek or Glance view, such links open there instead, as in
  Zen ([glance docs](https://github.com/zen-browser/docs/blob/main/content/docs/user-manual/glance.mdx),
  pref `zen.glance.open-essential-external-links`) and Arc (Peek). The new tab becomes a root in
  the current space's tree: pinned parents are ignored, see `docs/tree-tabs.md`.
- **Away from home** shows only in the address field, not on the tile: a 20 DIP tile cannot carry
  Arc's "/" marker legibly.
  - The field draws `host + home path` normally and the rest of the URL dimmed.
  - A 24 DIP home button sits at the field's end, with the tooltip "Back to this Essential's home
    page (host/path)". Clicking it runs Helium's `ReturnToPinnedUrl`.
  - Zen shows nothing at all for essentials: its `onLocationChange` skips `zen-essential` tabs.
- "Use current page as home" (`UseCurrentUrlAsPinnedUrl`) applies to all windows.
- "Edit home page…" opens a small URL editor, like Zen's "Edit Essential URL" (1.21.4b).
- **Startup:** Essentials come back hibernated at their home URL, except the window's selected tab,
  which restores its page. Zen restores the cached page by default
  (`restore-pinned-tabs-to-pinned-url: false`); Helium's rule is simpler and matches close.

### Context menu

Right-clicking an Essential shows this menu. "Pin" and "Unpin" never appear for Essentials, and the
normal tab menu gets "Add to Essentials", with "n / 12" from 10 on and disabled at 12.

| Item | Command | When |
| --- | --- | --- |
| Open in new tab | new: opens the current URL as a normal tab | always |
| — | | |
| Back to home page | Helium `CommandReturnToPinnedUrl` | enabled when away from home |
| Use current page as home | Helium `CommandUseCurrentUrlAsPinnedUrl` | enabled when away from home |
| Edit home page… | new | always |
| — | | |
| Reload, Duplicate, Mute site | Chromium | as for tabs |
| Unload (Ctrl+W) / Load in background | new; Helium's hibernation path | by state |
| — | | |
| Remove from Essentials | Chromium unpin | always; danger colour |

**Removing.** The loaded copy in this window becomes a normal tab at the top of the current space.
Hibernated copies close, which is Helium's unpin (`helium_pins_service.h`). If nothing stays open
(the Essential was hibernated everywhere), a toast "Removed X from Essentials · Undo" keeps the
home URL for 5 s.

### Drag and drop

| Drag | Drop on | Result |
| --- | --- | --- |
| An Essential | the grid | Reorders; the order is profile-wide, so other windows follow (Helium `sync-drags.patch`). |
| A tab, pinned row or tree row | the grid | Becomes an Essential at the slot: Helium's drag-to-pin. A whole tree branch is not allowed, only the dragged tab; its children are promoted. |
| A link, bookmark or address-field chip | the grid | A new Essential at the slot, loaded in the background. |
| An Essential | the tab tree | Becomes a normal tab there. |
| An Essential | a space's pinned rows (with workspaces) | Becomes a pin of that space. |
| An Essential | outside the window | Helium's rule: in a new window it becomes a normal tab. |
| Anything | a full grid | Refused: red outline, no slot. |

The slot's insertion index is reading order: a pointer below a row's midline goes to the next row,
and past a tile's horizontal centre goes after it. This is Helium's `GetLinkDropIndex` with its
"past the end of its row" fix.

### Keyboard

- **Ctrl+1…8 and Ctrl+9.** Chromium numbers tabs in strip order, and pinned tabs come first, so
  Essentials come first, as in Zen
  ([shortcuts docs](https://github.com/zen-browser/docs/blob/main/content/docs/user-manual/shortcuts.mdx))
  and Arc. Activating a hibernated one loads it.
- **Ctrl+Tab and Ctrl+PgDn/PgUp** skip hibernated Essentials. Cycling should not wake apps; this
  extends Helium's "never load a hibernated pin to replace a tab" rule. Loaded Essentials are
  included. Zen has the opt-in "Skip Essentials" setting for this.
- **Focus.** F6 reaches the sidebar. Arrow keys move inside the grid: left and right wrap across
  rows, up and down move by a column. Enter or Space activates, and the Menu key opens the menu.
  Tiles are a roving-tabindex grid with an accessible name "Title — host, hibernated/playing/…" and
  the role of tabs.
- **Unbound commands**, assignable through Helium's custom keyboard shortcuts: "Add to / Remove from
  Essentials" for the current tab, "Back to home page", "Unload tab". Neither Zen nor Arc binds
  these by default ([Zen PR 14787](https://github.com/zen-browser/desktop/pull/14787) was closed).

## Workspaces, windows, profiles, containers

- **Workspaces.** The same Essentials in every workspace. Argon's workspaces filter one tab strip
  and exempt pinned tabs, so this comes for free.
  - Switching workspace while an Essential is active activates that space's last active tab, as Zen
    and Arc do. If the space has no tabs, the Essential stays active instead of opening a New Tab.
  - Per-workspace Essentials are rejected. Zen's maintainers answer requests for them with "use
    pinned tabs" ([discussion 8389](https://github.com/zen-browser/desktop/discussions/8389)),
    and zelium's space pins will be exactly that.
- **Containers.** An Essential keeps the container it was created in (Helium reopens pins in their
  container) and shows in every space whatever the space's container is.
  - Zen's per-container sets (`zen.workspaces.separate-essentials`, default on) are not adopted.
  - They multiply states, and Zen's own users trip over them: spaces with the same container
    unexpectedly share a set ([issue 13526](https://github.com/zen-browser/desktop/issues/13526)),
    and "Add to Essentials" is greyed out for a tab from another container, which reads as a bug
    ([issue 15885](https://github.com/zen-browser/desktop/issues/15885)).
  - Revisit only if containers become a first-class part of workspaces.
- **Profiles.** Per profile: the pin list is in profile prefs. Arc does the same, with Favorites
  listed as profile contents. Incognito and guest windows start with an empty in-memory list, and
  their grid takes no space until something is added.
- **Windows.** v1 keeps Helium's copies: each window has its own tab per Essential, hibernated
  until used there.
  - The cost: an Essential used in two windows runs twice. An Arc user reports double audio from
    exactly that ([reddit](https://www.reddit.com/r/ArcBrowser/comments/1cq2zbn/)).
  - Zen since 1.18b and Arc's tab handoff keep a single instance and move it between windows. Zen
    shows a dimmed preview in the other window
    ([window-sync docs](https://github.com/zen-browser/docs/blob/main/content/docs/user-manual/window-sync.mdx)).
  - v2, cheaper than swapping WebContents between windows: when a copy is activated in one window,
    copies of the same Essential that are loaded but not visible in other windows are hibernated
    with `ScheduleHibernation`. A copy visible in two windows at once stays loaded in both.
- **Device sync.** Out of scope: Helium has none, and Arc doesn't sync Favorites either.

## Splits and other edge cases

- **Split Essentials.** Helium syncs pinned splits (`sync-splits.patch`). Such a tile shows both
  favicons at 16 DIP side by side, with one shared fill, and the hover card lists both pages. Zen
  doesn't support splits in essentials
  ([discussion 10823](https://github.com/zen-browser/desktop/discussions/10823)).
- **Opening a site that already is an Essential**, by typing its home URL or following a link to it:
  the omnibox's "Switch to tab" suggestion already lists pinned tabs. Make it list hibernated
  Essentials too, labelled "Switch to Essential". Zen users ask for this
  ([discussion 13543](https://github.com/zen-browser/desktop/discussions/13543)).
- **Accidental drags.** These are a Zen complaint
  ([discussion 9982](https://github.com/zen-browser/desktop/discussions/9982)). The 5 DIP threshold
  and an Undo toast for removal cover most of it; a "Lock Essentials" option can come later.
- **Rich previews** (unread list, next meeting), which Zen users want
  ([discussion 8556](https://github.com/zen-browser/desktop/discussions/8556)) and Arc had for a few
  sites, are out of scope.

## Tile designs compared

The mockup has four variants; each shows every state in light and dark, on the frosted material.

| Variant | Look | Verdict |
| --- | --- | --- |
| A · Zen soft | translucent squares; the active one is a light card with a halo from its favicon; hibernated icons at 50%; unread dot under the icon | familiar, but loaded and hibernated look alike; the halo needs favicon colour extraction and a blur, and turns muddy for monochrome favicons |
| B · Arc tint | loaded tiles tinted by their favicon colour, hibernated ones grey | the loaded state reads well, but twelve hues fight the page and the space colour, and monochrome favicons look hibernated |
| C · Pills | 32 DIP pills, 4–6 per row | half the height for 12, but small targets, cramped badges and a toolbar feel |
| **D · Lumen** | hibernated = outlined well, loaded = frosted plate, active = card; dot top-right, equaliser under the icon | **recommended** |

**Why Lumen:**

1. It maps one to one onto Helium's hibernate-on-close.
2. Its three luminance steps read on glass and solid, light and dark, and without colour vision.
3. Neutral tiles let favicons, the page and the space colour lead.
4. The active tile is the same card as the active tab row, so the sidebar has one selection
   language.
5. In Views it is a rounded-rect fill and a 1 DIP stroke per state: no colour extraction, no blur.

Its cost: it is a new look rather than Zen's, and the hairline of the empty well needs tuning per
material (glass, solid, and the cheap laptop glass mode).

## Implementation notes

- **Grid.** `PinnedTabContainerView`'s vertical layout:
  - tile height 44, gap 8, widths from the formula above;
  - remove the container outline that `pins-ui.patch` adds, since Lumen tiles carry their own
    edges;
  - keep `GetLinkDropIndex`;
  - give the drag layout a slot cell.
- **Tile painting.** In `TabView` for pinned tabs in the uncollapsed vertical strip:
  - background by state;
  - `TabIcon` at 20 DIP;
  - the attention dot moved to the top-right corner;
  - the alert indicator replaced by the under-icon glyph, animated with a `gfx::LinearAnimation`,
    static when `gfx::Animation::ShouldRenderRichAnimation()` is false.
- **Colours.** New color IDs in a zelium mixer: well hairline, plate, plate hover, card, attention,
  drop slot. Each has a glass and a solid value, so the cheap glass mode can raise the alphas.
- **Accessibility.** Each tile's accessible name includes its state; the grid has the grid role
  with row and column counts.

## M2 as built

M2 is the behaviour of Essentials, without the grid and tile views. The code is in
`chromium/chrome/browser/ui/essentials/` and `chromium/chrome/browser/ui/views/essentials/`. The
hooks into Chromium and Helium files are in `patches/zelium/essentials.patch` (the
`essentials-behaviour` patch until 2026-12-14).

### Files

| File | Contents |
| --- | --- |
| `ui/essentials/essentials_constants.h` | `zelium::kMaxEssentials` (12). Unchanged from M1. |
| `ui/essentials/essentials_util.{h,cc}` | The limit (`CountEssentialTiles`, `CountNewEssentialTiles`, `CanAddEssential`, `WouldExceedEssentialsLimit`, `WouldPinExceedEssentialsLimit`), Ctrl+Tab (`SkipsInTabCycle`, `EraseSkippedTabs`), duplicates (`ShouldDuplicateAsPinned`, `DuplicateEssentialSplit`), the home URL (`IsHomeUrl`, `SetEssentialHomeUrl`, `ScheduleHomeStateUpdate`) and the new menu commands. |
| `ui/essentials/essentials_menu.{h,cc}` | The Essentials context menu, the "Add to Essentials" item of the normal menu, the three new command ids (3101–3103) and the "Edit home page…" dialog. |
| `ui/essentials/essentials_unittest.cc` | Unit tests, in `//chrome/browser/ui/tabs:unit_tests`. |
| `ui/views/essentials/essential_home_icon_view.{h,cc}` | The home button in the location bar, an `IconLabelBubbleView` like the page action icons. |
| `chrome/app/zelium_strings.grdp` | All new strings, the messages of zelium's own `zelium_strings.grd` (see "Keeping rebuilds small" in the README). |

All paths under `ui/` are relative to `chromium/chrome/browser/`. GN: the headers are in
`//chrome/browser/ui/tabs:tabs` (`essentials_util.h`, `essentials_constants.h`) and `:tab_menu`
(`essentials_menu.h`); the sources are in `:impl` and `:tab_menu_impl`. The home button is in
`//chrome/browser/ui/views/location_bar:impl`. Code that needs the limit, like the grid, depends on
`//chrome/browser/ui/tabs` and includes `essentials_constants.h` and `essentials_util.h`.

### Hooks

| File | Lines (+/−) | Hook |
| --- | --- | --- |
| `chrome/app/generated_resources.grd` | 5/5 | "Back to home page", "Use current page as home" (also title case); the shortcut name "Add to or remove from Essentials". |
| `chrome/app/settings_strings.grdp` | 2/2 | Helium's "Keep pinned tabs" setting is now "Keep Essentials across windows and sessions". |
| `chrome/browser/ui/browser_commands.cc` | 9/1 | `DuplicateTabAt` duplicates an Essential as a normal tab; `DuplicateSplit` hands splits of Essentials to `DuplicateEssentialSplit`. |
| `chrome/browser/ui/tabs/BUILD.gn` | 8/0 | Sources and the unit test. |
| `chrome/browser/ui/tabs/helium_pins_service.{h,cc}` | 11/0 | `pins()`; `AddPin` and `Reconcile` refuse pins beyond the limit. |
| `chrome/browser/ui/tabs/helium_pins_tab_controller.cc` | 4/0 | Changes of the pin or its URL update the home button. |
| `chrome/browser/ui/tabs/helium_pins_util.cc` | 4/2 | "Away from home" ignores fragment-only changes. |
| `chrome/browser/ui/tabs/tab_menu_model.{h,cc}` | 18/1 | Builds the Essentials menu; relabels the pin item; enables and runs the new commands; colours "Remove from Essentials". |
| `chrome/browser/ui/tabs/tab_strip_model.cc` | 6/1 | The pin command refuses tabs beyond the limit; Ctrl+Tab and MRU cycling skip hibernated Essentials. |
| `chrome/browser/ui/views/location_bar/BUILD.gn` | 4/0 | The home button's sources and deps. |
| `chrome/browser/ui/views/location_bar/location_bar_view.cc` | 7/0 | Installs, lays out and updates the home button. |

### How the limit holds

Every path that makes an Essential goes through `HeliumPinsService`, so the service is where the
limit is enforced: `AddPin` refuses a tab that doesn't fit and schedules a `Reconcile`, which
unpins it again. The service does not unpin inside the observer call that pinned the tab. The UI
paths also check before they act, so the user never sees the tab flicker:

- the context menu disables "Add to Essentials";
- the pin command and its shortcut do nothing;
- a drag over a full grid goes to the tab list.

A split counts as one tile, and the partner of an Essential in a split joins its tile. Over the
limit, for example after a restore, nothing is dropped: Essentials already in the list are never
refused. Only new ones are.

### Decisions against the spec or beyond it

- **No hidden pref.** The limit is the constant `kMaxEssentials`, not `zelium.essentials.max`. A
  pref would need a registration and a migration for no user-visible gain. Making it a pref later
  only touches `CanAddEssentialTiles`.
- **Fragments.** Fragment-only changes count as home, as specified, unless the home URL itself has
  a fragment. Then only an exact match is home, because apps that route by fragment
  (`app/#/board`) keep their page in it.
- **Edit home page** saves the URL and does not navigate. Copies that are away from home show the
  home button. An invalid URL keeps the dialog open without a message.
- **The home button** is the last decoration in the field, after the page actions. It is hidden
  while the user edits the URL.
- **Open in new tab** opens the current page, or the home URL for a hibernated Essential that
  would return home on activation.
- **Unload** is Chromium's close command under another label, so it takes Helium's hibernation
  path and keeps Ctrl+W.
- **IDS_ZELIUM_ESSENTIALS_FULL** takes the count and the maximum as `$1` and `$2`:
  `l10n_util::GetStringFUTF16(IDS_ZELIUM_ESSENTIALS_FULL, count, max)`.

### Known gaps

- The "Removed X from Essentials · Undo" toast.
- Dimming the URL after `host + home path` in the address field, and "Switch to Essential" in the
  omnibox.
- Commands for "Back to home page" and "Unload tab", for custom shortcuts.
- Workspaces: pins of a space.
- Hibernating the copies in other windows (v2).
- No toast or other feedback when the pin shortcut is refused.
- A mixed selection dragged over a full grid goes to the tab list, even if part of it would fit.
- Drags into the grid are refused by the tiles patch (`zelium::AcceptEssentialsDrag` in
  `essentials_grid.cc`, which also draws the red outline); it counts tiles with
  `WouldExceedEssentialsLimit`, so the drag, the menu and the service share one rule.
- Pins that bypass the UI checks, from the extension API or a link dropped on the grid, are pinned
  and then unpinned by `Reconcile`, which shows as a short flicker.
- No title-case strings for macOS menus.
- No unit test covers the service's refusal: unit tests have no `HeliumPinsService`. It needs a
  browser test.

## Sources

**Zen**

- Source at `902bc2f`:
  [`ZenPinnedTabManager.mjs`](https://github.com/zen-browser/desktop/blob/902bc2ff351c4d462caed0cf087385471405d15a/src/zen/tabs/ZenPinnedTabManager.mjs),
  [`vertical-tabs.css`](https://github.com/zen-browser/desktop/blob/902bc2ff351c4d462caed0cf087385471405d15a/src/zen/tabs/zen-tabs/vertical-tabs.css),
  [`ZenSpaceManager.mjs`](https://github.com/zen-browser/desktop/blob/902bc2ff351c4d462caed0cf087385471405d15a/src/zen/spaces/ZenSpaceManager.mjs),
  [`ZenWindowSync.sys.mjs`](https://github.com/zen-browser/desktop/blob/902bc2ff351c4d462caed0cf087385471405d15a/src/zen/sessionstore/ZenWindowSync.sys.mjs),
  [`prefs/zen/`](https://github.com/zen-browser/desktop/tree/902bc2ff351c4d462caed0cf087385471405d15a/prefs/zen).
- Docs: [glance](https://github.com/zen-browser/docs/blob/main/content/docs/user-manual/glance.mdx),
  [shortcuts](https://github.com/zen-browser/docs/blob/main/content/docs/user-manual/shortcuts.mdx),
  [window sync](https://github.com/zen-browser/docs/blob/main/content/docs/user-manual/window-sync.mdx).
- Release notes: <https://zen-browser.app/release-notes>. Issues, PRs and discussions are linked
  inline.

**Arc**, Help Centre articles under `resources.arc.net/hc/en-us/articles/`, read via archive.org:

- [Favorites](https://web.archive.org/web/2025/https://resources.arc.net/hc/en-us/articles/19230755904151)
- [Pinned tabs](https://web.archive.org/web/2025/https://resources.arc.net/hc/en-us/articles/19231060187159)
- [Reverting pinned tabs](https://web.archive.org/web/2025/https://resources.arc.net/hc/en-us/articles/25541939922199)
- [Peek](https://web.archive.org/web/2025/https://resources.arc.net/hc/en-us/articles/19335302900887)
- [Profiles](https://web.archive.org/web/2025/https://resources.arc.net/hc/en-us/articles/19227964556183)
- [Keyboard shortcuts](https://web.archive.org/web/2025/https://resources.arc.net/hc/en-us/articles/20595231349911)
- [Multiple windows](https://web.archive.org/web/2025/https://resources.arc.net/hc/en-us/articles/25590417429783)
- Release notes: [macOS 2023](https://web.archive.org/web/2025/https://resources.arc.net/hc/en-us/articles/20498377604887),
  [Windows](https://web.archive.org/web/2025/https://resources.arc.net/hc/en-us/articles/22513842649623)

Arc facts that are only user reports are marked as such inline. Arc's exact column formula and tile
size were not found in any Arc source.

**Helium**: `helium-linux/helium-chromium/patches/helium/core/pins/*`, `patches/helium/ui/pins-ui.patch`,
`chromium/chrome/browser/ui/tabs/helium_pins_*`.

**Chromium**: `chrome/browser/ui/views/tabs/tab/tab_icon.h`, for the attention types
`kBlockedWebContents` and `kTabWantsAttentionStatus` and the discard indicator.
