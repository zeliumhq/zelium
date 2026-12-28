# Empty tab

Patch `workspaces` (the `empty-tab` patch until 2026-12-14), code in
`chrome/browser/ui/tabs/workspaces/empty_tab.{h,cc}`.

A window with no loaded tab to show shows a blank page, as Zen does, and zelium never opens a New
Tab page by itself, at startup included. It works this way since 2026-12-12.

Zen keeps a hidden `about:blank` tab per window (`_emptyTab` in `ZenSpaceManager.mjs` at
`8236fd1`) and selects it whenever a space has nothing to show. A Chromium window always has an
active tab and closes with its last one, so zelium does the same: the empty tab is a real tab of
the strip.

## The tab

- A WebContents that never navigates, marked with `EmptyTabMarker`. No strip shows it: its row is
  hidden in the vertical and the horizontal layout (`IsTabTreeRowHidden()`). It belongs to no
  workspace and stays last in the strip, and tab cycling, Alt+number and the choice of the tab
  after a close skip it (`IsHiddenByWorkspace()`).
- It exists only while it shows. Once another tab becomes active the window's workspaces close it.
- The strip checks every row on each layout. A count of live markers lets it skip looking up
  the contents when no window has an empty tab. As long as any marker exists, even on detached
  contents, the strip checks the individual tab as usual.
- Its blank document takes the theme's page colour (`kColorWebContentsBackground`), not white,
  and the address field shows its placeholder instead of `about:blank`.
- Shortcuts work while it has the keyboard focus, which took two changes, both keyed to a page
  without a renderer rather than to the empty tab alone. Without them every shortcut stopped
  working on the empty tab until a click into the sidebar or the address field.
  - A focused WebView skips the window's shortcuts and leaves the keys to the page, whose renderer
    hands back what it does not use (`WebView::SkipDefaultKeyEventProcessing()`). With no
    renderer nothing came back, so the WebView now lets the shortcuts run when its page has none.
    This was the case after a click on the blank page, at startup included.
  - `BrowserView::OnActiveTabChanged()` clears the focus and then asks the new tab to take it,
    which only a renderer can. The window was left with no focused view, and
    `FocusManagerEventHandler` passes no key to the shortcuts then. The WebView that shows such a
    page now takes the focus itself (`ChromeWebContentsViewFocusHelper::Focus()`). This was the
    case after every switch to the empty tab in an active window, Ctrl+W on the last tab included.
- What would load in it, a typed URL or a bookmark, opens in a new tab instead
  (`NormalizeDisposition()` in `browser_navigator.cc`), which the workspace shown gets.
- Normal windows of a regular profile only. Incognito, guest, app and popup windows open a New
  Tab page and close with their last tab, as in Chromium and as Zen's private windows do.

## When it shows

| Where | Before | Now |
| --- | --- | --- |
| Startup with nothing to restore, or a New Tab page as the startup page | New Tab page | empty tab; persistent pins stay unloaded |
| Restart of a window that showed the empty tab | its last tab loaded | empty tab, its tabs restored unloaded |
| Ctrl+N | New Tab page | empty tab |
| Closing the active tab with no loaded tab of the workspace left | another workspace's tab, a New Tab page, or the window closed | empty tab, the window stays |
| Closing or hibernating the active Essential with nothing loaded left | New Tab page or the window closed | empty tab |
| Showing a workspace with nothing to show | New Tab page | empty tab, unless an Essential shows |
| Creating a workspace | New Tab page | empty tab |
| Closing every tab of a tab group | New Tab page | empty tab |

Ctrl+W while the empty tab shows closes the window, as `zen.tabs.close-window-with-empty` does.

The window extra data `zelium.empty_tab` says whether a window showed its empty tab, so a restart
brings it back (`TakeRestoredEmptyTab()` in `RestoreTabsToBrowser()`). The tab itself has no
navigation entry and never reaches the session file. The one Helium line the patch changes,
`restoring_into_empty_browser` in `session_restore.cc`, is listed in `patches/helium-removals`.

## Left as they were

- Zen opens its command bar over the empty tab at startup (`zen.urlbar.open-on-startup`). zelium
  shows the blank page alone.
- A tab closed by a page or an extension, not the user, still lets Chromium pick the next tab. The
  workspaces then show the empty tab once Chromium picked a tab of another workspace.
- Collapsing a tab group with nothing outside it and closing a tab into a saved group with no other
  tab still open a New Tab page.
- `--close-window-with-last-tab=never` keeps its New Tab page in the paths it covers.

## Verified

On Debian with Xfce, 1440×900, 2026-12-12: a fresh profile starts on the empty tab with
the placeholder in the address field; a typed URL opens a tab and the empty tab goes ("Close other
tabs" disabled); Ctrl+W on the last tab brings it back with the window open; creating a workspace
and switching to it show it; Ctrl+W on the active pinned tab and on the active Essential unload
them and show it; a restart restores it with the pinned tab unloaded; Ctrl+N opens a window with
it.

Ctrl+W on the empty tab closes its window.

On a headless screen, 2026-12-13: Ctrl+H opens History from the empty tab at
startup after a click on the blank page, and again after Ctrl+W on a focused page brought the empty
tab back. The build before the fix ignored Ctrl+H in the second case and opened History once the
address field had been clicked.
