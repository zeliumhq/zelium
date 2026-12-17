// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_CORNER_STYLE_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_CORNER_STYLE_H_

class BrowserView;

// zelium: the shape of the corners zelium paints, squircles or Chromium's
// circular ones, as the pref kCornerStylePref (corner_style_prefs.h) says.
// views::SquircleRect (ui/views/zelium_squircle.h) draws every such corner
// in the style in force, and the WebUI pages take it from colors.css
// (chrome/browser/ui/webui/zelium_corner_style_css.h). See docs/squircles.md.
namespace zelium {

// Takes the corner style from the prefs of `browser_view`'s profile, now and
// whenever it changes, and has the window repaint with it: its views, the
// clips of its tabs and Essentials tiles (TabView::OnThemeChanged()), and
// the WebUI pages in its tabs, which load colors.css again when the window's
// theme changes. Once per BrowserView, before its tab strip is made. The style
// in force is one for the whole browser, as the tab row style is: a window of
// another profile takes a new one the next time it paints, and its pages the
// next time they load colors.css.
void WatchCornerStyle(BrowserView& browser_view);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_CORNER_STYLE_H_
