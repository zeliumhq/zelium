// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/powerbar_panel.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "cc/paint/paint_canvas.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/omnibox/zelium/powerbar_state.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_surface.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/omnibox/rounded_omnibox_results_frame.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkM44.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animator.h"
#include "ui/compositor/layer_tree_owner.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/transform_util.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/gfx/shadow_value.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/skia_paint_util.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/layout/flex_layout_types.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/zelium_squircle.h"

#if defined(USE_AURA)
#include "ui/wm/core/window_util.h"
#else
#include "base/memory/raw_ptr.h"
#include "ui/compositor/layer_owner.h"
#endif

namespace zelium {

namespace {

// The default look's card is as wide as Aster's command bar, its model since
// 2026-12-17. The classic one is a fifth narrower than Zen's 800, which was
// too wide (2026-12-10). Either is as wide as the window lets it be.
constexpr int kWidth = 560;
constexpr int kClassicWidth = 640;
constexpr int kWindowMargin = 24;
// Taller than the field is in a toolbar: it stands alone here. In the
// classic look the field is inset in its part of the card
// (GetPanelInsets()); in the default one it is the whole of that part, whose
// text is larger (GetPowerbarFieldFont()) and has room above and below it,
// as much as the classic field's height leaves.
constexpr int kClassicFieldHeight = 48;
constexpr int kFieldZoneHeight = 52;
// The default look's field keeps clear of the card's hairline.
constexpr int kFieldInset = 1;
// The sites listed under the empty field, and what they take: a row with the
// 2 DIP above it (OmniboxRowView::GetInsets()), and the room under the last
// one. The panel with them is in the middle of the window, which puts the
// field a little above it; a compact powerbar, which lists nothing, has its
// field in the same place.
constexpr int kSiteRows = 5;
int GetSitesHeight(const views::View& panel) {
  return kSiteRows * (GetPowerbarRowHeight(panel) + 2) +
         GetPowerbarRowsBottomPadding();
}
// The panel's top edge is never closer than this to the window's. It stays
// where it is while the suggestions open below it, so the field doesn't move
// under the text being typed.
constexpr int kMinTop = 56;
// The panel comes up to its size from a little smaller while it fades in,
// and goes the same way, faster. Short: it answers a key.
constexpr base::TimeDelta kShowTime = base::Milliseconds(100);
constexpr base::TimeDelta kHideTime = base::Milliseconds(80);
constexpr float kAwayScale = 0.96f;
// The classic panel's shadow is wide and soft, as under Zen's: the panel is
// alone in the middle of the page and has to stand off any page. A close one
// keeps its edge on a light page. In CSS: 0 24px 80px and 0 4px 16px. The
// room is what the wide one takes below the panel, the most any look takes.
constexpr int kShadowOffset = 24;
constexpr int kShadowBlur = 160;
constexpr SkAlpha kShadowAlpha = 0x4D;
constexpr int kEdgeShadowOffset = 4;
constexpr int kEdgeShadowBlur = 32;
constexpr SkAlpha kEdgeShadowAlpha = 0x1A;
constexpr int kShadowRoom = kShadowOffset + kShadowBlur / 2 + 8;
constexpr SkAlpha kPlaceholderAlpha = 0x66;

// The default look's shadows: a soft one that lifts the card off the page and
// a tight one that gives its edge a contact line, lighter than the classic
// look's now that the hairline draws the edge. A dark card takes darker ones,
// which a dark page needs to show them at all. In CSS, light:
// 0 14px 48px #00000022, 0 2px 8px #0000000d; dark: 0 20px 64px #00000073,
// 0 4px 16px #00000038. gfx::ShadowValue's blur is twice CSS's.
struct CardShadows {
  gfx::ShadowValue ambient;
  gfx::ShadowValue contact;
};
CardShadows GetCardShadows(bool dark) {
  if (dark) {
    return {gfx::ShadowValue(gfx::Vector2d(0, 20), 128,
                             SkColorSetA(SK_ColorBLACK, 0x73)),
            gfx::ShadowValue(gfx::Vector2d(0, 4), 32,
                             SkColorSetA(SK_ColorBLACK, 0x38))};
  }
  return {gfx::ShadowValue(gfx::Vector2d(0, 14), 96,
                           SkColorSetA(SK_ColorBLACK, 0x22)),
          gfx::ShadowValue(gfx::Vector2d(0, 2), 16,
                           SkColorSetA(SK_ColorBLACK, 0x0D))};
}

// The panel reaches as far around the address field as the suggestions' popup
// does around a field in a toolbar (RoundedOmniboxResultsFrame).
gfx::Insets GetPanelInsets() {
  gfx::Insets insets =
      RoundedOmniboxResultsFrame::GetLocationBarAlignmentInsets();
  insets.set_bottom(insets.top());
  return insets;
}

// The classic look's radius is the one RoundedOmniboxResultsFrame rounds the
// suggestions' popup to (a number in its constructor; its border's token
// gives a larger one that isn't seen): the empty panel has the corners it has
// with suggestions in it. The default look's is Aster's 20 in the Round corner
// style. A squircle of 20 reaches 32 DIP along each edge, more than the card
// of the field alone, 52 DIP high, has room for, and there it fell back to a
// near circle (views::SquircleRect). 16 reaches 25.6, so the corner is the
// same with suggestions and without.
int GetPanelRadius(bool classic) {
  if (classic) {
    return 12;
  }
  return views::SquircleRect::UsesSquircles() ? 16 : 20;
}

// Adds the text fields under `view` whose caret is on to `fields`.
void CollectCarets(views::View& view, std::vector<views::Textfield*>& fields) {
  if (auto* const field = views::AsViewClass<views::Textfield>(&view);
      field && field->GetCursorEnabled()) {
    fields.push_back(field);
  }
  for (views::View* const child : view.children()) {
    CollectCarets(*child, fields);
  }
}

#if !defined(USE_AURA)
// wm::RecreateLayers() for a build without //ui/wm: gives each owner of a
// layer under `from` a new layer, and hangs the old one under `to`.
void RecreateChildLayers(ui::Layer& from, ui::Layer& to) {
  // A copy: recreating a layer moves its children to the new one.
  const std::vector<raw_ptr<ui::Layer, VectorExperimental>> children(
      from.children());
  for (ui::Layer* const child : children) {
    ui::LayerOwner* const owner = child->owner();
    std::unique_ptr<ui::Layer> old = owner ? owner->RecreateLayer() : nullptr;
    if (!old) {
      continue;
    }
    // The tree's owner deletes every layer in it.
    ui::Layer* const old_layer = old.release();
    to.Add(old_layer);
    RecreateChildLayers(*owner->layer(), *old_layer);
  }
}

// The layers `root` shows now, in a tree of their own, with new ones in
// their place.
std::unique_ptr<ui::LayerTreeOwner> RecreateLayers(ui::LayerOwner& root) {
  if (!root.OwnsLayer()) {
    return nullptr;
  }
  std::unique_ptr<ui::Layer> layer = root.RecreateLayer();
  if (!layer) {
    return nullptr;
  }
  auto tree = std::make_unique<ui::LayerTreeOwner>(std::move(layer));
  RecreateChildLayers(*root.layer(), *tree->root());
  return tree;
}
#endif

}  // namespace

void RefreshLayerClip(views::View& view) {
  if (view.GetClipLayerToVisibleBounds()) {
    view.SetClipLayerToVisibleBounds(false);
    view.SetClipLayerToVisibleBounds(true);
  }
}

// PowerbarPlaceholder ---------------------------------------------------------

PowerbarPlaceholder::PowerbarPlaceholder(const LocationBarView& location_bar)
    : preferred_size_(location_bar.GetPreferredSize()),
      minimum_size_(location_bar.GetMinimumSize()),
      field_bounds_(location_bar.bounds()),
      radius_(location_bar.GetBorderRadius()) {
  // What a flex layout places the address field by, in a toolbar at the
  // window's top.
  if (const views::FlexSpecification* const flex =
          location_bar.GetProperty(views::kFlexBehaviorKey)) {
    SetProperty(views::kFlexBehaviorKey, *flex);
  }
  if (const gfx::Insets* const margins =
          location_bar.GetProperty(views::kMarginsKey)) {
    SetProperty(views::kMarginsKey, *margins);
  }
  SetProperty(views::kViewIgnoredByLayoutKey,
              location_bar.GetProperty(views::kViewIgnoredByLayoutKey));
  SetBoundsRect(location_bar.bounds());
}

PowerbarPlaceholder::~PowerbarPlaceholder() = default;

gfx::Size PowerbarPlaceholder::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  return preferred_size_;
}

gfx::Size PowerbarPlaceholder::GetMinimumSize() const {
  return minimum_size_;
}

void PowerbarPlaceholder::OnPaint(gfx::Canvas* canvas) {
  const ui::ColorProvider* const color_provider = GetColorProvider();
  if (!color_provider) {
    return;
  }
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  // Fainter than the field: a slot the field is away from, not a field that
  // lost its text.
  flags.setColor(SkColorSetA(
      color_provider->GetColor(UsesSidebarSurface(*this)
                                   ? kColorZeliumSidebarField
                                   : kColorLocationBarBackground),
      kPlaceholderAlpha));
  // Where the field was. A toolbar on top gives this view the whole of the
  // field's slot, of which a centered field took the middle alone
  // (ToolbarView::GetCenteredLocationBarBounds()).
  gfx::Rect field = field_bounds_;
  field.Offset(-bounds().OffsetFromOrigin());
  field.Intersect(GetLocalBounds());
  if (field.IsEmpty()) {
    field = GetLocalBounds();
  }
  // In the corner style's shape, as the field's own background
  // (views::Painter, docs/squircles.md).
  views::DrawSquircleRect(*canvas, gfx::RectF(GetMirroredRect(field)), radius_,
                          flags);
}

void PowerbarPlaceholder::OnThemeChanged() {
  views::View::OnThemeChanged();
  SchedulePaint();
}

BEGIN_METADATA(PowerbarPlaceholder)
END_METADATA

// PowerbarPanel ---------------------------------------------------------------

PowerbarPanel::PowerbarPanel() {
  SetProperty(views::kViewIgnoredByLayoutKey, true);
  SetPaintToLayer();
  layer()->SetFillsBoundsOpaquely(false);
  SetVisible(false);
}

PowerbarPanel::~PowerbarPanel() = default;

void PowerbarPanel::SetClassic(bool classic) {
  if (classic_ == classic) {
    return;
  }
  classic_ = classic;
  // The card's corners change with the look.
  UpdateGlass();
  SchedulePaint();
}

int PowerbarPanel::GetFieldPadding() const {
  return classic_ ? 4
                  : kTextInset - kFieldInset -
                        GetLayoutConstant(
                            LayoutConstant::kLocationBarLeadingDecorationEdgePadding);
}

gfx::Rect PowerbarPanel::GetFieldBounds() const {
  gfx::Rect field = GetFieldPanelBounds();
  if (classic_) {
    field.Inset(GetPanelInsets());
  } else {
    field.Inset(kFieldInset);
  }
  return field;
}

int PowerbarPanel::GetRowsTop() const {
  // Classic: right under the field, where RoundedOmniboxResultsFrame puts
  // them.
  return classic_ ? GetPanelInsets().top() + kClassicFieldHeight
                  : kFieldZoneHeight;
}

int PowerbarPanel::GetRadius() const {
  return GetPanelRadius(classic_);
}

int PowerbarPanel::GetFieldZoneHeight() const {
  return classic_ ? kClassicFieldHeight + GetPanelInsets().height()
                  : kFieldZoneHeight;
}

void PowerbarPanel::SetBoundsInWindow(const gfx::Rect& window,
                                      int popup_height) {
  const int width =
      std::max(std::min(classic_ ? kClassicWidth : kWidth,
                        window.width() - 2 * kWindowMargin),
               std::min(window.width(), 4 * kClassicFieldHeight));
  const int height = GetFieldZoneHeight();
  // Where the panel with its sites is in the middle of the window.
  const int height_with_sites = height + GetSitesHeight(*this);
  const int y = std::clamp((window.height() - height_with_sites) / 2, kMinTop,
                           std::max(kMinTop, window.height() - height));
  // The suggestions' rows are in the panel under the field, which is as high
  // as the popup with them would be (OnPowerbarPopupBounds()).
  gfx::Rect panel_bounds((window.width() - width) / 2, y, width,
                         std::max(height, popup_height));
  panel_bounds.Outset(kShadowRoom);
  // A new size has the card and its wide shadow drawn again, which the layer
  // asks for itself (ui::Layer::SetBounds()). A move alone takes the layer
  // elsewhere as it was drawn (View::SchedulePaintBoundsChanged()).
  if (panel_bounds != bounds()) {
    const bool resizing = panel_bounds.size() != size();
    SetBoundsRect(panel_bounds);
    // A resize synchronously calls Layout(), which already placed both
    // children. Repeating SetBoundsRect can lay out the field again.
    if (resizing) {
      return;
    }
  }
  PlaceField();
}

gfx::Rect PowerbarPanel::GetPanelBounds() const {
  gfx::Rect panel_bounds = GetLocalBounds();
  panel_bounds.Inset(kShadowRoom);
  return panel_bounds;
}

gfx::Rect PowerbarPanel::GetFieldPanelBounds() const {
  gfx::Rect field_panel = GetPanelBounds();
  field_panel.set_height(
      std::min(field_panel.height(), GetFieldZoneHeight()));
  return field_panel;
}

void PowerbarPanel::PlaceField() {
  const gfx::Rect field = GetFieldBounds();
  views::View* const rows = rows_.view();
  for (views::View* const child : children()) {
    if (child != rows) {
      child->SetBoundsRect(field);
    }
  }
  // Under the field, as wide as the card, with the room under the last one.
  if (rows) {
    rows->SetBoundsRect(GetRowsBounds());
  }
}

gfx::Rect PowerbarPanel::GetRowsBounds() const {
  gfx::Rect rows_bounds = GetPanelBounds();
  rows_bounds.Inset(gfx::Insets::TLBR(GetRowsTop(), 0, 0, 0));
  return rows_bounds;
}

void PowerbarPanel::AddRows(views::View& rows) {
  rows.SetCanProcessEventsWithinSubtree(true);
  if (rows.parent() != this) {
    AddChildViewRaw(&rows);
  }
  // The rows are drawn in the panel's layer, over the card, and not in a
  // layer of their own: their text is subpixel antialiased
  // (OmniboxTextView), which blends each colour channel with the pixels it
  // is drawn on. Over the card it reads as on any other surface. In a layer
  // of its own it would be blended with transparent pixels, which keep the
  // strongest channel's coverage as their alpha: drawn over the card that
  // way it came out heavier, with coloured fringes (docs/powerbar.md).
  rows_.SetView(&rows);
  rows_observation_.Reset();
  rows_observation_.Observe(&rows);
  PlaceField();
}

void PowerbarPanel::FreezeRows() {
  if (views::View* const rows = rows_.view()) {
    rows->SetCanProcessEventsWithinSubtree(false);
  }
}

void PowerbarPanel::RemoveRows() {
  views::View* const rows = rows_.view();
  if (!rows) {
    return;
  }
  rows_.SetView(nullptr);
  rows_observation_.Reset();
  rows->SetCanProcessEventsWithinSubtree(true);
  RemoveChildView(rows);
}

void PowerbarPanel::SetAway() {
  layer()->SetOpacity(0.0f);
  layer()->SetTransform(GetAwayTransform());
}

void PowerbarPanel::AnimateIn() {
  ui::Layer& panel_layer = *layer();
  if (!gfx::Animation::ShouldRenderRichAnimation()) {
    panel_layer.SetOpacity(1.0f);
    panel_layer.SetTransform(gfx::Transform());
    return;
  }
  views::AnimationBuilder()
      .SetPreemptionStrategy(
          ui::LayerAnimator::IMMEDIATELY_ANIMATE_TO_NEW_TARGET)
      .Once()
      .SetDuration(kShowTime)
      .SetOpacity(&panel_layer, 1.0f, gfx::Tween::LINEAR_OUT_SLOW_IN)
      .SetTransform(&panel_layer, gfx::Transform(),
                    gfx::Tween::LINEAR_OUT_SLOW_IN);
}

void PowerbarPanel::FadeOutCopy() {
  if (!GetVisible() || !layer() ||
      !gfx::Animation::ShouldRenderRichAnimation()) {
    return;
  }
  // The end of a fade from before mustn't delete this one's copy, which
  // replacing that copy aborts.
  weak_factory_.InvalidateWeakPtrs();
  // The copy goes without the caret. Its layer is apart from the text's and
  // moves at once, while the text stays as last painted: Return has the field
  // take the tab's address before the copy is made, and the caret showed
  // where that address ends, within the URL that was opened.
  std::vector<views::Textfield*> carets;
  CollectCarets(*this, carets);
  for (views::Textfield* const field : carets) {
    field->SetCursorEnabled(false);
  }
#if defined(USE_AURA)
  fading_copy_ = wm::RecreateLayers(this);
#else
  fading_copy_ = RecreateLayers(*this);
#endif
  for (views::Textfield* const field : carets) {
    field->SetCursorEnabled(true);
  }
  if (!fading_copy_ || !fading_copy_->root()) {
    fading_copy_.reset();
    return;
  }
  views::AnimationBuilder()
      .SetPreemptionStrategy(
          ui::LayerAnimator::IMMEDIATELY_ANIMATE_TO_NEW_TARGET)
      .OnEnded(base::BindOnce(&PowerbarPanel::OnCopyFaded,
                              weak_factory_.GetWeakPtr()))
      .OnAborted(base::BindOnce(&PowerbarPanel::OnCopyFaded,
                                weak_factory_.GetWeakPtr()))
      .Once()
      .SetDuration(kHideTime)
      .SetOpacity(fading_copy_->root(), 0.0f, gfx::Tween::FAST_OUT_LINEAR_IN)
      .SetTransform(fading_copy_->root(), GetAwayTransform(),
                    gfx::Tween::FAST_OUT_LINEAR_IN);
}

void PowerbarPanel::OnViewBoundsChanged(views::View* observed_view) {
  if (observed_view != rows_.view() || observed_view->parent() != this) {
    return;
  }
  // An old popup can still move the rows while fading out. Ignore the
  // notification from our own placement instead of re-entering PlaceField.
  const gfx::Rect expected = GetRowsBounds();
  if (observed_view->bounds() != expected) {
    observed_view->SetBoundsRect(expected);
  }
}

void PowerbarPanel::OnViewIsDeleting(views::View* observed_view) {
  rows_observation_.Reset();
}

void PowerbarPanel::Layout(PassKey) {
  PlaceField();
}

void PowerbarPanel::OnBoundsChanged(const gfx::Rect& previous_bounds) {
  // The card's shape changes with the suggestions' rows under the field.
  if (size() != previous_bounds.size()) {
    UpdateGlass();
  }
}

void PowerbarPanel::OnPaint(gfx::Canvas* canvas) {
  const ui::ColorProvider* const color_provider = GetColorProvider();
  if (!color_provider) {
    return;
  }
  if (!classic_) {
    PaintCard(canvas, *color_provider);
    return;
  }
  const SkColor shadow =
      color_provider->GetColor(kColorZeliumFloatingStripShadow);
  gfx::ShadowValues shadows = {
      gfx::ShadowValue(gfx::Vector2d(0, kShadowOffset), kShadowBlur,
                       SkColorSetA(shadow, kShadowAlpha)),
      gfx::ShadowValue(gfx::Vector2d(0, kEdgeShadowOffset), kEdgeShadowBlur,
                       SkColorSetA(shadow, kEdgeShadowAlpha))};
  // And the tight one the suggestions' popup has (views::BubbleBorder at its
  // elevation), which gave the card a crisp edge on a light page while the
  // popup was a window over the panel.
  const SkColor popup_shadow = color_provider->GetColor(ui::kColorShadowBase);
  std::ranges::copy(gfx::ShadowValue::MakeShadowValues(
                        RoundedOmniboxResultsFrame::kDefaultElevation,
                        popup_shadow, popup_shadow),
                    std::back_inserter(shadows));
  // Squircle corners, as the corner style draws them (docs/squircles.md);
  // the shadow follows the shape. Glass shows the page through the card.
  PaintFloatingCard(*canvas,
                    views::SquircleRect(gfx::RectF(GetPanelBounds()),
                                        GetPanelRadius(/*classic=*/true)),
                    color_provider->GetColor(kColorOmniboxResultsBackground),
                    shadows, glass_look_);
}

void PowerbarPanel::PaintCard(gfx::Canvas* canvas,
                              const ui::ColorProvider& colors) const {
  const SkColor fill = colors.GetColor(kColorOmniboxResultsBackground);
  const CardShadows card_shadows = GetCardShadows(color_utils::IsDark(fill));

  // Glass shows the page through the card, with a rim and a hairline of its
  // own in place of the menu's border (docs/glass.md).
  if (glass_look_) {
    PaintFloatingCard(*canvas,
                      views::SquircleRect(gfx::RectF(GetPanelBounds()),
                                          GetPanelRadius(/*classic=*/false)),
                      fill, {card_shadows.ambient, card_shadows.contact},
                      glass_look_);
    return;
  }

  // In pixels, with the card's edges on whole pixels and the hairline a
  // whole number of them, as views' MenuCardBackground draws a menu's card
  // (patch tab-ux): sharp at a fractional scale too. The canvas may stretch
  // the view a little to put its edges on pixels, so the scale comes from its
  // matrix.
  gfx::ScopedCanvas scoped_canvas(canvas);
  const SkM44 matrix = canvas->sk_canvas()->getLocalToDevice();
  const float scale_x = std::abs(matrix.rc(0, 0));
  const float scale_y = std::abs(matrix.rc(1, 1));
  const float scale = std::min(scale_x, scale_y);
  canvas->sk_canvas()->scale(1 / scale_x, 1 / scale_y);
  // Squircle corners, as the corner style draws them (docs/squircles.md);
  // the shadow and the hairline follow the shape.
  views::SquircleRect shape(
      gfx::RectF(gfx::ToRoundedRect(
          gfx::ScaleRect(gfx::RectF(GetPanelBounds()), scale_x, scale_y))),
      GetPanelRadius(/*classic=*/false) * scale);

  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setStyle(cc::PaintFlags::kFill_Style);
  flags.setColor(fill);
  flags.setLooper(gfx::CreateShadowDrawLooper(
      {card_shadows.ambient.Scale(scale), card_shadows.contact.Scale(scale)}));
  shape.Draw(*canvas->sk_canvas(), flags);

  // The hairline in a menu's border colour, just inside the edge, over the
  // fill: the card's edge on a page of its own colour.
  const float hairline = std::max(std::ceil(scale - 0.5f), 1.f);
  shape.Inset(hairline / 2);
  flags.setLooper(nullptr);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(hairline);
  flags.setColor(colors.GetColor(ui::kColorMenuBorder));
  shape.Draw(*canvas->sk_canvas(), flags);
}

void PowerbarPanel::OnThemeChanged() {
  views::View::OnThemeChanged();
  UpdateGlass();
  SchedulePaint();
}

void PowerbarPanel::UpdateGlass() {
  const ui::ColorProvider* const color_provider = GetColorProvider();
  if (!color_provider) {
    return;
  }
  const SkColor surface =
      color_provider->GetColor(kColorOmniboxResultsBackground);
  glass_look_ = UpdateFrostedGlass(
      *this,
      views::SquircleRect(gfx::RectF(GetPanelBounds()), GetRadius()).GetPath(),
      surface);
  // The suggestions are read off the glass: a denser tint keeps the page's
  // colours out of the way of their text (docs/glass.md).
  if (glass_look_) {
    MakeGlassDense(*glass_look_, surface);
    glass_look_->outlined = true;
    // The rim fades as on the card with the sites under the field, so the
    // field's part of the card has the same edge whatever is under it.
    glass_look_->rim_fade = GetFieldZoneHeight() + GetSitesHeight(*this);
  }
}

gfx::Transform PowerbarPanel::GetAwayTransform() const {
  return gfx::GetScaleTransform(GetFieldPanelBounds().CenterPoint(),
                                kAwayScale);
}

void PowerbarPanel::OnCopyFaded() {
  if (fading_copy_) {
    base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
        FROM_HERE, std::move(fading_copy_));
  }
}

BEGIN_METADATA(PowerbarPanel)
END_METADATA

}  // namespace zelium
