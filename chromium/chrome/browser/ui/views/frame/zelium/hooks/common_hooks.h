// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_COMMON_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_COMMON_HOOKS_H_

#include "chrome/browser/ui/tabs/tab_enums.h"

class BrowserView;
class BrowserWindowInterface;
class LocationBarView;
class VerticalTabStripRegionView;

namespace views {
class View;
}  // namespace views

// zelium: Chromium's files don't include the headers of zelium's features,
// which change with nearly every change of a feature. browser_view.cc took
// 40 s to compile, and a header it included was included by eight more of
// the heaviest files of //chrome/browser/ui as well, so a new declaration or
// constant in it cost a minute of building for files that didn't use it.
//
// Instead each such file includes hooks/<its name>_hooks.h, with copies of
// the declarations of what it calls, and this file, with what several of
// them call. The feature's header stays the place of the declaration's
// documentation, and its .cc defines it; a copy that no longer matches fails
// to link. A Chromium file that calls something new gets the declaration
// copied into its hooks header, which changes together with the file. A
// constant becomes a function (kPageCardInset: GetPageCardInset()), and a
// type that a Chromium file needs gets a header of its own.
namespace zelium {

// sidebar_toolbar.h
bool IsToolbarInSidebar(const views::View* toolbar);
bool IsToolbarInSidebar(const BrowserView* browser_view);
void UpdateSidebarToolbar(BrowserView& browser_view,
                          VerticalTabStripRegionView* region);

// sidebar_surface.h
bool UsesSidebarSurface(const BrowserView* browser_view);
bool UsesSidebarSurface(const views::View& view);

// powerbar.h
bool IsInPowerbar(const LocationBarView& location_bar);
void NewTabFromUser(BrowserWindowInterface* browser, NewTabTypes context);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_COMMON_HOOKS_H_
