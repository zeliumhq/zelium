// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/top_bar_over_page.h"

#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/top_container_view.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_hide.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

namespace zelium {

bool IsTopBarOverPage(const BrowserView* browser_view) {
  if (!IsTopBarHidden(browser_view)) {
    return false;
  }
  const views::View* const toolbar = browser_view->toolbar();
  return toolbar && views::IsViewClass<TopContainerView>(toolbar->parent());
}

}  // namespace zelium
