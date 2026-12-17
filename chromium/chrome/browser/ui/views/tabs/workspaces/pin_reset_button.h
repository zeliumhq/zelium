// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_WORKSPACES_PIN_RESET_BUTTON_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_WORKSPACES_PIN_RESET_BUTTON_H_

class TabView;

namespace views {
class Label;
struct ProposedLayout;
class View;
}  // namespace views

namespace zelium {

// Zen's reset button on the row of a tab pinned in its workspace that left its
// home URL, see docs/workspaces.md, "Pinned tabs". It covers the start of the
// row up to a slash after the favicon. Under the pointer it shows the home
// page's favicon and "Back to pinned URL" under the title. A click loads the
// home URL in the tab, and with Ctrl the page the tab showed first goes on in
// a duplicate.

// Adds the button and its caption to `tab_view`, a row of the vertical strip
// whose title is `title`. Called from TabView's constructor before its layout
// manager is set. Both stay hidden until UpdatePinResetButton() shows them.
void InstallPinResetButton(TabView& tab_view, views::Label& title);

// Shows the button of `tab_view` while its tab is pinned in its workspace and
// away from home, and hides it otherwise. Called whenever the tab's data
// changes.
void UpdatePinResetButton(TabView& tab_view);

// Runs UpdatePinResetButton() for every row under `root`, after tabs changed
// their home or their pinned state.
void UpdatePinResetButtons(views::View& root);

// Called by the vertical layout of `tab_view` with its `icon`, `title` and
// `close_button` laid out in `layouts`: lays the button out over the start of
// the row and moves the title after the slash. Under the pointer the favicon
// gives way to the home favicon, a view with the favicon's bounds, and the
// title moves up for the caption. A loaded pinned tab shows Zen's "−", which
// unloads it, where its close button would be.
void LayOutPinResetButton(const TabView& tab_view,
                          const views::View* icon,
                          const views::View* title,
                          const views::View* close_button,
                          views::ProposedLayout& layouts);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_WORKSPACES_PIN_RESET_BUTTON_H_
