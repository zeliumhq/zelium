// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/essentials/essential_home_icon_view.h"

#include <memory>
#include <string>

#include "base/strings/escape.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/ui/essentials/essentials_util.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/tabs/helium_pins_tab_controller.h"
#include "chrome/browser/ui/tabs/helium_pins_util.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/grit/zelium_strings.h"
#include "components/url_formatter/url_formatter.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/base/ui_base_features.h"
#include "ui/events/event.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/ink_drop.h"
#include "ui/views/animation/ink_drop_host.h"
#include "ui/views/border.h"
#include "ui/views/controls/label.h"
#include "ui/views/view_utils.h"
#include "url/gurl.h"

namespace zelium {

namespace {

// Returns url as the tooltip shows it, host and path without the scheme.
std::u16string FormatHomeUrl(const GURL& url) {
  return url_formatter::FormatUrl(
      url,
      url_formatter::kFormatUrlOmitDefaults |
          url_formatter::kFormatUrlOmitHTTPS |
          url_formatter::kFormatUrlOmitTrivialSubdomains,
      base::UnescapeRule::SPACES, /*new_parsed=*/nullptr,
      /*prefix_end=*/nullptr, /*offset_for_adjustment=*/nullptr);
}

}  // namespace

// static
void EssentialHomeIconView::Install(LocationBarView& location_bar) {
  location_bar.AddChildView(
      std::make_unique<EssentialHomeIconView>(gfx::FontList(), &location_bar));
}

// static
EssentialHomeIconView* EssentialHomeIconView::Get(views::View& location_bar) {
  for (views::View* child : location_bar.children()) {
    if (auto* view = views::AsViewClass<EssentialHomeIconView>(child)) {
      return view;
    }
  }

  return nullptr;
}

// static
void EssentialHomeIconView::Update(LocationBarView& location_bar) {
  if (EssentialHomeIconView* const view = Get(location_bar)) {
    view->UpdateForTab(location_bar.GetWebContents(),
                       location_bar.IsEditingOrEmpty());
  }
}

EssentialHomeIconView::EssentialHomeIconView(
    const gfx::FontList& font_list,
    IconLabelBubbleView::Delegate* delegate)
    : IconLabelBubbleView(font_list, delegate) {
  // Set up like the page action icons next to it.
  views::InkDrop::Get(this)->SetMode(views::InkDropHost::InkDropMode::ON);
  SetVisible(false);
  label()->SetVisible(false);
  SetBackgroundVisibility(BackgroundVisibility::kWithLabel);
  UpdateBorder();
}

EssentialHomeIconView::~EssentialHomeIconView() = default;

void EssentialHomeIconView::UpdateForTab(content::WebContents* contents,
                                         bool editing) {
  tabs::TabInterface* const tab =
      contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
  const bool visible = tab && !editing && IsEssential(tab) &&
                       helium_pins::CanReturnToPinnedUrl(tab);
  tab_ = visible ? tab->GetHandle() : tabs::TabHandle();
  if (visible) {
    const std::u16string tooltip = l10n_util::GetStringFUTF16(
        IDS_ZELIUM_ESSENTIAL_HOME_TOOLTIP,
        FormatHomeUrl(
            helium_pins::GetPersistentPinController(tab)->pinned_url()));
    SetTooltipText(tooltip);
    GetViewAccessibility().SetName(tooltip);
  }

  if (visible == GetVisible()) {
    return;
  }

  // The location bar lays out its decorations again once it's done updating.
  SetVisible(visible);
  UpdateIconImage();
}

bool EssentialHomeIconView::ShouldShowLabel() const {
  return false;
}

bool EssentialHomeIconView::ShouldShowSeparator() const {
  return false;
}

bool EssentialHomeIconView::ShowBubble(const ui::Event& event) {
  if (tabs::TabInterface* const tab = tab_.Get()) {
    helium_pins::ReturnToPinnedUrl(tab);
  }

  return true;
}

bool EssentialHomeIconView::IsTriggerableEvent(const ui::Event& event) {
  // IconLabelBubbleView takes clicks of any mouse button.
  if (event.IsMouseEvent() &&
      (GetTriggerableEventFlags() & event.flags()) == 0) {
    return false;
  }

  return IconLabelBubbleView::IsTriggerableEvent(event);
}

void EssentialHomeIconView::OnThemeChanged() {
  IconLabelBubbleView::OnThemeChanged();
  UpdateIconImage();
}

void EssentialHomeIconView::OnTouchUiChanged() {
  IconLabelBubbleView::OnTouchUiChanged();
  UpdateIconImage();
}

void EssentialHomeIconView::UpdateBorder() {
  SetBorder(views::CreateEmptyBorder(
      GetLayoutInsets(LOCATION_BAR_PAGE_ACTION_ICON_PADDING)));
}

void EssentialHomeIconView::UpdateIconImage() {
  // The foreground colour comes from the location bar's theme.
  if (!GetVisible() || !GetColorProvider()) {
    return;
  }

  SetImageModel(ui::ImageModel::FromVectorIcon(
      features::IsRoundedIconsEnabled() ? kHomeIcon
                                        : kNavigateHomeChromeRefreshOldIcon,
      GetForegroundColor(),
      GetLayoutConstant(LayoutConstant::kLocationBarTrailingIconSize)));
}

BEGIN_METADATA(EssentialHomeIconView)
END_METADATA

}  // namespace zelium
