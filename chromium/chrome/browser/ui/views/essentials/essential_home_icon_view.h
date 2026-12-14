// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_ESSENTIALS_ESSENTIAL_HOME_ICON_VIEW_H_
#define CHROME_BROWSER_UI_VIEWS_ESSENTIALS_ESSENTIAL_HOME_ICON_VIEW_H_

#include "chrome/browser/ui/views/location_bar/icon_label_bubble_view.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/base/metadata/metadata_header_macros.h"

class LocationBarView;

namespace content {
class WebContents;
}  // namespace content

namespace views {
class View;
}  // namespace views

namespace zelium {

// The button at the end of the location bar that takes an Essential that left
// its home URL back there. See docs/essentials-behaviour.md, "Home URL and
// navigating away".
class EssentialHomeIconView : public IconLabelBubbleView {
  METADATA_HEADER(EssentialHomeIconView, IconLabelBubbleView)

 public:
  // Adds the button to location_bar, hidden until Update() shows it.
  static void Install(LocationBarView& location_bar);

  // Returns the button of location_bar, if it has one.
  static EssentialHomeIconView* Get(views::View& location_bar);

  // Shows the button of location_bar for its tab, see UpdateForTab().
  static void Update(LocationBarView& location_bar);

  EssentialHomeIconView(const gfx::FontList& font_list,
                        IconLabelBubbleView::Delegate* delegate);
  EssentialHomeIconView(const EssentialHomeIconView&) = delete;
  EssentialHomeIconView& operator=(const EssentialHomeIconView&) = delete;
  ~EssentialHomeIconView() override;

  // Shows the button while contents is the page of an Essential that can go
  // back to its home URL and the user isn't editing the URL.
  void UpdateForTab(content::WebContents* contents, bool editing);

  // IconLabelBubbleView:
  bool ShouldShowLabel() const override;

 protected:
  // IconLabelBubbleView:
  bool ShouldShowSeparator() const override;
  bool ShowBubble(const ui::Event& event) override;
  bool IsTriggerableEvent(const ui::Event& event) override;
  void OnThemeChanged() override;
  void OnTouchUiChanged() override;
  void UpdateBorder() override;

 private:
  void UpdateIconImage();

  // The Essential that the button takes home.
  tabs::TabHandle tab_;
};

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_ESSENTIALS_ESSENTIAL_HOME_ICON_VIEW_H_
