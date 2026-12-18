# Defaults

zelium ships with the settings its user runs. A fresh profile starts with them; a profile that
already has a setting keeps it. The patch is `patches/zelium/defaults.patch`: for prefs it only
changes the values they are registered with. Since 2026-12-14 it also carries what were the
patches `settings-shortcut` and `compact-mode`. The design of the WebUI pages is its own patch,
`webui-design`, right after it ([`webui-design.md`](webui-design.md)).

| Setting | Pref | Helium | zelium |
| --- | --- | --- | --- |
| Layout | `helium.browser.layout` | Classic | Vertical |
| Auto expand tabs on hover | `vertical_tabs.expand_on_hover` | off | on |
| Centered address bar | `helium.browser.centered_location_bar` | off | on |
| Minimal URL in the address bar | `helium.browser.minimal_location_bar` | off | on |
| Show a rounded frame around web contents | `helium.browser.rounded_frame` | on | off |
| Show the zoom indicator in the address bar | `helium.browser.show_zoom_indicator` | on | off |
| Open new tabs next to the active tab | `helium.browser.new_tab_next_to_active` | off | on |
| Cycle tabs in recently used order | `helium.browser.mru_tab_cycling` | off | on, see tab-cycling.md |
| On startup | `session.restore_on_startup` | open the new tab page | continue where you left off |
| Window corner radius | `zelium.window_corner_radius` | (zelium's own) | 20 px, see window-corners.md |
| Corner shape | `zelium.corner_style` | (zelium's own) | Squircle, see squircles.md |
| Raised tabs | `zelium.tab_depth` | (zelium's own) | on, see tab-rows.md |
| Frosted glass | `zelium.glass_enabled` | (zelium's own) | on, see glass.md |
| Window background | `zelium.glass_window` | (zelium's own) | on, whatever Frosted glass is, see glass.md |
| Desktop blur (Window background) | `zelium.glass_window_blur` | (zelium's own) | Blurred (0); Transparent (1) skips the request. On KDE the blur region follows the visible frame, see glass.md |
| Window opacity (under Window background) | `zelium.glass_window_opacity` | (zelium's own) | 85% tint, see glass.md |

zelium's own "Window controls" (`zelium.window_controls`) is on, as the user has it.

Unchanged, and already what the user has: vertical tabs on the left
(`helium.browser.vertical_right_aligned`), loading progress in the address bar
(`helium.browser.show_progress_bar`), compact mode off (`zelium.sidebar_hidden`, see
[`frameless.md`](frameless.md)), and the
system title bar and borders as the platform chooses, which is off on Wayland
(`browser.custom_chrome_frame`, inverted).

The user asked for these on 2026-12-10, but for the layout: zelium is built around the vertical
one, and Helium's default was Classic.

The system title bar was on in the user's settings and in this list at first; the user took it
out the same day. With it the frame has no window buttons of its own, so neither the window
buttons in the strip nor the bar that opens above the page show (`docs/compact-layout.md`).

Tab cycling in recently used order (`helium.browser.mru_tab_cycling`) is on since 2026-12-16, when
the user asked for it with the preview of [tab-cycling.md](tab-cycling.md).

Raised tabs (`zelium.tab_depth`) were off by default until the user asked for them on 2026-12-12.
Its default lives in `zelium::RegisterTabStripPrefs()`, with zelium's other prefs.

## Ctrl+,

Ctrl+, opens settings on Linux and Windows, as Cmd+, does on the Mac. Chromium has no key for it
there. `patches/zelium/defaults.patch` (the `settings-shortcut` patch until 2026-12-14) adds the key
to `kNonChromeOSAcceleratorMap` in `accelerator_table.cc`. Helium builds the defaults of its
keyboard shortcuts page from that table, so the page lists Ctrl+, under Settings, and the user can
change or remove it there. The user asked for it on 2026-12-12.
