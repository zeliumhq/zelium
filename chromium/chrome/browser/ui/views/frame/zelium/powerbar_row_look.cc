// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// The suggestions' rows in a powerbar card of the default look, Aster's (the
// user, 2026-12-17): a site's row is its icon, the page's title, medium
// weight, and the site's host, dimmed, at the row's far end; the switch to
// an open tab shows in place of the host while the row is hovered or
// selected. See docs/powerbar.md and design/powerbar.html.

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>

#include "base/strings/string_util.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/views/chrome_layout_provider.h"
#include "chrome/browser/ui/views/frame/zelium/powerbar.h"
#include "chrome/browser/ui/views/frame/zelium/powerbar_row_host.h"
#include "chrome/browser/ui/views/omnibox/omnibox_match_cell_view.h"
#include "chrome/browser/ui/views/omnibox/omnibox_text_view.h"
#include "components/omnibox/browser/autocomplete_match.h"
#include "components/omnibox/browser/autocomplete_match_type.h"
#include "ui/base/class_property.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_provider.h"
#include "ui/color/color_provider_key.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/favicon_size.h"
#include "ui/gfx/font.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/render_text.h"
#include "ui/native_theme/native_theme.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/layout_provider.h"
#include "ui/views/style/typography.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_utils.h"
#include "ui/views/zelium_squircle.h"
#include "url/gurl.h"

namespace zelium {

// What StylePowerbarRowButton() changes of a button at a row's end, as
// Chromium had it, to go back to: the corners, which
// OmniboxSuggestionRowButton's constructor sets, and the icon, which its
// OnThemeChanged() sets. The two others need no record, as Chromium never
// changes them: the text style is the one a LabelButton's label starts with,
// style::STYLE_PRIMARY (LabelButtonLabel), and the highlight's shape the
// constructor's, a pill.
struct ChromiumRowButtonLook {
  gfx::RoundedCornersF radii;
  std::optional<ui::ImageModel> image;
};

}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::ChromiumRowButtonLook*)

namespace zelium {

namespace {

// A row's icon is this far from the start of its highlight, and its text,
// the host of a site's row, as far from the end; the title is this far after
// the icon.
constexpr int kRowPadding = 12;
constexpr int kIconGap = 10;
// At least this much between a site's title and its host.
constexpr int kHostGap = 16;
// A chip at a row's end, the switch to an open tab: 22 DIP high with its
// text in this style and Chromium's padding, 3 DIP above and below.
constexpr views::style::TextStyle kButtonTextStyle =
    views::style::STYLE_BODY_4_MEDIUM;
constexpr int kButtonRadius = 6;
// Its fill and border in the dark: white over whatever is under the chip, the
// row (selected or hovered, as it is while a site's chip shows) or the card,
// as the mockup's rgba() has them. A blend over the card's colour alone came
// out as dark as a selected row's own grey, and the chip vanished on it. In
// the light, the card's colour and a border toward black.
constexpr SkAlpha kButtonFillDark = 0x14;    // 8 %
constexpr SkAlpha kButtonStrokeDark = 0x1F;  // 12 %
constexpr float kButtonStrokeLight = 0.17f;

// On a suggestion's OmniboxMatchCellView: a site's row, see
// SetPowerbarRowTexts().
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kSiteRowKey, false)
// On the text of a row's title, its OmniboxMatchCellView::content(), see
// SetPowerbarRowTexts(): a row of a tip, the toolbelt or an answer has none.
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kRowTitleKey, false)
// On a site's OmniboxMatchCellView while the buttons at the row's end show
// in place of the host, see UpdatePowerbarRowEnd().
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kButtonsShownKey, false)
// On a row's OmniboxSuggestionButtonRowView while UpdatePowerbarRowEnd() hides
// it and Chromium has it shown
// (OmniboxSuggestionButtonRowView::UpdateFromModel()).
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kButtonRowHiddenKey, false)
// On a button at a row's end that StylePowerbarRowButton() styles, from its
// first theme change on; and on one it made a chip, what Chromium had.
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kRowButtonKey, false)
DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(ChromiumRowButtonLook, kChromiumLookKey)

bool IsSiteRow(const views::View& cell) {
  return cell.GetProperty(kSiteRowKey) && HasPowerbarRowLook(cell);
}

bool HasUrlStyle(const ACMatchClassifications& classifications) {
  return std::ranges::any_of(classifications, [](const auto& classification) {
    return classification.style & ACMatchClassification::URL;
  });
}

// `text` in one style. The last entry, at the text's end, styles nothing
// (OmniboxTextView::ReapplyStyling() stops there): it keeps these from ever
// being the classifications Chromium sets, which OmniboxTextView compares
// with its own to skip a restyle, so the next text Chromium sets is styled
// anew, out of the card too.
ACMatchClassifications StyleAll(std::u16string_view text, int style) {
  return {ACMatchClassification(0, style),
          ACMatchClassification(text.size(), style)};
}

// `classifications` without the bold of what matches what was typed, which
// the default look doesn't show, and with the entry of StyleAll().
ACMatchClassifications WithoutMatchStyle(
    std::u16string_view text,
    const ACMatchClassifications& classifications) {
  ACMatchClassifications result = classifications;
  for (ACMatchClassification& classification : result) {
    classification.style &= ~ACMatchClassification::MATCH;
  }
  result.emplace_back(text.size(), ACMatchClassification::NONE);
  return result;
}

// Whether `match` goes to a site, of which the row shows the host: not a
// search, a calculation, an answer, a tip or a keyword's mode.
bool IsSiteMatch(const AutocompleteMatch& match) {
  using Type = omnibox::AutocompleteMatchType;
  if (AutocompleteMatch::IsSearchType(match.type) || match.IsIphSuggestion() ||
      match.IsToolbelt()) {
    return false;
  }
  switch (match.type) {
    case Type::kCalculator:
    case Type::kHistoryEmbeddingsAnswer:
    case Type::kHistoryCluster:
    case Type::kPedal:
    case Type::kStarterPack:
    case Type::kFeaturedEnterpriseSearch:
    case Type::kNullResultMessage:
    case Type::kTabGroup:
      return false;
    default:
      break;
  }
  return match.destination_url.is_valid() &&
         (match.destination_url.has_host() ||
          match.destination_url.SchemeIsFile());
}

// Whether `button_row` has a button to show, as Chromium has it shown
// (OmniboxSuggestionButtonRowView::UpdateFromModel()).
bool HasVisibleButton(const views::View& button_row) {
  return std::ranges::any_of(
      button_row.children(),
      [](const views::View* button) { return button->GetVisible(); });
}

// Shows `button_row` again as Chromium had it, if UpdatePowerbarRowEnd() hid
// it.
void RestoreButtonRow(views::View& button_row) {
  if (button_row.GetProperty(kButtonRowHiddenKey)) {
    button_row.ClearProperty(kButtonRowHiddenKey);
    button_row.SetVisible(HasVisibleButton(button_row));
  }
}

// The buttons of `button_row` in the look of where the row is now. A button
// takes it as its theme changes (StylePowerbarRowButton()), but a row may
// change looks without one: a row that leaves the card for a toolbar's
// popup in the same window's theme, or a card that is classic at its next
// opening. Nothing for a button in the look already.
void SyncRowButtons(views::View& button_row) {
  for (views::View* const child : button_row.children()) {
    if (child->GetProperty(kRowButtonKey) &&
        !!child->GetProperty(kChromiumLookKey) != HasPowerbarRowLook(*child)) {
      StylePowerbarRowButton(*views::AsViewClass<views::MdTextButton>(child));
    }
  }
}

}  // namespace

bool HasPowerbarRowLook(const views::View& view) {
  return IsInPowerbarCard(view) && !IsInClassicPowerbarCard(view);
}

void SetPowerbarRowTexts(OmniboxMatchCellView& cell,
                         const AutocompleteMatch& match) {
  OmniboxTextView& content = *cell.content();
  OmniboxTextView& description = *cell.description();
  const bool was_title = content.GetProperty(kRowTitleKey);
  cell.ClearProperty(kButtonsShownKey);
  cell.ClearProperty(kSiteRowKey);
  content.ClearProperty(kRowTitleKey);
  if (!HasPowerbarRowLook(cell) || match.IsIphSuggestion() ||
      match.IsToolbelt() ||
      match.type == omnibox::AutocompleteMatchType::kHistoryEmbeddingsAnswer) {
    // Chromium styled its text just now as the title of the row's last
    // match still (StylePowerbarRowText()): again, as its own.
    if (was_title && HasPowerbarRowLook(cell)) {
      content.ReapplyStyling();
    }
    return;
  }
  // Before the texts are set, which styles them.
  content.SetProperty(kRowTitleKey, true);
  if (!IsSiteMatch(match)) {
    content.SetTextWithStyling(
        match.contents,
        WithoutMatchStyle(match.contents, match.contents_class));
    description.SetTextWithStyling(
        match.description,
        WithoutMatchStyle(match.description, match.description_class));
    return;
  }

  cell.SetProperty(kSiteRowKey, true);
  // The address is the text in the URL style; the other one is the title.
  // The match may have swapped them
  // (GetMatchWithContentsAndDescriptionPossiblySwapped()).
  const bool url_in_contents = HasUrlStyle(match.contents_class);
  const bool url_in_description =
      !url_in_contents && HasUrlStyle(match.description_class);
  const std::u16string& url_text = url_in_contents      ? match.contents
                                   : url_in_description ? match.description
                                                        : base::EmptyString16();
  std::u16string title = url_in_contents ? match.description : match.contents;
  std::u16string host = GetPowerbarRowHost(url_text, match.destination_url);
  if (title.empty()) {
    // A typed address, say: the address is what there is to read, the
    // primary text, and nothing is at the far end.
    if (url_text.empty()) {
      title = std::move(host);
    } else {
      title = url_text;
    }
    host.clear();
  } else if (base::ToLowerASCII(title) == base::ToLowerASCII(host)) {
    host.clear();
  }
  content.SetTextWithStyling(title,
                             StyleAll(title, ACMatchClassification::NONE));
  // Whether the host is seen is Chromium's to say, as for any description
  // (OmniboxResultView::UpdateSecondaryTextVisibility(), right after this):
  // seen on any row but a contextual search's, which is no site's. An empty
  // host takes no room (LayoutPowerbarRow()).
  description.SetTextWithStyling(host,
                                 StyleAll(host, ACMatchClassification::DIM));
}

void LayoutPowerbarRow(OmniboxMatchCellView& cell) {
  if (!IsSiteRow(cell)) {
    return;
  }
  OmniboxTextView& title = *cell.content();
  OmniboxTextView& host = *cell.description();
  // Nothing between them: the far end is the host's alone.
  cell.separator()->SetSize(gfx::Size());

  const int start = title.x();
  const int end = cell.GetContentsBounds().right();
  const int available = std::max(0, end - start);
  const int title_width = title.GetPreferredSize().width();
  const int host_width = host.GetVisible() &&
                                 !cell.GetProperty(kButtonsShownKey) &&
                                 !host.GetText().empty()
                             ? host.GetPreferredSize().width()
                             : 0;
  if (!host_width) {
    title.SetBounds(start, title.y(), std::min(title_width, available),
                    title.height());
    host.SetSize(gfx::Size());
    return;
  }
  // The title gives way first, down to half of the row; then the host does
  // too.
  const int host_room = std::min(
      host_width, std::max(available / 2, available - kHostGap - title_width));
  const int title_room = std::max(0, available - kHostGap - host_room);
  title.SetBounds(start, title.y(), std::min(title_width, title_room),
                  title.height());
  host.SetBounds(end - host_room, title.y(), host_room, title.height());
}

void StylePowerbarRowText(const OmniboxTextView& text_view,
                          gfx::RenderText& render_text) {
  if (!HasPowerbarRowLook(text_view)) {
    return;
  }
  // ReapplyStyling() restyles the text it has as well as a new one: one that
  // is a title no more goes back to the weight Chromium gave it
  // (OmniboxTextView::CreateRenderText(), its font's).
  render_text.SetWeight(text_view.GetProperty(kRowTitleKey)
                            ? gfx::Font::Weight::MEDIUM
                            : render_text.font_list().GetFontWeight());
}

int GetPowerbarRowImageIndent(const views::View& cell, int value) {
  // The icon is in the middle of its bounds, which start at the indent.
  return HasPowerbarRowLook(cell)
             ? kRowPadding - (OmniboxMatchCellView::kImageBoundsWidth -
                              gfx::kFaviconSize) /
                                 2
             : value;
}

int GetPowerbarRowTextIndent(const views::View& cell, int value) {
  // From the cell's inset start (OmniboxMatchCellView::GetInsets()).
  return HasPowerbarRowLook(cell) ? kRowPadding + gfx::kFaviconSize + kIconGap -
                                        OmniboxMatchCellView::kMarginLeft
                                  : value;
}

int GetPowerbarRowEndInset(const views::View& cell, int value) {
  return HasPowerbarRowLook(cell) ? kRowPadding : value;
}

float GetPowerbarRowRadius(const views::View& row, float radius) {
  if (!HasPowerbarRowLook(row)) {
    return radius;
  }
  // Concentric with the card's corner, the rows' side inset of 8 inside it.
  // The card's squircle of 16 reaches 25.6 DIP, so the highlight's reaches
  // 17.6, a radius of 11. The card's circle of 20 in the Round style leaves
  // one of 12.
  return views::SquircleRect::UsesSquircles() ? 11 : 12;
}

void UpdatePowerbarRowEnd(OmniboxMatchCellView& cell,
                          views::View& button_row,
                          const views::View& remove_button,
                          bool active) {
  SyncRowButtons(button_row);
  if (!HasPowerbarRowLook(button_row)) {
    cell.ClearProperty(kButtonsShownKey);
    RestoreButtonRow(button_row);
    button_row.SetProperty(
        views::kMarginsKey,
        gfx::Insets::TLBR(
            0, 0, 0,
            IsInPowerbarCard(button_row) && !remove_button.GetVisible()
                ? remove_button.GetPreferredSize().width() +
                      remove_button.GetProperty(views::kMarginsKey)->width()
                : 0));
    return;
  }

  // Nothing kept for the remove button. The last button ends where the text
  // would, OmniboxSuggestionButtonRowView having this after each.
  const int after_button = ChromeLayoutProvider::Get()->GetDistanceMetric(
      views::DISTANCE_RELATED_BUTTON_HORIZONTAL);
  button_row.SetProperty(
      views::kMarginsKey,
      gfx::Insets::TLBR(0, 0, 0,
                        remove_button.GetVisible()
                            ? 0
                            : std::max(0, kRowPadding - after_button)));
  if (!IsSiteRow(cell)) {
    cell.ClearProperty(kButtonsShownKey);
    RestoreButtonRow(button_row);
    return;
  }
  // Shown while the row is active and has a button to show, as Chromium has
  // it; hidden otherwise, until RestoreButtonRow() if the row stops being a
  // site's.
  const bool any_button = HasVisibleButton(button_row);
  const bool shown = any_button && active;
  button_row.SetVisible(shown);
  button_row.SetProperty(kButtonRowHiddenKey, any_button && !shown);
  if (cell.GetProperty(kButtonsShownKey) != shown) {
    cell.SetProperty(kButtonsShownKey, shown);
    cell.InvalidateLayout();
  }
}

void StylePowerbarRowButton(views::MdTextButton& button) {
  button.SetProperty(kRowButtonKey, true);
  ChromiumRowButtonLook* chromium_look = button.GetProperty(kChromiumLookKey);
  if (!HasPowerbarRowLook(button)) {
    if (chromium_look) {
      // In a theme change Chromium set its icon just now; otherwise
      // (SyncRowButtons()) it is the one it set last.
      const std::optional<ui::ImageModel>& image =
          button.GetImageModel(views::Button::STATE_NORMAL);
      if ((!image || image->IsEmpty()) && chromium_look->image) {
        button.SetImageModel(views::Button::STATE_NORMAL, chromium_look->image);
      }
      button.SetLabelStyle(views::style::STYLE_PRIMARY);
      // The background follows in Chromium's colours
      // (MdTextButton::OnCornerRadiusValueChanged()).
      button.SetCornerRadii(chromium_look->radii);
      views::InstallPillHighlightPathGenerator(&button);
      button.ClearProperty(kChromiumLookKey);
    }
    return;
  }
  if (!chromium_look) {
    chromium_look = button.SetProperty(
        kChromiumLookKey,
        ChromiumRowButtonLook{button.GetCornerRadii(), std::nullopt});
    button.SetLabelStyle(kButtonTextStyle);
    // The background follows in TintPowerbarRowButton()'s colours.
    button.SetCornerRadius(kButtonRadius);
    views::InstallRoundRectHighlightPathGenerator(&button, gfx::Insets(),
                                                  kButtonRadius);
  }
  // No icon. Chromium sets its icon as the theme changes, after which this
  // comes.
  const std::optional<ui::ImageModel>& image =
      button.GetImageModel(views::Button::STATE_NORMAL);
  if (image && !image->IsEmpty()) {
    chromium_look->image = image;
    button.SetImageModel(views::Button::STATE_NORMAL, ui::ImageModel());
  }
}

void TintPowerbarRowButton(const views::View& button,
                           SkColor& fill,
                           SkColor& stroke) {
  if (!HasPowerbarRowLook(button)) {
    return;
  }
  // A theme of high contrast or forced colours keeps Chromium's colours,
  // which it sets for that.
  const ui::NativeTheme* const native_theme = button.GetNativeTheme();
  if (native_theme && (native_theme->preferred_contrast() ==
                           ui::NativeTheme::PreferredContrast::kMore ||
                       native_theme->forced_colors() !=
                           ui::ColorProviderKey::ForcedColors::kNone)) {
    return;
  }
  const SkColor card =
      button.GetColorProvider()->GetColor(kColorOmniboxResultsBackground);
  if (color_utils::IsDark(card)) {
    fill = SkColorSetA(SK_ColorWHITE, kButtonFillDark);
    stroke = SkColorSetA(SK_ColorWHITE, kButtonStrokeDark);
  } else {
    fill = card;
    stroke = color_utils::AlphaBlend(SK_ColorBLACK, card, kButtonStrokeLight);
  }
}

}  // namespace zelium
