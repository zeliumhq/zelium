// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/tab_cycle_preview.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "base/time/time.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/tab_ui_helper.h"
#include "chrome/browser/ui/thumbnails/thumbnail_tab_helper.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkPath.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animator.h"
#include "ui/events/event.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/geometry/transform_util.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/shadow_value.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/style/typography.h"
#include "ui/views/style/typography_provider.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/zelium_squircle.h"

namespace zelium {

namespace {

// A page's preview is 16:10, the shape of most windows the pages were seen
// in, and as wide as Zen's.
constexpr int kThumbnailWidth = 176;
constexpr int kThumbnailHeight = 110;
// Around the preview and the title under it, which the selection's fill
// takes.
constexpr int kItemPadding = 4;
constexpr int kTitleGap = 6;
constexpr int kTitleHeight = 20;
constexpr int kFaviconSize = 16;
constexpr int kFaviconGap = 6;
// The icon in the middle of a tab that has no preview yet.
constexpr int kLargeFaviconSize = 32;
constexpr int kItemWidth = kThumbnailWidth + 2 * kItemPadding;
constexpr int kItemHeight =
    kItemPadding + kThumbnailHeight + kTitleGap + kTitleHeight + kItemPadding;
constexpr int kItemGap = 4;
constexpr int kCardPadding = 8;
// Concentric: the card's corners, less the room around the selection's
// fill, and that, less the room around the preview.
constexpr int kCardRadius = 18;
constexpr int kItemRadius = kCardRadius - kCardPadding;
constexpr int kThumbnailRadius = kItemRadius - kItemPadding;
// As many as Firefox's Ctrl+Tab panel, which Zen's is, and fewer in a window
// that has no room for them.
constexpr size_t kMaxShown = 7;
constexpr int kWindowMargin = 24;
// Comes and goes as the powerbar's panel does (powerbar_panel.cc).
constexpr base::TimeDelta kShowTime = base::Milliseconds(100);
constexpr base::TimeDelta kHideTime = base::Milliseconds(80);
constexpr float kAwayScale = 0.96f;
// The powerbar's shadow: the card is alone in the middle of the page too.
constexpr int kShadowOffset = 24;
constexpr int kShadowBlur = 160;
constexpr SkAlpha kShadowAlpha = 0x4D;
constexpr int kEdgeShadowOffset = 4;
constexpr int kEdgeShadowBlur = 32;
constexpr SkAlpha kEdgeShadowAlpha = 0x1A;
constexpr int kShadowRoom = kShadowOffset + kShadowBlur / 2 + 8;
// The text's colour over the card: the fill of a preview not captured yet,
// and the line around every preview, which keeps a white page off a light
// card.
constexpr SkAlpha kPlaceholderAlpha = 0x0F;
constexpr SkAlpha kOutlineAlpha = 0x1A;
// Over glass, the fill of a preview not captured yet is that colour over the
// card's, at this opacity: a wash as faint as the text's would show the page
// through an empty frame, which reads as a broken preview.
constexpr SkAlpha kPlaceholderOnGlassAlpha = 0xEB;

// How many tabs a row in `window` has room for, at least one.
size_t GetMaxShown(const gfx::Rect& window) {
  const int room = window.width() - 2 * kWindowMargin - 2 * kCardPadding +
                   kItemGap;
  return static_cast<size_t>(std::clamp(room / (kItemWidth + kItemGap), 1,
                                        static_cast<int>(kMaxShown)));
}

// The shape of `rect`, `gap` inside a card with corners of `card_radius`,
// concentric with it as kItemRadius and kThumbnailRadius are.
views::SquircleRect GetConcentricShape(const gfx::Rect& rect,
                                       int card_radius,
                                       int gap) {
  return views::SquircleRect::Concentric(gfx::RectF(rect), card_radius, gap);
}

// Draws `image` over `bounds` as a page is seen: as wide as it, from its top,
// cropped to the shape of `bounds`.
void DrawCover(gfx::Canvas& canvas,
               const gfx::ImageSkia& image,
               const gfx::Rect& bounds) {
  const float scale =
      std::max(static_cast<float>(bounds.width()) / image.width(),
               static_cast<float>(bounds.height()) / image.height());
  const int source_width =
      std::min(image.width(), static_cast<int>(bounds.width() / scale));
  const int source_height =
      std::min(image.height(), static_cast<int>(bounds.height() / scale));
  canvas.DrawImageInt(image, (image.width() - source_width) / 2, 0,
                      source_width, source_height, bounds.x(), bounds.y(),
                      bounds.width(), bounds.height(), /*filter=*/true);
}

// The row of tabs over the card, in a layer of its own: a step, the pointer
// and a preview coming in repaint the tabs they change in it, and the card's
// layer under it, with the card's wide shadow, stays as it was rastered. As
// large as the preview and at its origin, at the preview's scale
// (TabCyclePreview::GetPaintScaleType()), so every tab is on the pixels it
// had in the card's layer. The preview's layer holds it, and fades and
// scales it with the card as one. The preview takes the pointer, not the
// row.
class TabCycleRow : public views::View {
  METADATA_HEADER(TabCycleRow, views::View)

 public:
  explicit TabCycleRow(base::RepeatingCallback<void(gfx::Canvas&)> paint)
      : paint_(std::move(paint)) {
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
    SetCanProcessEventsWithinSubtree(false);
  }
  TabCycleRow(const TabCycleRow&) = delete;
  TabCycleRow& operator=(const TabCycleRow&) = delete;
  ~TabCycleRow() override = default;

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override { paint_.Run(*canvas); }
  views::PaintInfo::ScaleType GetPaintScaleType() const override {
    return views::PaintInfo::ScaleType::kUniformScaling;
  }

 private:
  const base::RepeatingCallback<void(gfx::Canvas&)> paint_;
};

BEGIN_METADATA(TabCycleRow)
END_METADATA

}  // namespace

TabCyclePreview::Item::Item() = default;
TabCyclePreview::Item::~Item() = default;

TabCyclePreview::TabCyclePreview(
    base::RepeatingCallback<void(tabs::TabInterface*)> choose)
    : choose_(std::move(choose)) {
  SetProperty(views::kViewIgnoredByLayoutKey, true);
  SetPaintToLayer();
  layer()->SetFillsBoundsOpaquely(false);
  // Owned by this view, which it calls back while it paints.
  row_ = AddChildView(std::make_unique<TabCycleRow>(
      base::BindRepeating(&TabCyclePreview::PaintRow, base::Unretained(this))));
  SetVisible(false);
}

TabCyclePreview::~TabCyclePreview() = default;

void TabCyclePreview::Clear() {
  items_.clear();
  shown_.clear();
  first_ = 0;
  selected_ = 0;
  hovered_.reset();
}

void TabCyclePreview::Update(const std::vector<tabs::TabInterface*>& tabs,
                             size_t selected,
                             const gfx::Rect& window) {
  const size_t count = std::min(tabs.size(), GetMaxShown(window));
  if (count == 0) {
    shown_.clear();
    row_->SchedulePaint();
    return;
  }
  selected = std::min(selected, tabs.size() - 1);
  // The row scrolls only as far as the selection needs.
  first_ = std::min(first_, tabs.size() - count);
  if (selected < first_) {
    first_ = selected;
  } else if (selected >= first_ + count) {
    first_ = selected + 1 - count;
  }
  const size_t previous_selected = selected_;
  selected_ = selected - first_;

  const std::vector<int32_t> previous_shown = std::exchange(shown_, {});
  // The tabs shown whose title or icon changed since they were painted.
  std::vector<size_t> renamed;
  for (size_t i = first_; i < first_ + count; ++i) {
    Item& item = GetItem(*tabs[i]);
    if (TabUIHelper* const helper = TabUIHelper::From(tabs[i])) {
      std::u16string title = helper->GetTitle();
      ui::ImageModel favicon = helper->GetFavicon();
      if (title != item.title || favicon != item.favicon) {
        item.title = std::move(title);
        item.favicon = std::move(favicon);
        renamed.push_back(shown_.size());
      }
    }
    shown_.push_back(item.tab.raw_value());
  }

  const int card_width = 2 * kCardPadding + static_cast<int>(count) *
                                                (kItemWidth + kItemGap) -
                         kItemGap;
  const int card_height = 2 * kCardPadding + kItemHeight;
  gfx::Rect card((window.width() - card_width) / 2,
                 (window.height() - card_height) / 2, card_width,
                 card_height);
  card.Outset(kShadowRoom);
  // A new size has the card and its wide shadow drawn again, and the row,
  // which the layers ask for themselves (ui::Layer::SetBounds()). A move
  // alone takes them elsewhere as they were drawn.
  SetBoundsRect(card);

  // Of the row, what changed alone: all of it when other tabs are shown or
  // it scrolled, else the tabs the selection left and came to and those
  // with a new title or icon. Never the card.
  if (shown_ != previous_shown) {
    row_->SchedulePaint();
    return;
  }
  if (previous_selected != selected_) {
    SchedulePaintItem(previous_selected);
    SchedulePaintItem(selected_);
  }
  for (const size_t index : renamed) {
    SchedulePaintItem(index);
  }
}

bool TabCyclePreview::IsInCard(const gfx::Point& point) const {
  return IsShown() && GetCardBounds().Contains(point);
}

void TabCyclePreview::AnimateIn() {
  fading_out_ = false;
  SetVisible(true);
  SetCanProcessEventsWithinSubtree(true);
  ui::Layer& card_layer = *layer();
  if (!gfx::Animation::ShouldRenderRichAnimation()) {
    card_layer.SetOpacity(1.0f);
    card_layer.SetTransform(gfx::Transform());
    return;
  }
  card_layer.SetOpacity(0.0f);
  card_layer.SetTransform(
      gfx::GetScaleTransform(GetCardBounds().CenterPoint(), kAwayScale));
  views::AnimationBuilder()
      .SetPreemptionStrategy(
          ui::LayerAnimator::IMMEDIATELY_ANIMATE_TO_NEW_TARGET)
      .Once()
      .SetDuration(kShowTime)
      .SetOpacity(&card_layer, 1.0f, gfx::Tween::LINEAR_OUT_SLOW_IN)
      .SetTransform(&card_layer, gfx::Transform(),
                    gfx::Tween::LINEAR_OUT_SLOW_IN);
}

void TabCyclePreview::AnimateOut() {
  if (!GetVisible() || fading_out_) {
    return;
  }
  hovered_.reset();
  SetCanProcessEventsWithinSubtree(false);
  fading_out_ = true;
  if (!gfx::Animation::ShouldRenderRichAnimation()) {
    OnFadedOut();
    return;
  }
  views::AnimationBuilder()
      .SetPreemptionStrategy(
          ui::LayerAnimator::IMMEDIATELY_ANIMATE_TO_NEW_TARGET)
      .OnEnded(base::BindOnce(&TabCyclePreview::OnFadedOut,
                              weak_factory_.GetWeakPtr()))
      .OnAborted(base::BindOnce(&TabCyclePreview::OnFadedOut,
                                weak_factory_.GetWeakPtr()))
      .Once()
      .SetDuration(kHideTime)
      .SetOpacity(layer(), 0.0f, gfx::Tween::FAST_OUT_LINEAR_IN);
}

bool TabCyclePreview::OnMousePressed(const ui::MouseEvent& event) {
  if (!IsInCard(event.location())) {
    return false;
  }
  // Ctrl is held, so not IsOnlyLeftMouseButton().
  if (!event.IsLeftMouseButton()) {
    return true;
  }
  if (const std::optional<size_t> index = GetItemAt(event.location())) {
    const auto item = items_.find(shown_[*index]);
    if (item != items_.end()) {
      if (tabs::TabInterface* const tab = item->second->tab.Get()) {
        choose_.Run(tab);
      }
    }
  }
  return true;
}

void TabCyclePreview::OnMouseMoved(const ui::MouseEvent& event) {
  const std::optional<size_t> hovered = GetItemAt(event.location());
  if (hovered != hovered_) {
    if (hovered_) {
      SchedulePaintItem(*hovered_);
    }
    if (hovered) {
      SchedulePaintItem(*hovered);
    }
    hovered_ = hovered;
  }
}

void TabCyclePreview::OnMouseExited(const ui::MouseEvent& event) {
  if (hovered_) {
    SchedulePaintItem(*hovered_);
    hovered_.reset();
  }
}

void TabCyclePreview::OnBoundsChanged(const gfx::Rect& previous_bounds) {
  row_->SetBoundsRect(GetLocalBounds());
  // The card is as wide as the tabs it shows.
  if (size() != previous_bounds.size()) {
    UpdateGlass();
  }
}

void TabCyclePreview::OnPaint(gfx::Canvas* canvas) {
  const ui::ColorProvider* const color_provider = GetColorProvider();
  if (!color_provider) {
    return;
  }
  const SkColor shadow =
      color_provider->GetColor(kColorZeliumFloatingStripShadow);
  gfx::ShadowValues shadows = {
      gfx::ShadowValue(gfx::Vector2d(0, kShadowOffset), kShadowBlur,
                       SkColorSetA(shadow, kShadowAlpha)),
      gfx::ShadowValue(gfx::Vector2d(0, kEdgeShadowOffset), kEdgeShadowBlur,
                       SkColorSetA(shadow, kEdgeShadowAlpha))};
  PaintFloatingCard(
      *canvas, views::SquircleRect(gfx::RectF(GetCardBounds()), kCardRadius),
      color_provider->GetColor(kColorOmniboxResultsBackground), shadows,
      glass_look_);
}

void TabCyclePreview::OnThemeChanged() {
  views::View::OnThemeChanged();
  UpdateGlass();
  SchedulePaint();
  // The tabs' colours, and their washes over glass.
  row_->SchedulePaint();
}

views::PaintInfo::ScaleType TabCyclePreview::GetPaintScaleType() const {
  // The device scale factor as it is. By default Views stretches what a view
  // with a layer paints a little, so that its edges are on whole pixels
  // where its bounds in its parent are (views::PaintInfo): for the card's
  // view that depends on where it is in the window, for the row (TabCycleRow)
  // at the view's origin it doesn't, and the tabs could end up a pixel off
  // the card's edges. Both take the scale itself. Where the view is a whole
  // number of pixels wide and high, as at the scales of 1, 1.25, 1.5, 1.75
  // and 2, that stretch is none.
  return views::PaintInfo::ScaleType::kUniformScaling;
}

void TabCyclePreview::UpdateGlass() {
  const ui::ColorProvider* const color_provider = GetColorProvider();
  if (!color_provider) {
    return;
  }
  glass_look_ = UpdateFrostedGlass(
      *this,
      views::SquircleRect(gfx::RectF(GetCardBounds()), kCardRadius).GetPath(),
      color_provider->GetColor(kColorOmniboxResultsBackground));
}

TabCyclePreview::Item& TabCyclePreview::GetItem(tabs::TabInterface& tab) {
  const int32_t key = tab.GetHandle().raw_value();
  std::unique_ptr<Item>& item = items_[key];
  if (item) {
    return *item;
  }
  item = std::make_unique<Item>();
  item->tab = tab.GetHandle();
  ThumbnailTabHelper* const thumbnails = ThumbnailTabHelper::From(&tab);
  scoped_refptr<ThumbnailImage> thumbnail =
      thumbnails ? thumbnails->thumbnail() : nullptr;
  if (thumbnail) {
    // Being watched has the helper capture a page in the background that
    // has none yet. The preview of the active tab is the one it had when it
    // was last left: TabCycler has it captured anew as the cycle starts.
    item->subscription = thumbnail->Subscribe();
    item->subscription->SetSizeHint(
        gfx::Size(kThumbnailWidth, kThumbnailHeight));
    item->subscription->SetUncompressedImageCallback(base::BindRepeating(
        &TabCyclePreview::OnThumbnail, base::Unretained(this), key));
    thumbnail->RequestThumbnailImage();
  }
  return *item;
}

void TabCyclePreview::OnThumbnail(int32_t tab, gfx::ImageSkia image) {
  const auto item = items_.find(tab);
  if (item == items_.end()) {
    return;
  }
  item->second->thumbnail = std::move(image);
  if (const auto shown = std::ranges::find(shown_, tab);
      shown != shown_.end()) {
    SchedulePaintItem(static_cast<size_t>(shown - shown_.begin()));
  }
}

gfx::Rect TabCyclePreview::GetCardBounds() const {
  gfx::Rect card = GetLocalBounds();
  card.Inset(kShadowRoom);
  return card;
}

gfx::Rect TabCyclePreview::GetItemBounds(size_t index) const {
  const gfx::Rect card = GetCardBounds();
  return GetMirroredRect(
      gfx::Rect(card.x() + kCardPadding +
                    static_cast<int>(index) * (kItemWidth + kItemGap),
                card.y() + kCardPadding, kItemWidth, kItemHeight));
}

std::optional<size_t> TabCyclePreview::GetItemAt(
    const gfx::Point& point) const {
  for (size_t i = 0; i < shown_.size(); ++i) {
    if (GetItemBounds(i).Contains(point)) {
      return i;
    }
  }
  return std::nullopt;
}

void TabCyclePreview::PaintRow(gfx::Canvas& canvas) const {
  if (!GetColorProvider()) {
    return;
  }
  for (size_t i = 0; i < shown_.size(); ++i) {
    const auto item = items_.find(shown_[i]);
    if (item != items_.end()) {
      PaintItem(canvas, *item->second, i);
    }
  }
}

void TabCyclePreview::SchedulePaintItem(size_t index) {
  if (index >= shown_.size()) {
    return;
  }
  // With the pixels its antialiased edges reach into.
  gfx::Rect bounds = GetItemBounds(index);
  bounds.Outset(1);
  row_->SchedulePaintInRect(bounds);
}

void TabCyclePreview::PaintItem(gfx::Canvas& canvas,
                                const Item& item,
                                size_t index) const {
  const ui::ColorProvider& colors = *GetColorProvider();
  const gfx::Rect bounds = GetItemBounds(index);
  const bool selected = index == selected_;
  const SkColor card = colors.GetColor(kColorOmniboxResultsBackground);
  const SkColor text = colors.GetColor(kColorOmniboxText);

  if (selected || hovered_ == index) {
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    // Over glass, a wash that lets it show through, as a tab row's.
    fill.setColor(
        glass_look_
            ? GetGlassRowWash(card, selected, /*hover=*/1.0)
            : colors.GetColor(selected
                                  ? kColorOmniboxResultsBackgroundSelected
                                  : kColorOmniboxResultsBackgroundHovered));
    static_assert(kItemRadius == kCardRadius - kCardPadding);
    GetConcentricShape(bounds, kCardRadius, kCardPadding).Draw(canvas, fill);
  }

  const gfx::Rect thumbnail(bounds.x() + kItemPadding,
                            bounds.y() + kItemPadding, kThumbnailWidth,
                            kThumbnailHeight);
  static_assert(kThumbnailRadius == kCardRadius - kCardPadding - kItemPadding);
  const views::SquircleRect thumbnail_shape =
      GetConcentricShape(thumbnail, kCardRadius, kCardPadding + kItemPadding);
  if (!item.thumbnail.isNull() && !item.thumbnail.size().IsEmpty()) {
    gfx::ScopedCanvas clip(&canvas);
    canvas.ClipPath(thumbnail_shape.GetPath(), /*do_anti_alias=*/true);
    DrawCover(canvas, item.thumbnail, thumbnail);
  } else {
    // A card of its own, filled as a shape so its corners are as clean as
    // the outline around them.
    const SkColor placeholder = color_utils::GetResultingPaintColor(
        SkColorSetA(text, kPlaceholderAlpha), card);
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setColor(glass_look_
                      ? SkColorSetA(placeholder, kPlaceholderOnGlassAlpha)
                      : placeholder);
    thumbnail_shape.Draw(canvas, fill);
    if (!item.favicon.IsEmpty()) {
      const gfx::ImageSkia icon = item.favicon.Rasterize(&colors);
      if (!icon.isNull() && !icon.size().IsEmpty()) {
        const gfx::Rect icon_bounds(
            thumbnail.CenterPoint().x() - kLargeFaviconSize / 2,
            thumbnail.CenterPoint().y() - kLargeFaviconSize / 2,
            kLargeFaviconSize, kLargeFaviconSize);
        canvas.DrawImageInt(icon, 0, 0, icon.width(), icon.height(),
                            icon_bounds.x(), icon_bounds.y(),
                            icon_bounds.width(), icon_bounds.height(),
                            /*filter=*/true);
      }
    }
  }
  cc::PaintFlags outline;
  outline.setAntiAlias(true);
  outline.setStyle(cc::PaintFlags::kStroke_Style);
  outline.setStrokeWidth(1);
  outline.setColor(SkColorSetA(text, kOutlineAlpha));
  views::SquircleRect outline_shape = thumbnail_shape;
  outline_shape.Inset(0.5f);
  outline_shape.Draw(canvas, outline);

  // The icon and the title under the preview.
  gfx::Rect title_row(thumbnail.x(), thumbnail.bottom() + kTitleGap,
                      kThumbnailWidth, kTitleHeight);
  if (!item.favicon.IsEmpty()) {
    const gfx::ImageSkia icon = item.favicon.Rasterize(&colors);
    if (!icon.isNull()) {
      canvas.DrawImageInt(icon, 0, 0, icon.width(), icon.height(),
                          title_row.x(),
                          title_row.y() + (kTitleHeight - kFaviconSize) / 2,
                          kFaviconSize, kFaviconSize, /*filter=*/true);
    }
    title_row.Inset(gfx::Insets::TLBR(0, kFaviconSize + kFaviconGap, 0, 0));
  }
  canvas.DrawStringRect(
      item.title,
      views::TypographyProvider::Get().GetFont(views::style::CONTEXT_LABEL,
                                               views::style::STYLE_PRIMARY),
      selected ? text : colors.GetColor(kColorOmniboxResultsTextDimmed),
      title_row);
}

void TabCyclePreview::OnFadedOut() {
  if (!fading_out_) {
    return;
  }
  fading_out_ = false;
  SetVisible(false);
  // The subscriptions keep previews being captured.
  Clear();
}

BEGIN_METADATA(TabCyclePreview)
END_METADATA

}  // namespace zelium
