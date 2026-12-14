# History in the toolbar

Patch `sidebar-toolbar` (the `toolbar-history` patch until 2026-12-14).

"Customize Chromium" → "Toolbar" offers a History button under "Tools and actions". It opens the
history page (`chrome://history`), as the app menu's History item and Ctrl+H do.

Upstream has no such button: what it offers there is the side panel of history clusters
(`kActionSidePanelShowHistoryCluster`), whose action exists only where that side panel does, and
Helium has none. The action of the history page, `kActionShowHistory`, exists in every window but
could not be pinned.

- `browser_actions.cc` marks `kActionShowHistory` as pinnable (`actions::kActionItemPinnableKey`).
  That is all a pinned button needs: `PinnedToolbarActionsModel` keeps the action's id in
  `toolbar.pinned_actions`, and `PinnedActionToolbarButton` takes the icon, the name and the click
  from the action.
- `chrome_actions.cc` gives the action a name, `kActionShowHistory`: pinned actions are kept in
  the profile by name, and only the side panel actions and the ones upstream lets pin have one
  (`InitializeActionIdStringMapping()`). Without it `CustomizeToolbarHandler::PinAction()` hits a
  `CHECK` and the browser is gone the moment the switch is flipped.
- The side panel's page knows actions by its own ids, so `customize_toolbar.mojom` gets
  `ActionId.kShowHistory` and `customize_toolbar_handler.cc` maps it both ways and lists it after
  the history clusters' entry. The page's TypeScript doesn't name single ids.

The button is not pinned by default.

## Verified

Under KWin in the VM, with a new profile in compact mode: the entry is in the list after
"Bookmarks"; switching it on puts the button in the strip's foot, between the extensions button
and the button of the open side panel; its tooltip is "History" and a click opens the history
page in a new tab. The first build crashed at the switch, see above.

Not verified: the button in a toolbar at the top of the window, after a restart of the browser,
in an incognito window, the overflow menu of a narrow toolbar.

## Settings, the same way

The user asked for a Settings button as well (2026-12-10). `kActionOptions`, the app menu's
Settings item, gets the same four things: pinnable in `browser_actions.cc`, the name
`kActionOptions` in `chrome_actions.cc`, `ActionId.kOptions` in the mojom, and both mappings and
a place after History in `customize_toolbar_handler.cc`. Verified under KWin in the VM: the
switch pins a gear to the strip's foot, and a click on it opens the settings in a new tab.
