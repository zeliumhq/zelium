// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_MULTI_CONTENTS_VIEW_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_MULTI_CONTENTS_VIEW_HOOKS_H_

#include "chrome/browser/ui/views/frame/zelium/hooks/common_hooks.h"
#include "ui/gfx/geometry/insets.h"

class BrowserView;
class MultiContentsView;

namespace views {
struct ProposedLayout;
class View;
}  // namespace views

// zelium: what multi_contents_view.cc calls of zelium's code, besides
// common_hooks.h, which this includes and which says why. Each declaration is
// a copy of one in the header named above it, which has its documentation.
namespace zelium {

// fullscreen.h
bool DropsRoundedFrameInFullscreen(BrowserView& browser_view);

// sidebar_surface.h
int GetPageCardInset();
gfx::Insets GetPageCardInsets(const BrowserView* browser_view,
                              const gfx::Insets& insets);
gfx::Insets GetSplitPaneInsets(const BrowserView* browser_view,
                               const gfx::Insets& insets,
                               bool top_chrome_attached);
gfx::Insets GetPageInsetsBesideStrip(const MultiContentsView& contents);
void RepaintPageShadowsForLayout(const BrowserView* browser_view,
                                 const MultiContentsView& contents,
                                 views::View* background,
                                 const views::ProposedLayout& layout);

// sidebar_hide.h
bool IsTopBarHidden(const BrowserView* browser_view);

// sidebar_toolbar.h
bool IsNothingAbovePage(BrowserView& browser_view);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_MULTI_CONTENTS_VIEW_HOOKS_H_
