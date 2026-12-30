// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/media_player.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/check_op.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/numerics/safe_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/unguessable_token.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/tabs/zelium/media_player_prefs.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/zelium/glass_material.h"
#include "chrome/browser/ui/views/frame/zelium/media_player_icons.h"
#include "chrome/browser/ui/views/frame/zelium/media_sessions.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_metrics.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_row_state.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_surface.h"
#include "chrome/browser/ui/views/frame/zelium/tab_rows.h"
#include "chrome/browser/ui/views/tabs/zelium/hooks/tab_strip_hooks.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "components/strings/grit/components_strings.h"
#include "services/media_session/public/cpp/media_position.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "ui/accessibility/ax_action_data.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/point_conversions.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_constants.h"
#include "ui/gfx/text_utils.h"
#include "ui/gfx/vector_icon_types.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/animation_delegate_views.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/menu/menu_icons.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/layout/proposed_layout.h"
#include "ui/views/style/typography.h"
#include "ui/views/style/typography_provider.h"
#include "ui/views/view.h"
#include "ui/views/view_targeter.h"
#include "ui/views/view_targeter_delegate.h"
#include "ui/views/view_utils.h"
#include "ui/views/zelium_squircle.h"

namespace zelium {

namespace {

// The card at rest: the artwork, the title and the artist beside it, and
// play/pause alone at its end, kPadX from its sides and kPadY from its top
// and bottom. Under the pointer the card grows upward from its bottom edge
// into three rows: that row at its top as the header, close in place of
// play/pause; the bar that seeks; and at its bottom the transport row of
// mute, previous, play/pause, next and picture-in-picture. The header rises
// with the card's top, play/pause slides into the middle of the bottom row,
// and the rest shows once the header clears it.
constexpr int kRestHeight = kMediaCardHeight;
constexpr int kPadX = 12;
constexpr int kPadY = 10;
constexpr int kArtSize = 36;
static_assert(kRestHeight == kPadY + kArtSize + kPadY);
constexpr int kTextGap = 10;
constexpr int kTextX = kPadX + kArtSize + kTextGap;
// The title and the artist: one lockup of two lines kTitleSubtitleGap apart,
// centered on the artwork, the title alone without an artist. Each line is
// placed by its box, whatever height the font gives the label
// (PlaceLine()).
constexpr int kTitleFontSize = 13;
constexpr int kTitleLineHeight = 17;
constexpr int kSubtitleFontSize = 12;
constexpr int kSubtitleLineHeight = 15;
constexpr int kTitleSubtitleGap = 1;
static_assert(kTitleLineHeight + kTitleSubtitleGap + kSubtitleLineHeight <=
              kArtSize);
// Play/pause, on a round plate of its own: the card's main control, at the
// end of the card at rest and in the middle of the grown card's bottom row.
constexpr int kHeroSize = 32;
constexpr int kHeroIconSize = 18;
// The other buttons of the grown card.
constexpr int kButtonSize = 28;
constexpr int kIconSize = 16;
constexpr int kCloseSize = 24;
constexpr int kCloseIconSize = 14;
// The title ends this far before play/pause at rest, and before close grown.
constexpr int kTextEndGap = 8;
constexpr int kCloseGap = 6;
// Where a button of kButtonSize starts for its glyph to start on the card's
// padding, or ends for it to end there: mute's glyph lines up with the
// artwork and the bar's start, and the glyph at the bottom row's other end
// with the bar's end. Their plates reach past it.
constexpr int kUtilityInset = kPadX - (kButtonSize - kIconSize) / 2;
// Close, at the header's end, its glyph ending on the card's padding, in a
// column with the close glyphs of the rows above, level with the artwork's
// middle.
constexpr int kCloseInset = kPadX - (kCloseSize - kCloseIconSize) / 2;
constexpr int kCloseY = kPadY + (kArtSize - kCloseSize) / 2;
// The grown card's header: the artwork and the text, with the card's padding
// above them and half of it below. A click there goes to the tab.
constexpr int kHeaderHeight = kPadY + kArtSize + kPadY / 2;
// The bar across the card's inner width, 12 DIP under the artwork, with the
// times under its ends: the bar's band, which takes the knob and the presses
// that seek, the gap below it and the line of the times.
constexpr int kProgressTop = kPadY + kArtSize + 12;
constexpr int kTrackBandHeight = 12;
constexpr int kTimesGap = 3;
constexpr int kTimeFontSize = 11;
constexpr int kTimeLineHeight = 13;
constexpr int kProgressHeight = kTrackBandHeight + kTimesGap + kTimeLineHeight;
// The bottom row, as tall as play/pause and kPadY above the card's bottom:
// 6 DIP under the times, or 8 DIP under the artwork without a bar.
constexpr int kTransportHeight = kHeroSize;
constexpr int kExpandedHeight =
    kProgressTop + kProgressHeight + 6 + kTransportHeight + kPadY;
constexpr int kExpandedHeightWithoutProgress =
    kPadY + kArtSize + 8 + kTransportHeight + kPadY;
static_assert(kProgressTop == 58);
static_assert(kProgressHeight == 28);
static_assert(kExpandedHeight == 134);
static_assert(kExpandedHeightWithoutProgress == 96);
static_assert(kHeaderHeight <= kProgressTop);
static_assert(kHeaderHeight <=
              kExpandedHeightWithoutProgress - kPadY - kTransportHeight);
// Between previous, play/pause and next, and as little as kMinTransportGap
// where the row is short of room.
constexpr int kTransportGap = 6;
constexpr int kMinTransportGap = 2;
// Mute and picture-in-picture keep this far clear of the buttons between
// them.
constexpr int kUtilityClearance = 4;
// The cards of the other sessions: slivers behind the front card at rest,
// each kPeekOffset above the one before it, narrower and fainter; rows of
// their own above it under the pointer.
constexpr size_t kMaxBack = MediaSessionPolicy::kMaxVisible - 1;
constexpr int kPeekOffset = 6;
constexpr std::array<float, kMaxBack> kPeekScales = {0.96f, 0.92f};
constexpr std::array<float, kMaxBack> kPeekOpacities = {0.72f, 0.45f};
constexpr int kRowHeight = 40;
constexpr int kRowGap = 5;
constexpr int kRowArtSize = 24;
constexpr int kRowButtonSize = 26;
constexpr int kRowIconSize = 14;
constexpr int kRowButtonSpacing = 2;
constexpr int kRowTitleLineHeight = 17;
// The room below the tabs that the front card alone takes: the card, the gap
// above it and the gap below it, above the strip's foot.
constexpr int kFrontRoom = kRestHeight + kMediaPlayerGap + kMediaPlayerFootGap;
// The player's bounds reach this high above the strip's foot: the tallest
// card and the rows above it, above the gap to the foot.
constexpr int kOverlayHeight =
    kExpandedHeight + static_cast<int>(kMaxBack) * (kRowGap + kRowHeight) +
    kMediaPlayerFootGap;
// The controls of the front card show once its header, which rises with its
// top, clears the bar, or the bottom row of a card without one; play/pause
// gets to its place in that row by then. Those of the rows show once they
// are clear of the front card, which they come out from behind.
constexpr double kFrontDetailsFrom = 0.85;
constexpr double kBackDetailsFrom = 0.92;
static_assert(kRestHeight +
                  kFrontDetailsFrom * (kExpandedHeight - kRestHeight) >=
              kPadY + kArtSize + kExpandedHeight - kProgressTop);
static_assert(kRestHeight +
                  kFrontDetailsFrom *
                      (kExpandedHeightWithoutProgress - kRestHeight) >=
              kPadY + kArtSize + kPadY + kTransportHeight);
// Hover intent: the pointer is on the card for this long before it grows,
// and off it for this long before it shrinks back.
constexpr base::TimeDelta kExpandDelay = base::Milliseconds(120);
constexpr base::TimeDelta kCollapseDelay = base::Milliseconds(160);
// How often the time and the bar move on while a track plays.
constexpr base::TimeDelta kProgressInterval = base::Milliseconds(250);
// A seek shows where it went until the page says where playback is, or for
// this long.
constexpr base::TimeDelta kSeekHold = base::Seconds(1);
constexpr base::TimeDelta kKeyboardSeekStep = base::Seconds(5);
// A strip narrower than this, a collapsed one, shows no card.
constexpr int kMinWidth = 120;
// The artist, and the times under the bar, are the title's colour at these
// opacities.
constexpr float kSubtitleOpacity = 0.62f;
constexpr float kTimeOpacity = 0.58f;
// Buttons that are not the card's point show fainter until the pointer is on
// them: the close buttons, and mute and picture-in-picture, which are full
// while they are on (a muted tab, a video in picture-in-picture). Play/pause
// of a row is fainter than its title, its close button fainter still.
constexpr float kCloseRestOpacity = 0.58f;
constexpr float kUtilityRestOpacity = 0.68f;
constexpr float kRowPlayRestOpacity = 0.72f;
constexpr float kRowCloseRestOpacity = 0.55f;
// The plate under a button under the pointer, and the tile under a favicon
// in place of artwork: the glyph's colour at these alphas.
constexpr int kPlateRadius = 6;
constexpr SkAlpha kPlateHoverAlpha = 0x1A;
constexpr SkAlpha kPlatePressedAlpha = 0x33;
constexpr SkAlpha kArtTileAlpha = 0x1F;
// Play/pause's round plate, which it has also at rest.
constexpr SkAlpha kHeroAlpha = 0x12;
constexpr SkAlpha kHeroHoverAlpha = 0x20;
constexpr SkAlpha kHeroPressedAlpha = 0x30;
// A hairline inside the artwork's edge, so that a dark cover keeps its edge
// on a dark card and a light one on a light card.
constexpr SkAlpha kArtEdgeAlpha = 0x16;
// A button whose command can't reach the session, as one of a muted tab's.
constexpr float kDisabledOpacity = 0.38f;
constexpr SkAlpha kTrackAlpha = 0x24;
constexpr float kTrackHeight = 4.0f;
constexpr int kKnobRadius = 5;
static_assert(2 * kKnobRadius <= kTrackBandHeight);

int GetCardRadius() {
  return GetVerticalTabRowCornerRadius() + 2;
}

float GetBackCardRadius(size_t index, double expand) {
  return gfx::Tween::FloatValueBetween(
      expand, GetCardRadius() * kPeekScales.at(index),
      GetVerticalTabRowCornerRadius());
}

// The artwork's corners follow the card's, or the row's, and are never under
// the smallest squircle (5 DIP circles in a row's small artwork).
float GetArtRadius(int art_size) {
  if (art_size >= kArtSize) {
    return std::max(views::SquircleRect::kMinRadius,
                    GetConcentricRadius(GetCardRadius(), kPadY));
  }
  return std::max(5.0f, GetConcentricRadius(GetVerticalTabRowCornerRadius(),
                                            (kRowHeight - kRowArtSize) / 2.0f));
}

// The cards' text, from the font of labels, at `size` and `weight`, as the
// tab rows' titles are (tab_rows.cc).
gfx::FontList GetCardFont(int size, gfx::Font::Weight weight) {
  const gfx::FontList font = views::TypographyProvider::Get().GetFont(
      views::style::CONTEXT_LABEL, views::style::STYLE_PRIMARY);
  return font.DeriveWithSizeDelta(size - font.GetFontSize())
      .DeriveWithWeight(weight);
}

// Puts `label` on a line of `line_height` at `y`: the label as tall as its
// font needs, never less than the line, centered on it, as the label centers
// its text. Lines then stack by their boxes, whatever the font's height.
void PlaceLine(views::Label& label, int x, int y, int width, int line_height) {
  const int height = std::max(line_height, label.GetPreferredSize().height());
  label.SetBounds(x, y - (height - line_height) / 2, std::max(0, width),
                  height);
}

// The colour of the cards' text and glyphs, and that of the artist.
SkColor GetCardTextColor(const views::View& view) {
  const ui::ColorProvider* const colors = view.GetColorProvider();
  if (!colors) {
    return SK_ColorBLACK;
  }
  return GetSidebarRowTextColor(
      *colors, SidebarRowState::kActive,
      GetSidebarRowBackgroundColor(*colors, SidebarRowState::kActive, 0));
}

// `color` at `opacity`, less faded over glass (GetMutedOpacity()).
SkColor FadeColor(const views::View& view, SkColor color, float opacity) {
  return SkColorSetA(color,
                     base::ClampRound<SkAlpha>(SkColorGetA(color) *
                                               GetMutedOpacity(view, opacity)));
}

SkColor GetCardMutedColor(const views::View& view) {
  return FadeColor(view, GetCardTextColor(view), kSubtitleOpacity);
}

// Paints a card's surface in `bounds`: the active tab's fill, opaque over the
// sidebar's surface. Over glass the fill is the translucent wash of the rows,
// and where the card lies over the tabs, `over_tabs` of the way, frosted
// glass of `look` under it (the player's layer blurs what is behind), so the
// tabs don't show through it.
void PaintCardSurface(gfx::Canvas& canvas,
                      const views::View& view,
                      const gfx::RectF& bounds,
                      float radius,
                      double over_tabs,
                      const std::optional<GlassLook>& look) {
  const ui::ColorProvider* const colors = view.GetColorProvider();
  if (!colors) {
    return;
  }
  if (!IsOnFrostedGlass(view)) {
    PaintSidebarCard(&canvas, bounds, radius, *colors, SidebarRowState::kActive,
                     0, /*on_glass=*/false);
    return;
  }
  if (over_tabs > 0) {
    canvas.SaveLayerAlpha(base::ClampRound<uint8_t>(over_tabs * 255));
    if (look) {
      const views::SquircleRect shape(bounds, radius);
      PaintFrostedSurface(canvas, shape, colors->GetColor(kColorZeliumSidebar),
                          *look, shape.GetPath());
    } else {
      PaintSidebarCard(&canvas, bounds, radius, *colors,
                       SidebarRowState::kActive, 0, /*on_glass=*/false);
    }
    canvas.Restore();
  }
  PaintSidebarCard(&canvas, bounds, radius, *colors, SidebarRowState::kActive,
                   0, /*on_glass=*/true);
}

// Draws a hairline inside the edge of `shape`, the artwork's.
void DrawArtEdge(gfx::Canvas& canvas,
                 const views::View& view,
                 views::SquircleRect shape) {
  constexpr float kWidth = 1.0f;
  shape.Inset(kWidth / 2);
  cc::PaintFlags edge;
  edge.setAntiAlias(true);
  edge.setStyle(cc::PaintFlags::kStroke_Style);
  edge.setStrokeWidth(kWidth);
  edge.setColor(SkColorSetA(GetCardTextColor(view), kArtEdgeAlpha));
  shape.Draw(canvas, edge);
}

// Draws the artwork of `item` in `bounds`, cropped to a square from its
// middle, or its tab's favicon on a tile without one, with a hairline inside
// its edge.
void DrawArtwork(gfx::Canvas& canvas,
                 const views::View& view,
                 const MediaItem& item,
                 const gfx::Rect& bounds) {
  const views::SquircleRect shape(gfx::RectF(bounds),
                                  GetArtRadius(bounds.width()));
  const gfx::ImageSkia& artwork = item.artwork;
  if (!artwork.isNull() && !artwork.size().IsEmpty()) {
    {
      gfx::ScopedCanvas clip(&canvas);
      canvas.ClipPath(shape.GetPath(), /*do_anti_alias=*/true);
      const int side = std::min(artwork.width(), artwork.height());
      canvas.DrawImageInt(artwork, (artwork.width() - side) / 2,
                          (artwork.height() - side) / 2, side, side, bounds.x(),
                          bounds.y(), bounds.width(), bounds.height(),
                          /*filter=*/true);
    }
    DrawArtEdge(canvas, view, shape);
    return;
  }
  cc::PaintFlags tile;
  tile.setAntiAlias(true);
  tile.setColor(SkColorSetA(GetCardTextColor(view), kArtTileAlpha));
  shape.Draw(canvas, tile);
  DrawArtEdge(canvas, view, shape);
  const ui::ColorProvider* const colors = view.GetColorProvider();
  if (item.favicon.IsEmpty() || !colors) {
    return;
  }
  const gfx::ImageSkia icon = item.favicon.Rasterize(colors);
  if (icon.isNull() || icon.size().IsEmpty()) {
    return;
  }
  // A favicon at its own size, which a row's artwork still has room for.
  const int size = bounds.width() >= kRowArtSize ? 16 : 12;
  canvas.DrawImageInt(icon, 0, 0, icon.width(), icon.height(),
                      bounds.CenterPoint().x() - size / 2,
                      bounds.CenterPoint().y() - size / 2, size, size,
                      /*filter=*/true);
}

// m:ss, or h:mm:ss with `hours`.
std::u16string FormatTime(base::TimeDelta time, bool hours) {
  const int total =
      base::saturated_cast<int>(std::max(base::TimeDelta(), time).InSeconds());
  if (hours) {
    return base::ASCIIToUTF16(base::StringPrintf(
        "%d:%02d:%02d", total / 3600, (total / 60) % 60, total % 60));
  }
  return base::ASCIIToUTF16(
      base::StringPrintf("%d:%02d", total / 60, total % 60));
}

// The times are drawn with every digit in a cell as wide as the widest one,
// as tabular figures are, so they don't wobble as they count.
float GetDigitWidth(const gfx::FontList& fonts) {
  float width = 0;
  for (char16_t digit = u'0'; digit <= u'9'; ++digit) {
    width =
        std::max(width, gfx::GetStringWidthF(std::u16string(1, digit), fonts));
  }
  return width;
}

float GetCharWidth(char16_t c, float digit_width, const gfx::FontList& fonts) {
  return base::IsAsciiDigit(c)
             ? digit_width
             : gfx::GetStringWidthF(std::u16string(1, c), fonts);
}

float GetTabularWidth(std::u16string_view text, const gfx::FontList& fonts) {
  const float digit_width = GetDigitWidth(fonts);
  float width = 0;
  for (const char16_t c : text) {
    width += GetCharWidth(c, digit_width, fonts);
  }
  return width;
}

// Draws `text` in `cell`, at its end with `align_end`.
void DrawTabular(gfx::Canvas& canvas,
                 std::u16string_view text,
                 const gfx::FontList& fonts,
                 SkColor color,
                 const gfx::RectF& cell,
                 bool align_end) {
  const float digit_width = GetDigitWidth(fonts);
  float x = align_end ? cell.right() - GetTabularWidth(text, fonts) : cell.x();
  for (const char16_t c : text) {
    const float width = GetCharWidth(c, digit_width, fonts);
    canvas.DrawStringRectWithFlags(
        std::u16string(1, c), fonts, color,
        gfx::ToEnclosingRect(gfx::RectF(x, cell.y(), width, cell.height())),
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
    x += width;
  }
}

std::unique_ptr<views::Label> CreateCardLabel() {
  auto label = std::make_unique<views::Label>();
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  label->SetElideBehavior(gfx::ELIDE_TAIL);
  label->SetAutoColorReadabilityEnabled(false);
  // The player's layer is not opaque.
  label->SetSubpixelRenderingEnabled(false);
  label->SetCanProcessEventsWithinSubtree(false);
  // The card's name has the text.
  label->GetViewAccessibility().SetIsIgnored(true);
  return label;
}

// What the cards and their controls ask of the player they are in.
class MediaPlayerHost {
 public:
  // Null while the setting is off.
  virtual MediaSessionTracker* tracker() = 0;
  // How far the cards have grown under the pointer: 0 at rest, 1 grown.
  virtual double GetExpandValue() const = 0;
  // The glass under the cards while they lie over the tabs; none on a solid
  // surface.
  virtual const std::optional<GlassLook>& glass_look() const = 0;
  // Clips out every card in front of `back` (at 1-based `depth`) using its
  // squircle shape so peeking cards tuck behind the rounded corners in front
  // of them without a flat horizontal cut or glass bleed.
  virtual void ClipCardsInFront(const views::View& back,
                                size_t depth,
                                gfx::Canvas& canvas) const = 0;
  // A control of the player took or lost the keyboard focus.
  virtual void OnControlFocusChanged() = 0;
  // The pointer came onto `view`, a card or a control of the player, or
  // moved on it.
  virtual void OnPointerAt(const views::View& view,
                           const ui::MouseEvent& event) = 0;
  // The pointer left `view`, a control of the player.
  virtual void OnPointerLeft(const views::View& view) = 0;
  // The pointer stands where it stood when the front card began to grow
  // under it: the controls that came under it take none of its clicks.
  virtual bool IsPointerHeld() const = 0;
  virtual bool IsPointerHeldAt(const views::View& view,
                               const gfx::Point& point) const = 0;

 protected:
  virtual ~MediaPlayerHost() = default;
};

// Steps a value on the frames of the compositor of the browser window, as
// views' own animations do. A member and not a base, as in window_controls.cc.
class StepDelegate : public views::AnimationDelegateViews {
 public:
  StepDelegate(views::View& view, base::RepeatingClosure on_step)
      : views::AnimationDelegateViews(&view), on_step_(std::move(on_step)) {}
  StepDelegate(const StepDelegate&) = delete;
  StepDelegate& operator=(const StepDelegate&) = delete;
  ~StepDelegate() override = default;

  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation* animation) override {
    on_step_.Run();
  }
  void AnimationEnded(const gfx::Animation* animation) override {
    on_step_.Run();
  }
  // Nothing: SpringValue::AnimateTo() cancels the spring to start it again
  // from where it is, and a step then would see it at its new target.
  void AnimationCanceled(const gfx::Animation* animation) override {}

 private:
  const base::RepeatingClosure on_step_;
};

// A value that goes to where it is sent on the strip's spring
// (PrepareStripSpring()), from wherever it is, in either direction.
class SpringValue {
 public:
  explicit SpringValue(gfx::AnimationDelegate* delegate)
      : animation_(delegate) {
    PrepareStripSpring(animation_);
  }
  SpringValue(const SpringValue&) = delete;
  SpringValue& operator=(const SpringValue&) = delete;
  ~SpringValue() = default;

  double current() const {
    if (!animation_.is_animating()) {
      return to_;
    }
    return from_ + (to_ - from_) * SpringProgress(animation_);
  }
  double target() const { return to_; }
  bool is_animating() const { return animation_.is_animating(); }

  void AnimateTo(double to) {
    if (to == to_) {
      return;
    }
    from_ = current();
    to_ = to;
    animation_.Reset(0);
    animation_.Show();
  }

 private:
  gfx::SlideAnimation animation_;
  double from_ = 0;
  double to_ = 0;
};

// A button of the player: a glyph, with a plate under the pointer as the
// buttons of the tab rows have (tab_row_buttons.h). A hero button, the front
// card's play/pause, has a round plate also at rest, which the pointer
// deepens.
class PlayerButton : public views::Button {
  METADATA_HEADER(PlayerButton, views::Button)

 public:
  PlayerButton(MediaPlayerHost& host,
               PressedCallback callback,
               int icon_size,
               bool hero = false)
      : views::Button(std::move(callback)),
        host_(host),
        icon_size_(icon_size),
        hero_(hero) {
    if (hero_) {
      views::InstallCircleHighlightPathGenerator(this);
    } else {
      views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(),
                                                    kPlateRadius);
    }
  }
  PlayerButton(const PlayerButton&) = delete;
  PlayerButton& operator=(const PlayerButton&) = delete;
  ~PlayerButton() override = default;

  void SetIcon(const gfx::VectorIcon& icon) {
    if (icon_ == &icon) {
      return;
    }
    icon_ = &icon;
    SchedulePaint();
  }

  void SetLabel(int message_id) {
    const std::u16string label = l10n_util::GetStringUTF16(message_id);
    SetTooltipText(label);
    GetViewAccessibility().SetName(label);
  }

  void SetColor(SkColor color) {
    if (color_ == color) {
      return;
    }
    color_ = color;
    SchedulePaint();
  }

  // The glyph's opacity while the button is neither under the pointer, nor
  // pressed, nor focused, nor on (SetOn()).
  void SetRestOpacity(float opacity) {
    rest_opacity_ = opacity;
    SchedulePaint();
  }

  // A toggle that is on, as mute on a muted tab, shows its glyph full.
  void SetOn(bool on) {
    if (on_ == on) {
      return;
    }
    on_ = on;
    SchedulePaint();
  }

  // views::Button:
  void StateChanged(ButtonState old_state) override {
    views::Button::StateChanged(old_state);
    SchedulePaint();
  }
  void VisibilityChanged(views::View* starting_from, bool visible) override {
    views::Button::VisibilityChanged(starting_from, visible);
    // A button revealed under a held pointer gets no mouse exit when the
    // pointer moves elsewhere. Let the first real mouse event set its hover.
    if (visible && GetState() == STATE_HOVERED && host_->IsPointerHeld()) {
      SetState(STATE_NORMAL);
    }
  }
  void OnMouseEntered(const ui::MouseEvent& event) override {
    host_->OnPointerAt(*this, event);
    views::Button::OnMouseEntered(event);
  }
  void OnMouseMoved(const ui::MouseEvent& event) override {
    host_->OnPointerAt(*this, event);
    views::Button::OnMouseMoved(event);
  }
  void OnMouseExited(const ui::MouseEvent& event) override {
    host_->OnPointerLeft(*this);
    views::Button::OnMouseExited(event);
  }
  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool hovered = IsHovered();
    const bool pressed = GetState() == STATE_PRESSED;
    cc::PaintFlags plate;
    plate.setAntiAlias(true);
    if (hero_) {
      const SkAlpha alpha = pressed   ? kHeroPressedAlpha
                            : hovered ? kHeroHoverAlpha
                                      : kHeroAlpha;
      plate.setColor(SkColorSetA(
          color_, GetEnabled()
                      ? alpha
                      : base::ClampRound<SkAlpha>(alpha * kDisabledOpacity)));
      const gfx::RectF bounds(GetLocalBounds());
      canvas->DrawCircle(bounds.CenterPoint(),
                         std::min(bounds.width(), bounds.height()) / 2, plate);
    } else if (hovered || pressed) {
      plate.setColor(
          SkColorSetA(color_, pressed ? kPlatePressedAlpha : kPlateHoverAlpha));
      views::SquircleRect(gfx::RectF(GetLocalBounds()), kPlateRadius)
          .Draw(*canvas, plate);
    }
    if (!icon_) {
      return;
    }
    gfx::ScopedCanvas scoped(canvas);
    canvas->Translate(
        gfx::Vector2d((width() - icon_size_) / 2, (height() - icon_size_) / 2));
    gfx::PaintVectorIcon(canvas, *icon_, icon_size_, GetGlyphColor());
  }
  void OnFocus() override {
    views::Button::OnFocus();
    SchedulePaint();
    host_->OnControlFocusChanged();
  }
  void OnBlur() override {
    views::Button::OnBlur();
    SchedulePaint();
    host_->OnControlFocusChanged();
  }

 private:
  // Under the pointer, unless it came under a pointer that stood still, which
  // its clicks don't reach (MediaPlayerHost::IsPointerHeld()).
  bool IsHovered() const {
    return GetState() == STATE_HOVERED && !host_->IsPointerHeld();
  }

  SkColor GetGlyphColor() const {
    if (!GetEnabled()) {
      return SkColorSetA(color_, base::ClampRound<SkAlpha>(SkColorGetA(color_) *
                                                           kDisabledOpacity));
    }
    const bool lit =
        IsHovered() || GetState() == STATE_PRESSED || HasFocus() || on_;
    return lit || rest_opacity_ >= 1.0f
               ? color_
               : FadeColor(*this, color_, rest_opacity_);
  }

  const raw_ref<MediaPlayerHost> host_;
  const int icon_size_;
  const bool hero_;
  raw_ptr<const gfx::VectorIcon> icon_ = nullptr;
  SkColor color_ = SK_ColorBLACK;
  float rest_opacity_ = 1.0f;
  bool on_ = false;
};

BEGIN_METADATA(PlayerButton)
END_METADATA

// The grown card's middle row: a bar that seeks across the card's inner
// width, and under its ends the time played and the track's length. Its
// bounds reach kKnobRadius past the bar's ends, so that the knob shows whole
// there. It runs left to right also in a right-to-left window, as media
// controls do. A seek moves playback and does nothing else: a paused track
// stays paused (MediaSessionTracker::SeekTo()).
class MediaProgress : public views::View {
  METADATA_HEADER(MediaProgress, views::View)

 public:
  // `seek` moves playback of the session given to it.
  using SeekCallback =
      base::RepeatingCallback<void(const base::UnguessableToken&,
                                   base::TimeDelta)>;

  MediaProgress(MediaPlayerHost& host, SeekCallback seek)
      : host_(host),
        seek_(std::move(seek)),
        fonts_(GetCardFont(kTimeFontSize, gfx::Font::Weight::MEDIUM)) {
    GetViewAccessibility().SetRole(ax::mojom::Role::kSlider);
    GetViewAccessibility().SetName(l10n_util::GetStringUTF16(
        IDS_MEDIA_MESSAGE_CENTER_MEDIA_NOTIFICATION_TIME_SCRUBBER));
    SetFocusBehavior(FocusBehavior::NEVER);
  }
  MediaProgress(const MediaProgress&) = delete;
  MediaProgress& operator=(const MediaProgress&) = delete;
  ~MediaProgress() override = default;

  bool dragging() const { return dragging_; }

  // The position of the session `id`, which `playing` or not, seeks with
  // `can_seek`. Another session than the one a drag started on ends the
  // drag: its seek is never the new one's.
  void SetPosition(const base::UnguessableToken& id,
                   const std::optional<media_session::MediaPosition>& position,
                   bool playing,
                   bool can_seek) {
    if (id != session_id_) {
      session_id_ = id;
      CancelSeek();
    } else if (position != position_ && !dragging_) {
      seek_hold_.Stop();
      shown_seek_.reset();
    }
    position_ = position;
    playing_ = playing;
    can_seek_ = can_seek;
    if (!can_seek_) {
      CancelSeek();
    }
    SetFocusBehavior(can_seek_ ? FocusBehavior::ALWAYS : FocusBehavior::NEVER);
    GetViewAccessibility().SetValue(GetAccessibleValue());
    SchedulePaint();
  }

  void SetColor(SkColor color) {
    if (color_ == color) {
      return;
    }
    color_ = color;
    SchedulePaint();
  }

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override {
    const base::TimeDelta duration = GetDuration();
    if (!duration.is_positive()) {
      return;
    }
    // The times on their line under the bar's ends, drawn as tall as their
    // font needs, centered on the line, so that no glyph is cut.
    const bool hours = duration >= base::Hours(1);
    const int times_height = std::max(kTimeLineHeight, fonts_.GetHeight());
    const gfx::RectF times(
        kKnobRadius,
        kTrackBandHeight + kTimesGap - (times_height - kTimeLineHeight) / 2,
        std::max(0, width() - 2 * kKnobRadius), times_height);
    const SkColor faded = FadeColor(*this, color_, kTimeOpacity);
    DrawTabular(*canvas, FormatTime(GetShownPosition(), hours), fonts_, faded,
                times, /*align_end=*/false);
    DrawTabular(*canvas, FormatTime(duration, hours), fonts_, faded, times,
                /*align_end=*/true);

    const gfx::RectF bar = GetBarBounds();
    if (bar.IsEmpty()) {
      return;
    }
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(SkColorSetA(color_, kTrackAlpha));
    canvas->DrawRoundRect(bar, kTrackHeight / 2, flags);
    const float filled = bar.width() * GetFraction();
    flags.setColor(color_);
    if (filled > 0) {
      canvas->DrawRoundRect(
          gfx::RectF(bar.x(), bar.y(), std::max(filled, kTrackHeight),
                     bar.height()),
          kTrackHeight / 2, flags);
    }
    if (can_seek_ && (hovered_ || dragging_ || HasFocus())) {
      canvas->DrawCircle(gfx::PointF(bar.x() + filled, bar.CenterPoint().y()),
                         kKnobRadius, flags);
    }
  }
  bool OnMousePressed(const ui::MouseEvent& event) override {
    if (!can_seek_ || !event.IsOnlyLeftMouseButton() ||
        GetBarBounds().IsEmpty() || !IsInTrackBand(event.location())) {
      // On the times a press is the card's, which takes none outside its
      // header (FrontCard::GoesToTab()).
      return false;
    }
    dragging_ = true;
    drag_session_id_ = session_id_;
    seek_hold_.Stop();
    shown_seek_ = GetTimeAt(event.x());
    SchedulePaint();
    return true;
  }
  bool OnMouseDragged(const ui::MouseEvent& event) override {
    if (!dragging_) {
      return false;
    }
    shown_seek_ = GetTimeAt(event.x());
    SchedulePaint();
    return true;
  }
  void OnMouseReleased(const ui::MouseEvent& event) override {
    if (!dragging_) {
      return;
    }
    dragging_ = false;
    if (drag_session_id_ != session_id_) {
      CancelSeek();
      return;
    }
    Seek(GetTimeAt(event.x()));
  }
  void OnMouseCaptureLost() override {
    if (!dragging_) {
      return;
    }
    dragging_ = false;
    shown_seek_.reset();
    SchedulePaint();
  }
  void OnMouseEntered(const ui::MouseEvent& event) override {
    host_->OnPointerAt(*this, event);
    SetHovered(IsInTrackBand(event.location()));
  }
  void OnMouseMoved(const ui::MouseEvent& event) override {
    host_->OnPointerAt(*this, event);
    SetHovered(IsInTrackBand(event.location()));
  }
  void OnMouseExited(const ui::MouseEvent& event) override {
    SetHovered(false);
  }
  bool OnKeyPressed(const ui::KeyEvent& event) override {
    if (!can_seek_) {
      return false;
    }
    switch (event.key_code()) {
      case ui::VKEY_LEFT:
        SeekBy(-kKeyboardSeekStep);
        return true;
      case ui::VKEY_RIGHT:
        SeekBy(kKeyboardSeekStep);
        return true;
      default:
        return false;
    }
  }
  bool HandleAccessibleAction(const ui::AXActionData& action_data) override {
    if (can_seek_ && action_data.action == ax::mojom::Action::kIncrement) {
      SeekBy(kKeyboardSeekStep);
      return true;
    }
    if (can_seek_ && action_data.action == ax::mojom::Action::kDecrement) {
      SeekBy(-kKeyboardSeekStep);
      return true;
    }
    return views::View::HandleAccessibleAction(action_data);
  }
  void OnFocus() override {
    views::View::OnFocus();
    SchedulePaint();
    host_->OnControlFocusChanged();
  }
  void OnBlur() override {
    views::View::OnBlur();
    SchedulePaint();
    host_->OnControlFocusChanged();
  }

 private:
  base::TimeDelta GetDuration() const {
    return HasSeekableDuration(position_) ? position_->duration()
                                          : base::TimeDelta();
  }

  // Where the seek being made, or the last one, is, else where playback is
  // now.
  base::TimeDelta GetShownPosition() const {
    if (shown_seek_) {
      return *shown_seek_;
    }
    if (!position_) {
      return base::TimeDelta();
    }
    // Paused, where it was last said to be, never run on.
    return std::clamp(
        playing_ ? position_->GetPosition()
                 : position_->GetPositionAtTime(position_->last_updated_time()),
        base::TimeDelta(), GetDuration());
  }

  double GetFraction() const {
    const base::TimeDelta duration = GetDuration();
    if (!duration.is_positive()) {
      return 0;
    }
    return std::clamp(GetShownPosition() / duration, 0.0, 1.0);
  }

  // The bar, across the card's inner width, in the middle of its band at
  // the top.
  gfx::RectF GetBarBounds() const {
    const float bar_width = width() - 2 * kKnobRadius;
    if (bar_width <= 0) {
      return gfx::RectF();
    }
    return gfx::RectF(kKnobRadius, (kTrackBandHeight - kTrackHeight) / 2,
                      bar_width, kTrackHeight);
  }

  // Presses seek, and the knob shows, on the bar's band and the gap below
  // it, not on the times.
  bool IsInTrackBand(const gfx::Point& p) const {
    return p.y() < kTrackBandHeight + kTimesGap;
  }

  void SetHovered(bool hovered) {
    if (hovered_ == hovered) {
      return;
    }
    hovered_ = hovered;
    SchedulePaint();
  }

  base::TimeDelta GetTimeAt(int x) const {
    const gfx::RectF bar = GetBarBounds();
    if (bar.IsEmpty()) {
      return base::TimeDelta();
    }
    return base::Seconds(GetDuration().InSecondsF() *
                         std::clamp((x - bar.x()) / bar.width(), 0.0f, 1.0f));
  }

  void SeekBy(base::TimeDelta step) {
    Seek(std::clamp(GetShownPosition() + step, base::TimeDelta(),
                    GetDuration()));
  }

  void Seek(base::TimeDelta time) {
    shown_seek_ = time;
    seek_.Run(session_id_, time);
    seek_hold_.Start(FROM_HERE, kSeekHold,
                     base::BindOnce(
                         [](MediaProgress* progress) {
                           progress->shown_seek_.reset();
                           progress->SchedulePaint();
                         },
                         base::Unretained(this)));
    GetViewAccessibility().SetValue(GetAccessibleValue());
    SchedulePaint();
  }

  // A drag, or the seek last shown, ends without moving playback.
  void CancelSeek() {
    dragging_ = false;
    drag_session_id_ = base::UnguessableToken();
    seek_hold_.Stop();
    shown_seek_.reset();
    SchedulePaint();
  }

  std::u16string GetAccessibleValue() const {
    const base::TimeDelta duration = GetDuration();
    const bool hours = duration >= base::Hours(1);
    return FormatTime(GetShownPosition(), hours) + u" / " +
           FormatTime(duration, hours);
  }

  const raw_ref<MediaPlayerHost> host_;
  const SeekCallback seek_;
  const gfx::FontList fonts_;
  // The session shown, and the one a drag started on.
  base::UnguessableToken session_id_;
  base::UnguessableToken drag_session_id_;
  // Where playback is; still while the session is paused
  // (MediaPositionKeeper).
  std::optional<media_session::MediaPosition> position_;
  bool playing_ = false;
  bool can_seek_ = false;
  std::optional<base::TimeDelta> shown_seek_;
  bool dragging_ = false;
  bool hovered_ = false;
  base::OneShotTimer seek_hold_;
  SkColor color_ = SK_ColorBLACK;
};

BEGIN_METADATA(MediaProgress)
END_METADATA

// The grown card's bottom row, in x from the card's left edge as it is drawn,
// in either direction.
struct TransportRow {
  int mute_x = 0;
  int pip_x = 0;
  int previous_x = 0;
  int play_x = 0;
  int next_x = 0;
  bool mute = false;
  bool pip = false;
  bool previous = false;
  bool next = false;
};

// The bottom row of a grown card `width` wide, `mirrored` in a right-to-left
// window. Mute is at the row's start and picture-in-picture at its end, their
// glyphs on the card's padding. Previous, play/pause and next keep that order
// in either direction, as media controls do, kTransportGap apart in the
// middle of the card, where picture-in-picture shows if they clear it and
// mute. Where they don't, picture-in-picture goes first, and they move from
// the middle only as far as clears mute, closer together down to
// kMinTransportGap where they must, the last of them on the card's padding
// (its glyph, or play/pause's plate) at most. A card short even of that drops
// previous, then next. Nothing is ever on another row: the narrowest strip's
// card (144 DIP) has mute, previous, play/pause and next kTransportGap apart
// across its inner width, and one of 176 DIP and wider has them all in their
// places.
TransportRow LayOutTransportRow(int width,
                                const MediaItem& item,
                                bool mirrored) {
  TransportRow row;
  const int start_x = kUtilityInset;
  const int end_x = width - kUtilityInset - kButtonSize;
  row.mute_x = mirrored ? end_x : start_x;
  row.pip_x = mirrored ? start_x : end_x;
  // Puts previous, play/pause and next as near the card's middle as they
  // go: in the middle only with `centered`, and with picture-in-picture
  // with `pip`, else clear of mute alone. False where they don't fit.
  const auto place = [&](bool previous, bool next, bool pip, bool centered,
                         int gap) {
    const int cluster = (previous ? kButtonSize + gap : 0) + kHeroSize +
                        (next ? gap + kButtonSize : 0);
    // Where the cluster may lie, as drawn.
    int left = 0;
    int right = width;
    if (mirrored) {
      left = pip ? row.pip_x + kButtonSize + kUtilityClearance
                 : (previous ? kUtilityInset : kPadX);
      right = row.mute_x - kUtilityClearance;
    } else {
      left = row.mute_x + kButtonSize + kUtilityClearance;
      right = pip ? row.pip_x - kUtilityClearance
                  : width - (next ? kUtilityInset : kPadX);
    }
    const int middle = (width - cluster) / 2;
    if (centered ? middle < left || middle + cluster > right
                 : cluster > right - left) {
      return false;
    }
    row.pip = pip;
    row.previous = previous;
    row.next = next;
    row.previous_x = std::clamp(middle, left, right - cluster);
    row.play_x = row.previous_x + (previous ? kButtonSize + gap : 0);
    row.next_x = row.play_x + kHeroSize + gap;
    return true;
  };
  row.mute = true;
  if (item.can_picture_in_picture &&
      place(item.can_previous, item.can_next, /*pip=*/true, /*centered=*/true,
            kTransportGap)) {
    return row;
  }
  // Previous goes before next, which mini players keep where they have one.
  for (const bool previous : {item.can_previous, false}) {
    for (int gap = kTransportGap; gap >= kMinTransportGap; --gap) {
      if (place(previous, item.can_next, /*pip=*/false, /*centered=*/false,
                gap)) {
        return row;
      }
    }
  }
  if (place(/*previous=*/false, /*next=*/false, /*pip=*/false,
            /*centered=*/false, kTransportGap)) {
    return row;
  }
  // Play/pause alone in the middle, in a card too narrow for mute beside it,
  // which the strip never gives one.
  row.mute = false;
  row.play_x = (width - kHeroSize) / 2;
  return row;
}

// The card of the session in front: a click on it goes to its tab. Grown, a
// click on its header does, and the rows below it are the controls': a click
// between two buttons does nothing.
class FrontCard : public views::Button, public views::ViewTargeterDelegate {
  METADATA_HEADER(FrontCard, views::Button)

 public:
  explicit FrontCard(MediaPlayerHost& host)
      : views::Button(base::BindRepeating(&FrontCard::RunAction,
                                          base::Unretained(this),
                                          &MediaSessionTracker::ShowTab)),
        host_(host) {
    SetTooltipText(
        l10n_util::GetStringUTF16(IDS_GLOBAL_MEDIA_CONTROLS_BACK_TO_TAB));
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(),
                                                  GetCardRadius());
    SetEventTargeter(std::make_unique<views::ViewTargeter>(this));
    title_ = AddChildView(CreateCardLabel());
    title_->SetFontList(
        GetCardFont(kTitleFontSize, gfx::Font::Weight::SEMIBOLD));
    title_->SetLineHeight(kTitleLineHeight);
    subtitle_ = AddChildView(CreateCardLabel());
    subtitle_->SetFontList(
        GetCardFont(kSubtitleFontSize, gfx::Font::Weight::NORMAL));
    subtitle_->SetLineHeight(kSubtitleLineHeight);

    // The children in the order the focus goes through them, top to bottom
    // and left to right: close at the header's end, the bar, then the
    // bottom row.
    close_ =
        AddButton(&MediaSessionTracker::Dismiss, kCloseSize, kCloseIconSize);
    close_->SetIcon(views::GetMenuVectorIcon(views::MenuIcon::kX));
    close_->SetLabel(IDS_GLOBAL_MEDIA_CONTROLS_DISMISS_ICON_TOOLTIP_TEXT);
    close_->SetRestOpacity(kCloseRestOpacity);
    progress_ = AddChildView(std::make_unique<MediaProgress>(
        host, base::BindRepeating(&FrontCard::SeekTo, base::Unretained(this))));
    mute_ = AddButton(&MediaSessionTracker::ToggleMute, kButtonSize, kIconSize);
    mute_->SetRestOpacity(kUtilityRestOpacity);
    previous_ =
        AddButton(&MediaSessionTracker::PreviousTrack, kButtonSize, kIconSize);
    previous_->SetIcon(kMediaPreviousIcon);
    previous_->SetLabel(
        IDS_MEDIA_MESSAGE_CENTER_MEDIA_NOTIFICATION_ACTION_PREVIOUS_TRACK);
    play_ = AddButton(&MediaSessionTracker::TogglePlayPause, kHeroSize,
                      kHeroIconSize, /*hero=*/true);
    next_ = AddButton(&MediaSessionTracker::NextTrack, kButtonSize, kIconSize);
    next_->SetIcon(kMediaNextIcon);
    next_->SetLabel(
        IDS_MEDIA_MESSAGE_CENTER_MEDIA_NOTIFICATION_ACTION_NEXT_TRACK);
    pip_ = AddButton(&MediaSessionTracker::TogglePictureInPicture, kButtonSize,
                     kIconSize);
    pip_->SetIcon(views::GetMenuVectorIcon(views::MenuIcon::kPictureInPicture));
    pip_->SetRestOpacity(kUtilityRestOpacity);
    UpdateControls();
  }
  FrontCard(const FrontCard&) = delete;
  FrontCard& operator=(const FrontCard&) = delete;
  ~FrontCard() override = default;

  const MediaItem& item() const { return item_; }
  MediaProgress* progress() { return progress_; }
  const views::View* play_button() const { return play_; }

  void SetItem(const MediaItem& item) {
    item_ = item;
    title_->SetText(item.title);
    subtitle_->SetText(item.subtitle);
    subtitle_->SetVisible(!item.subtitle.empty());
    GetViewAccessibility().SetName(item.title);
    if (item.subtitle.empty()) {
      GetViewAccessibility().RemoveDescription();
    } else {
      GetViewAccessibility().SetDescription(item.subtitle);
    }
    play_->SetIcon(item.playing ? kMediaPauseIcon : kMediaPlayIcon);
    play_->SetLabel(
        item.playing ? IDS_MEDIA_MESSAGE_CENTER_MEDIA_NOTIFICATION_ACTION_PAUSE
                     : IDS_MEDIA_MESSAGE_CENTER_MEDIA_NOTIFICATION_ACTION_PLAY);
    mute_->SetIcon(views::GetMenuVectorIcon(
        item.muted ? views::MenuIcon::kVolumeX : views::MenuIcon::kVolume));
    mute_->SetLabel(
        item.muted ? IDS_MEDIA_MESSAGE_CENTER_MEDIA_NOTIFICATION_ACTION_UNMUTE
                   : IDS_MEDIA_MESSAGE_CENTER_MEDIA_NOTIFICATION_ACTION_MUTE);
    mute_->SetOn(item.muted);
    pip_->SetOn(item.in_picture_in_picture);
    pip_->SetLabel(
        item.in_picture_in_picture
            ? IDS_MEDIA_MESSAGE_CENTER_MEDIA_NOTIFICATION_ACTION_EXIT_PIP
            : IDS_MEDIA_MESSAGE_CENTER_MEDIA_NOTIFICATION_ACTION_ENTER_PIP);
    // A muted tab's session takes no command but to unmute, and to close.
    for (PlayerButton* const button : {previous_, play_, next_, pip_}) {
      button->SetEnabled(item.controllable);
    }
    progress_->SetPosition(item.id, item.position, item.playing,
                           item.can_seek && item.controllable);
    UpdateControls();
    InvalidateLayout();
    SchedulePaint();
  }

  // The controls of the grown card show or hide.
  void SetDetailsShown(bool shown) {
    if (details_ == shown) {
      return;
    }
    details_ = shown;
    UpdateControls();
  }

  // As tall as the card grows: with the bar only for a track with a length.
  int GetExpandedHeight() const {
    return HasSeekableDuration(item_.position) ? kExpandedHeight
                                               : kExpandedHeightWithoutProgress;
  }

  void UpdateColors() {
    const SkColor text = GetCardTextColor(*this);
    title_->SetEnabledColor(text);
    subtitle_->SetEnabledColor(GetCardMutedColor(*this));
    for (PlayerButton* const button :
         {close_, mute_, previous_, play_, next_, pip_}) {
      button->SetColor(text);
    }
    progress_->SetColor(text);
    SchedulePaint();
  }

  // The buttons look under the pointer again, or no longer, as the pointer
  // is held or let go (MediaPlayerHost::IsPointerHeld()).
  void SchedulePaintControls() {
    for (PlayerButton* const button :
         {close_, mute_, previous_, play_, next_, pip_}) {
      button->SchedulePaint();
    }
  }

  // views::Button:
  void Layout(PassKey) override {
    const double expand = host_->GetExpandValue();
    const int w = width();
    const int h = height();
    // Play/pause slides from the end of the card at rest into its place in
    // the bottom row, and the title gives up the room of close, by the time
    // the controls around them show.
    const double slide = std::min(1.0, expand / kFrontDetailsFrom);

    // The header, at the card's top as it rises: the title and the artist,
    // one lockup centered on the artwork, and close at its end.
    const int lockup_height =
        kTitleLineHeight +
        (subtitle_->GetVisible() ? kTitleSubtitleGap + kSubtitleLineHeight : 0);
    const int text_y = kPadY + (kArtSize - lockup_height) / 2;
    const int close_x = w - kCloseInset - kCloseSize;
    const int text_width =
        std::max(0, gfx::Tween::IntValueBetween(
                        slide, w - kPadX - kHeroSize - kTextEndGap - kTextX,
                        close_x - kCloseGap - kTextX));
    PlaceLine(*title_, kTextX, text_y, text_width, kTitleLineHeight);
    PlaceLine(*subtitle_, kTextX, text_y + kTitleLineHeight + kTitleSubtitleGap,
              text_width, kSubtitleLineHeight);
    close_->SetBounds(close_x, kCloseY, kCloseSize, kCloseSize);

    // The bar and the bottom row, from the card's bottom, where they are in
    // the grown card. Their x are as they are drawn; SetBounds() mirrors.
    progress_->SetBounds(
        kPadX - kKnobRadius, h - (kExpandedHeight - kProgressTop),
        std::max(0, w - 2 * (kPadX - kKnobRadius)), kProgressHeight);
    const TransportRow row = LayOutTransportRow(w, item_, GetMirrored());
    const int row_y = h - kPadY - kTransportHeight;
    const int rest_play_x = GetMirrored() ? kPadX : w - kPadX - kHeroSize;
    play_->SetBounds(
        GetMirroredXWithWidthInView(
            gfx::Tween::IntValueBetween(slide, rest_play_x, row.play_x),
            kHeroSize),
        gfx::Tween::IntValueBetween(slide, (kRestHeight - kHeroSize) / 2,
                                    row_y),
        kHeroSize, kHeroSize);
    const int button_y = row_y + (kTransportHeight - kButtonSize) / 2;
    for (const auto [button, x] :
         std::initializer_list<std::pair<PlayerButton*, int>>{
             {mute_, row.mute_x},
             {previous_, row.previous_x},
             {next_, row.next_x},
             {pip_, row.pip_x}}) {
      button->SetBounds(GetMirroredXWithWidthInView(x, kButtonSize), button_y,
                        kButtonSize, kButtonSize);
    }
  }
  // "Back to tab" where a click goes to the tab: the header, the whole card
  // while it shows no controls; none between the buttons below the header.
  std::u16string GetRenderedTooltipText(const gfx::Point& p) const override {
    return GoesToTab(p) ? views::Button::GetRenderedTooltipText(p)
                        : std::u16string();
  }
  views::View* GetTooltipHandlerForPoint(const gfx::Point& point) override {
    if (host_->IsPointerHeldAt(*this, point)) {
      return HitTestPoint(point) ? this : nullptr;
    }
    return views::Button::GetTooltipHandlerForPoint(point);
  }
  bool IsTriggerableEvent(const ui::Event& event) override {
    if (event.IsLocatedEvent() &&
        !GoesToTab(gfx::ToFlooredPoint(event.AsLocatedEvent()->location_f()))) {
      return false;
    }
    return views::Button::IsTriggerableEvent(event);
  }
  void PaintButtonContents(gfx::Canvas* canvas) override {
    PaintCardSurface(*canvas, *this, gfx::RectF(GetLocalBounds()),
                     GetCardRadius(), host_->GetExpandValue(),
                     host_->glass_look());
    DrawArtwork(*canvas, *this, item_,
                GetMirroredRect(gfx::Rect(kPadX, kPadY, kArtSize, kArtSize)));
  }
  void OnThemeChanged() override {
    views::Button::OnThemeChanged();
    UpdateColors();
  }
  void OnBoundsChanged(const gfx::Rect& previous_bounds) override {
    views::Button::OnBoundsChanged(previous_bounds);
    if (previous_bounds.width() == width()) {
      return;
    }
    // The bottom row's buttons show where there is room: once the layout
    // that gave the card its width is over.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&FrontCard::UpdateControls, weak_factory_.GetWeakPtr()));
  }
  void OnMouseEntered(const ui::MouseEvent& event) override {
    host_->OnPointerAt(*this, event);
    views::Button::OnMouseEntered(event);
  }
  void OnMouseMoved(const ui::MouseEvent& event) override {
    host_->OnPointerAt(*this, event);
    views::Button::OnMouseMoved(event);
  }
  void OnFocus() override {
    views::Button::OnFocus();
    host_->OnControlFocusChanged();
  }
  void OnBlur() override {
    views::Button::OnBlur();
    host_->OnControlFocusChanged();
  }

  // views::ViewTargeterDelegate:
  // While the pointer stands where it stood when the card began to grow, the
  // card takes its events, and a click there goes to the tab as it did at
  // rest, not to the control that came under the pointer.
  views::View* TargetForRect(views::View* root,
                             const gfx::Rect& rect) override {
    if (host_->IsPointerHeldAt(*this, rect.CenterPoint())) {
      return this;
    }
    return views::ViewTargeterDelegate::TargetForRect(root, rect);
  }

 private:
  PlayerButton* AddButton(
      void (MediaSessionTracker::*action)(const base::UnguessableToken&),
      int size,
      int icon_size,
      bool hero = false) {
    auto button = std::make_unique<PlayerButton>(
        *host_,
        base::BindRepeating(&FrontCard::RunAction, base::Unretained(this),
                            action),
        icon_size, hero);
    button->SetSize(gfx::Size(size, size));
    return AddChildView(std::move(button));
  }

  void RunAction(
      void (MediaSessionTracker::*action)(const base::UnguessableToken&)) {
    if (MediaSessionTracker* const tracker = host_->tracker()) {
      (tracker->*action)(item_.id);
    }
  }

  // Where a click goes to the tab: the whole card at rest, and while the
  // pointer is held; grown, its header.
  bool GoesToTab(const gfx::Point& p) const {
    return !details_ || host_->IsPointerHeldAt(*this, p) ||
           p.y() < kHeaderHeight;
  }

  void SeekTo(const base::UnguessableToken& id, base::TimeDelta time) {
    MediaSessionTracker* const tracker = host_->tracker();
    if (tracker && id == item_.id) {
      tracker->SeekTo(id, time);
    }
  }

  // At rest play/pause alone shows; grown, close, the bar of a track with a
  // length and the bottom row's buttons, those it has room for.
  void UpdateControls() {
    const TransportRow row = LayOutTransportRow(width(), item_, GetMirrored());
    close_->SetVisible(details_);
    progress_->SetVisible(details_ && HasSeekableDuration(item_.position));
    mute_->SetVisible(details_ && row.mute);
    previous_->SetVisible(details_ && row.previous);
    next_->SetVisible(details_ && row.next);
    pip_->SetVisible(details_ && row.pip);
    InvalidateLayout();
  }

  const raw_ref<MediaPlayerHost> host_;
  MediaItem item_;
  bool details_ = false;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::Label> subtitle_ = nullptr;
  raw_ptr<PlayerButton> close_ = nullptr;
  raw_ptr<MediaProgress> progress_ = nullptr;
  raw_ptr<PlayerButton> mute_ = nullptr;
  raw_ptr<PlayerButton> previous_ = nullptr;
  raw_ptr<PlayerButton> play_ = nullptr;
  raw_ptr<PlayerButton> next_ = nullptr;
  raw_ptr<PlayerButton> pip_ = nullptr;
  base::WeakPtrFactory<FrontCard> weak_factory_{this};
};

BEGIN_METADATA(FrontCard)
END_METADATA

// The card of a session behind the front one, `depth` back: a sliver above
// the front card at rest, a row of its own above it under the pointer, with
// its artwork, its title, play/pause and close. A click goes to its tab.
class BackCard : public views::Button {
  METADATA_HEADER(BackCard, views::Button)

 public:
  BackCard(MediaPlayerHost& host, size_t depth)
      : views::Button(base::BindRepeating(&BackCard::RunAction,
                                          base::Unretained(this),
                                          &MediaSessionTracker::ShowTab)),
        host_(host),
        depth_(depth) {
    CHECK_GE(depth_, 1u);
    CHECK_LE(depth_, kMaxBack);
    SetTooltipText(
        l10n_util::GetStringUTF16(IDS_GLOBAL_MEDIA_CONTROLS_BACK_TO_TAB));
    views::InstallRoundRectHighlightPathGenerator(
        this, gfx::Insets(), GetVerticalTabRowCornerRadius());
    title_ = AddChildView(CreateCardLabel());
    title_->SetFontList(GetCardFont(kTitleFontSize, gfx::Font::Weight::MEDIUM));
    title_->SetLineHeight(kRowTitleLineHeight);
    play_ = AddButton(&MediaSessionTracker::TogglePlayPause);
    play_->SetRestOpacity(kRowPlayRestOpacity);
    close_ = AddButton(&MediaSessionTracker::Dismiss);
    close_->SetIcon(views::GetMenuVectorIcon(views::MenuIcon::kX));
    close_->SetLabel(IDS_GLOBAL_MEDIA_CONTROLS_DISMISS_ICON_TOOLTIP_TEXT);
    close_->SetRestOpacity(kRowCloseRestOpacity);
    UpdateControls();
  }
  BackCard(const BackCard&) = delete;
  BackCard& operator=(const BackCard&) = delete;
  ~BackCard() override = default;

  void SetItem(const MediaItem& item) {
    item_ = item;
    title_->SetText(item.title);
    GetViewAccessibility().SetName(item.title);
    play_->SetIcon(item.playing ? kMediaPauseIcon : kMediaPlayIcon);
    play_->SetLabel(
        item.playing ? IDS_MEDIA_MESSAGE_CENTER_MEDIA_NOTIFICATION_ACTION_PAUSE
                     : IDS_MEDIA_MESSAGE_CENTER_MEDIA_NOTIFICATION_ACTION_PLAY);
    play_->SetEnabled(item.controllable);
    SchedulePaint();
  }

  void SetDetailsShown(bool shown) {
    if (details_ == shown) {
      return;
    }
    details_ = shown;
    UpdateControls();
  }

  void UpdateColors() {
    const SkColor text = GetCardTextColor(*this);
    title_->SetEnabledColor(text);
    play_->SetColor(text);
    close_->SetColor(text);
    SchedulePaint();
  }

  // views::Button:
  void Layout(PassKey) override {
    const int w = width();
    // On the front card's padding: the artwork in a column with the front
    // card's, and the close button's glyph ending where the front card's
    // does.
    const int button_y = (kRowHeight - kRowButtonSize) / 2;
    close_->SetBounds(w - kPadX - (kRowButtonSize + kRowIconSize) / 2, button_y,
                      kRowButtonSize, kRowButtonSize);
    play_->SetBounds(close_->x() - kRowButtonSpacing - kRowButtonSize, button_y,
                     kRowButtonSize, kRowButtonSize);
    const int text_x = kPadX + kRowArtSize + kTextGap;
    PlaceLine(*title_, text_x, (kRowHeight - kRowTitleLineHeight) / 2,
              play_->x() - 4 - text_x, kRowTitleLineHeight);
  }
  void PaintButtonContents(gfx::Canvas* canvas) override {
    const double expand = host_->GetExpandValue();
    gfx::ScopedCanvas scoped(canvas);
    host_->ClipCardsInFront(*this, depth_, *canvas);
    canvas->SaveLayerAlpha(base::ClampRound<uint8_t>(
        gfx::Tween::DoubleValueBetween(expand, kPeekOpacities.at(depth_ - 1),
                                       1.0) *
        255));
    PaintCardSurface(*canvas, *this, gfx::RectF(GetLocalBounds()),
                     GetBackCardRadius(depth_ - 1, expand), expand,
                     host_->glass_look());
    if (details_) {
      DrawArtwork(
          *canvas, *this, item_,
          GetMirroredRect(gfx::Rect(kPadX, (kRowHeight - kRowArtSize) / 2,
                                    kRowArtSize, kRowArtSize)));
    }
    canvas->Restore();
  }
  void OnThemeChanged() override {
    views::Button::OnThemeChanged();
    UpdateColors();
  }
  void OnMouseEntered(const ui::MouseEvent& event) override {
    host_->OnPointerAt(*this, event);
    views::Button::OnMouseEntered(event);
  }
  void OnMouseMoved(const ui::MouseEvent& event) override {
    host_->OnPointerAt(*this, event);
    views::Button::OnMouseMoved(event);
  }
  void OnFocus() override {
    views::Button::OnFocus();
    host_->OnControlFocusChanged();
  }
  void OnBlur() override {
    views::Button::OnBlur();
    host_->OnControlFocusChanged();
  }

 private:
  PlayerButton* AddButton(
      void (MediaSessionTracker::*action)(const base::UnguessableToken&)) {
    auto button = std::make_unique<PlayerButton>(
        *host_,
        base::BindRepeating(&BackCard::RunAction, base::Unretained(this),
                            action),
        kRowIconSize);
    button->SetSize(gfx::Size(kRowButtonSize, kRowButtonSize));
    return AddChildView(std::move(button));
  }

  void RunAction(
      void (MediaSessionTracker::*action)(const base::UnguessableToken&)) {
    if (MediaSessionTracker* const tracker = host_->tracker()) {
      (tracker->*action)(item_.id);
    }
  }

  void UpdateControls() {
    title_->SetVisible(details_);
    play_->SetVisible(details_);
    close_->SetVisible(details_);
    SchedulePaint();
  }

  const raw_ref<MediaPlayerHost> host_;
  const size_t depth_;
  MediaItem item_;
  bool details_ = false;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<PlayerButton> play_ = nullptr;
  raw_ptr<PlayerButton> close_ = nullptr;
};

BEGIN_METADATA(BackCard)
END_METADATA

class SidebarMediaPlayer : public views::View,
                           public views::ViewTargeterDelegate,
                           public MediaPlayerHost {
  METADATA_HEADER(SidebarMediaPlayer, views::View)

 public:
  SidebarMediaPlayer(views::View* region, BrowserView& browser_view)
      : region_(region), browser_view_(browser_view) {
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
    // The cards grow over the tabs within the player's bounds, which reach
    // no higher than the tabs' room.
    SetClipLayerToVisibleBounds(true);
    SetNotifyEnterExitOnChild(true);
    SetEventTargeter(std::make_unique<views::ViewTargeter>(this));
    GetViewAccessibility().SetRole(ax::mojom::Role::kGroup);
    GetViewAccessibility().SetName(l10n_util::GetStringUTF16(
        IDS_MEDIA_MESSAGE_CENTER_MEDIA_NOTIFICATION_ACCESSIBLE_NAME));
    GetViewAccessibility().SetIsIgnored(true);

    // The furthest back first, so the front card is over the others.
    for (size_t depth = kMaxBack; depth > 0; --depth) {
      back_.at(depth - 1) =
          AddChildView(std::make_unique<BackCard>(*this, depth));
      back_.at(depth - 1)->SetVisible(false);
    }
    front_ = AddChildView(std::make_unique<FrontCard>(*this));
    front_->SetVisible(false);

    SetOnGlassChanged(*this,
                      base::BindRepeating(&SidebarMediaPlayer::OnGlassChanged,
                                          base::Unretained(this)));
    prefs_.Init(browser_view.GetProfile()->GetPrefs());
    prefs_.Add(kMediaPlayerPref,
               base::BindRepeating(&SidebarMediaPlayer::OnPrefChanged,
                                   base::Unretained(this)));
    OnPrefChanged();
  }
  SidebarMediaPlayer(const SidebarMediaPlayer&) = delete;
  SidebarMediaPlayer& operator=(const SidebarMediaPlayer&) = delete;
  ~SidebarMediaPlayer() override = default;

  int GetReservedHeight() const {
    return base::ClampRound(reserved_.current());
  }

  // MediaPlayerHost:
  MediaSessionTracker* tracker() override { return tracker_.get(); }
  double GetExpandValue() const override {
    return std::clamp(expand_.current(), 0.0, 1.0);
  }
  const std::optional<GlassLook>& glass_look() const override {
    return glass_look_;
  }
  void ClipCardsInFront(const views::View& back,
                        size_t depth,
                        gfx::Canvas& canvas) const override {
    const double expand = GetExpandValue();
    const gfx::Vector2d offset = -back.GetMirroredBounds().OffsetFromOrigin();
    const auto clip_out = [&](const gfx::Rect& card, float radius) {
      gfx::RectF local(card);
      local.Offset(offset);
      canvas.ClipPath(views::SquircleRect(local, radius).GetPath(),
                      /*do_anti_alias=*/true, SkClipOp::kDifference);
    };
    if (front_->GetVisible()) {
      clip_out(front_->GetMirroredBounds(), GetCardRadius());
    }
    for (size_t i = 0; i + 1 < depth && i < kMaxBack; ++i) {
      if (back_.at(i)->GetVisible()) {
        clip_out(back_.at(i)->GetMirroredBounds(), GetBackCardRadius(i, expand));
      }
    }
  }
  void OnControlFocusChanged() override {
    // Once the focus has moved.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&SidebarMediaPlayer::UpdateFocusWithin,
                                  weak_factory_.GetWeakPtr()));
  }
  void OnPointerAt(const views::View& view,
                   const ui::MouseEvent& event) override {
    last_pointer_ = event.root_location();
    pointer_on_front_ = front_->Contains(&view);
    if (held_pointer_ && *held_pointer_ != event.root_location()) {
      SetPointerHeld(std::nullopt);
    }
    const bool on_play = &view == front_->play_button();
    if (on_play != pointer_on_play_) {
      pointer_on_play_ = on_play;
      UpdateExpandIntent();
    }
  }
  void OnPointerLeft(const views::View& view) override {
    if (&view == front_->play_button() && pointer_on_play_) {
      pointer_on_play_ = false;
      UpdateExpandIntent();
    }
  }
  bool IsPointerHeld() const override { return held_pointer_.has_value(); }
  bool IsPointerHeldAt(const views::View& view,
                       const gfx::Point& point) const override {
    if (!held_pointer_) {
      return false;
    }
    gfx::Point in_widget = point;
    views::View::ConvertPointToWidget(&view, &in_widget);
    return in_widget == *held_pointer_;
  }

  // views::View:
  // Only places the cards: the blur under them follows the values their
  // bounds come from as those change (UpdateBackdrop()).
  void Layout(PassKey) override {
    const double expand = GetExpandValue();
    front_->SetBoundsRect(GetFrontBounds(expand));
    for (size_t i = 0; i < kMaxBack; ++i) {
      back_.at(i)->SetBoundsRect(GetBackBounds(i + 1, expand));
    }
  }
  void OnBoundsChanged(const gfx::Rect& previous_bounds) override {
    // The cards stand on the player's bottom, mirrored across its width.
    UpdateBackdrop();
    if (previous_bounds.width() == width()) {
      return;
    }
    // Whether a card fits, once the layout that gave the player its width is
    // over.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&SidebarMediaPlayer::UpdateFit,
                                  weak_factory_.GetWeakPtr()));
  }
  void OnMouseEntered(const ui::MouseEvent& event) override {
    hovered_ = true;
    UpdateExpandIntent();
  }
  void OnMouseExited(const ui::MouseEvent& event) override {
    hovered_ = false;
    pointer_on_play_ = false;
    pointer_on_front_ = false;
    last_pointer_.reset();
    SetPointerHeld(std::nullopt);
    UpdateExpandIntent();
    ReleaseOrderAtRest();
  }
  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    UpdateGlass();
  }
  // The layer's clip follows the visible bounds when they change, which are
  // empty while the player is hidden and not looked at again as it shows, as
  // in window_controls.cc.
  void AddedToWidget() override {
    RenewLayerClip();
    UpdateProgressTimer();
  }
  void RemovedFromWidget() override {
    hover_timer_.Stop();
    progress_timer_.Stop();
  }
  void VisibilityChanged(views::View* starting_from, bool is_visible) override {
    if (is_visible) {
      RenewLayerClip();
    }
    UpdateProgressTimer();
  }

  // views::ViewTargeterDelegate:
  // Only the cards take events: elsewhere the tabs under the player do, and
  // the room around the cards moves the window, as the strip's does. Only
  // where they show, too: a card that rises from below the player's bottom,
  // or one taller than the room the strip leaves, is clipped there, and the
  // foot below takes the events there.
  bool DoesIntersectRect(const views::View* target,
                         const gfx::Rect& rect) const override {
    if (!front_->GetVisible()) {
      return false;
    }
    gfx::Rect cards = front_->bounds();
    for (const BackCard* const back : back_) {
      if (back->GetVisible()) {
        cards.Union(back->bounds());
      }
    }
    gfx::Rect shown = GetMirroredRect(cards);
    shown.Intersect(GetLocalBounds());
    return shown.Intersects(rect);
  }

 private:
  void OnPrefChanged() {
    const bool enabled = prefs_.prefs()->GetBoolean(kMediaPlayerPref);
    if (enabled == !!tracker_) {
      return;
    }
    if (enabled) {
      tracker_ = std::make_unique<MediaSessionTracker>(
          browser_view_->GetProfile(),
          browser_view_->browser()->GetTabStripModel(),
          base::BindRepeating(&SidebarMediaPlayer::OnItemsChanged,
                              base::Unretained(this)));
    } else {
      tracker_.reset();
    }
    OnItemsChanged();
  }

  // What the tracker shows changed.
  void OnItemsChanged() {
    std::vector<const MediaItem*> items = tracker_
                                              ? tracker_->GetVisibleItems()
                                              : std::vector<const MediaItem*>();
    // While the cards are looked at, each stays in its place, and the
    // tracker's order, which puts the sessions that play first, waits until
    // they are at rest again (ReleaseOrderAtRest()): a card paused under the
    // pointer doesn't drop behind another that comes to the front under it.
    if (IsOrderPinned()) {
      items = KeepShownOrder(std::move(items));
    }
    count_ = std::min(items.size(), kMaxBack + 1);
    shown_ids_.clear();
    for (size_t i = 0; i < count_; ++i) {
      shown_ids_.push_back(items.at(i)->id);
    }
    // Without any, the cards stay as they were while they go; with fewer,
    // the ones behind that go stay until they are gone behind the front one
    // (UpdateCardVisibility()), at rest, where they rise and sink with the
    // room below the tabs. Grown, they are rows, which that room doesn't
    // move: those go at once.
    if (count_ > 0) {
      displayed_count_ =
          expand_.target() > 0 ? count_ : std::max(displayed_count_, count_);
      front_->SetItem(*items.front());
      for (size_t i = 1; i < count_; ++i) {
        back_.at(i - 1)->SetItem(*items.at(i));
      }
    }
    UpdatePresence();
    UpdateProgressTimer();
    InvalidateLayout();
  }

  // Whether the cards keep the order they show in: while they are under the
  // pointer or have the focus, while a seek is dragged, and until they are
  // at rest again.
  bool IsOrderPinned() const {
    return hovered_ || focus_within_ || front_->progress()->dragging() ||
           expand_.target() > 0 || expand_.is_animating();
  }

  // `items`, the tracker's, in the order of the cards that show: those that
  // still show in their places, then those new to the cards.
  std::vector<const MediaItem*> KeepShownOrder(
      std::vector<const MediaItem*> items) const {
    std::vector<const MediaItem*> ordered;
    for (const base::UnguessableToken& id : shown_ids_) {
      const auto it = std::ranges::find(items, id, &MediaItem::id);
      if (it != items.end()) {
        ordered.push_back(*it);
      }
    }
    for (const MediaItem* const item : items) {
      if (!std::ranges::contains(shown_ids_, item->id)) {
        ordered.push_back(item);
      }
    }
    return ordered;
  }

  // Once the cards are at rest, they take the tracker's order.
  void ReleaseOrderAtRest() {
    if (IsOrderPinned() || !tracker_) {
      return;
    }
    const std::vector<const MediaItem*> items = tracker_->GetVisibleItems();
    const size_t count = std::min(items.size(), kMaxBack + 1);
    bool same = count == shown_ids_.size();
    for (size_t i = 0; same && i < count; ++i) {
      same = items.at(i)->id == shown_ids_.at(i);
    }
    if (!same) {
      OnItemsChanged();
    }
  }

  void UpdateFit() {
    const bool fits = width() >= kMinWidth;
    if (fits == fits_) {
      return;
    }
    fits_ = fits;
    UpdatePresence();
  }

  // The room the cards take below the tabs: the front card, a sliver for
  // each one behind it, and the gaps above and below them.
  void UpdatePresence() {
    const int target =
        tracker_ && fits_ && count_ > 0
            ? kFrontRoom + kPeekOffset * static_cast<int>(count_ - 1)
            : 0;
    reserved_.AnimateTo(target);
    UpdateCardVisibility();
    UpdateExpandIntent();
    // The cards that show, and the front one's grown height, may have
    // changed with them.
    UpdateBackdrop();
  }

  void OnPresenceStep() {
    // The tabs end above the cards.
    region_->InvalidateLayout();
    InvalidateLayout();
    SchedulePaintCards();
    if (!reserved_.is_animating()) {
      UpdateCardVisibility();
    }
    UpdateBackdrop();
  }

  // The cards show while they have room or are going; the last ones stay
  // until they are gone, and so do the ones behind that go while the room
  // shrinks around them.
  void UpdateCardVisibility() {
    if (reserved_.target() > 0) {
      displayed_count_ = reserved_.is_animating()
                             ? std::max(displayed_count_, count_)
                             : count_;
    } else if (!reserved_.is_animating()) {
      displayed_count_ = 0;
    }
    front_->SetVisible(displayed_count_ > 0);
    for (size_t i = 0; i < kMaxBack; ++i) {
      back_.at(i)->SetVisible(displayed_count_ > i + 1);
    }
    GetViewAccessibility().SetIsIgnored(displayed_count_ == 0);
  }

  bool WantsExpanded() const {
    if (count_ == 0 || !fits_) {
      return false;
    }
    if (focus_within_) {
      return true;
    }
    // Play/pause at the end of the card at rest plays and pauses: the
    // pointer on it doesn't grow the card, which would take the button from
    // under it. Grown, it keeps the card grown.
    return hovered_ && (expand_.target() > 0 || !pointer_on_play_);
  }

  void UpdateExpandIntent() {
    const bool want = WantsExpanded();
    if (want == (expand_.target() > 0)) {
      hover_timer_.Stop();
      return;
    }
    // The keyboard and a card that goes don't wait.
    if (focus_within_ || count_ == 0 || !fits_) {
      hover_timer_.Stop();
      SetExpanded(want);
      return;
    }
    hover_timer_.Start(FROM_HERE, want ? kExpandDelay : kCollapseDelay,
                       base::BindOnce(&SidebarMediaPlayer::OnHoverTimer,
                                      base::Unretained(this)));
  }

  void OnHoverTimer() {
    // A seek being dragged keeps the card grown.
    if (front_->progress()->dragging()) {
      hover_timer_.Start(FROM_HERE, kCollapseDelay,
                         base::BindOnce(&SidebarMediaPlayer::OnHoverTimer,
                                        base::Unretained(this)));
      return;
    }
    // A pointer that stood still while the cards moved away from it may not
    // have left them.
    const bool expanded =
        WantsExpanded() && (focus_within_ || IsMouseHovered());
    // The front card grows under the pointer into rows of controls, which
    // come under a pointer that stays where it is: held, the card takes its
    // clicks there, as it did at rest, until it moves. A pointer that came
    // back onto controls still shown went to them.
    if (expanded && expand_.target() == 0 && !focus_within_ &&
        pointer_on_front_ && GetExpandValue() < kFrontDetailsFrom) {
      SetPointerHeld(last_pointer_);
    }
    SetExpanded(expanded);
  }

  void UpdateFocusWithin() {
    views::FocusManager* const focus_manager = GetFocusManager();
    const views::View* const focused =
        focus_manager ? focus_manager->GetFocusedView() : nullptr;
    focus_within_ = focused && Contains(focused);
    UpdateExpandIntent();
    ReleaseOrderAtRest();
  }

  void SetExpanded(bool expanded) {
    if (!expanded) {
      SetPointerHeld(std::nullopt);
    }
    expand_.AnimateTo(expanded ? 1.0 : 0.0);
    UpdateProgressTimer();
  }

  // Where the pointer is held (IsPointerHeld()), as the events' root
  // location gives it, or nowhere.
  void SetPointerHeld(std::optional<gfx::Point> at) {
    if (held_pointer_ == at) {
      return;
    }
    const bool changed = held_pointer_.has_value() != at.has_value();
    held_pointer_ = at;
    if (changed) {
      front_->SchedulePaintControls();
    }
  }

  void OnExpandStep() {
    const double expand = GetExpandValue();
    front_->SetDetailsShown(expand >= kFrontDetailsFrom);
    for (BackCard* const back : back_) {
      back->SetDetailsShown(expand >= kBackDetailsFrom);
    }
    front_->InvalidateLayout();
    InvalidateLayout();
    SchedulePaintCards();
    UpdateBackdrop();
    if (!expand_.is_animating()) {
      UpdateProgressTimer();
      ReleaseOrderAtRest();
    }
  }

  void SchedulePaintCards() {
    front_->SchedulePaint();
    for (BackCard* const back : back_) {
      back->SchedulePaint();
    }
  }

  // The time and the bar move on only while they are in sight and the track
  // plays and has a length.
  void UpdateProgressTimer() {
    const MediaItem& item = front_->item();
    const bool run = IsDrawn() && count_ > 0 && expand_.target() > 0 &&
                     item.playing && HasSeekableDuration(item.position);
    if (!run) {
      progress_timer_.Stop();
    } else if (!progress_timer_.IsRunning()) {
      progress_timer_.Start(
          FROM_HERE, kProgressInterval,
          base::BindRepeating(&MediaProgress::SchedulePaint,
                              base::Unretained(front_->progress())));
    }
  }

  void OnGlassChanged() {
    UpdateGlass();
    front_->UpdateColors();
    for (BackCard* const back : back_) {
      back->UpdateColors();
    }
  }

  // Over glass the cards that lie over the tabs blur them, with a denser
  // tint than the sidebar's, as the powerbar does over the page.
  void UpdateGlass() {
    glass_look_.reset();
    const ui::ColorProvider* const colors = GetColorProvider();
    if (colors && IsOnFrostedGlass(*this)) {
      const SkColor surface = colors->GetColor(kColorZeliumSidebar);
      glass_look_ = GetWindowBarGlassLook(*this, surface);
      if (glass_look_) {
        MakeGlassDense(*glass_look_, surface);
      }
    }
    UpdateBackdrop();
    SchedulePaintCards();
  }

  // The blur goes where the cards are while they grow over the tabs, and
  // nowhere at rest, where they cover none: the layer then has no backdrop
  // filter at all. Called as the values the cards' bounds come from change:
  // the glass, the growth, the room below the tabs, the cards that show and
  // the player's own bounds. It works the bounds out as Layout() will, not
  // from the cards as the last layout left them, so the blur is where the
  // cards are in the frame that shows them.
  void UpdateBackdrop() {
    if (!layer()) {
      return;
    }
    const double expand = GetExpandValue();
    if (!glass_look_ || expand <= 0 || !front_->GetVisible()) {
      ApplyFrostedGlassToLayer(*layer(), SkPath(), std::nullopt);
      return;
    }
    SkPathBuilder shapes;
    shapes.addPath(
        views::SquircleRect(gfx::RectF(GetMirroredRect(GetFrontBounds(expand))),
                            GetCardRadius())
            .GetPath());
    for (size_t i = 0; i < kMaxBack; ++i) {
      if (back_.at(i)->GetVisible()) {
        shapes.addPath(views::SquircleRect(gfx::RectF(GetMirroredRect(
                                               GetBackBounds(i + 1, expand))),
                                           GetBackCardRadius(i, expand))
                           .GetPath());
      }
    }
    ApplyFrostedGlassToLayer(*layer(), shapes.detach(), glass_look_);
  }

  void RenewLayerClip() {
    if (!IsDrawn()) {
      return;
    }
    SetClipLayerToVisibleBounds(false);
    SetClipLayerToVisibleBounds(true);
  }

  // The front card's bounds, `expand` of the way to its grown height, with
  // its bottom kMediaPlayerFootGap above the player's, which is the foot's
  // top: lower while the cards come or go, so they rise out of the foot and
  // sink back into it.
  gfx::Rect GetFrontBounds(double expand) const {
    const int padding =
        GetLayoutConstant(LayoutConstant::kVerticalTabStripHorizontalPadding);
    const int width = std::max(0, this->width() - 2 * padding);
    const int drop = std::max(0, kFrontRoom - GetReservedHeight());
    const int bottom = height() - kMediaPlayerFootGap + drop;
    const int card_height = gfx::Tween::IntValueBetween(
        expand, kRestHeight, front_->GetExpandedHeight());
    return gfx::Rect(padding, bottom - card_height, width, card_height);
  }

  // The bounds of the card `depth` behind the front one: at rest a card as
  // tall as the front one, narrower, whose top shows above it, rising from
  // behind it as the room for it opens; grown, a row of its own above the
  // front card and the rows before it.
  gfx::Rect GetBackBounds(size_t depth, double expand) const {
    const gfx::Rect front_rest = GetFrontBounds(0);
    const int rise = std::clamp(GetReservedHeight() - kFrontRoom, 0,
                                kPeekOffset * static_cast<int>(depth));
    const int peek_width =
        base::ClampRound(front_rest.width() * kPeekScales.at(depth - 1));
    const gfx::Rect rest(front_rest.x() + (front_rest.width() - peek_width) / 2,
                         front_rest.y() - rise, peek_width, kRestHeight);
    const gfx::Rect front_grown = GetFrontBounds(1);
    const gfx::Rect grown(
        front_grown.x(),
        front_grown.y() - (kRowGap + kRowHeight) * static_cast<int>(depth),
        front_grown.width(), kRowHeight);
    return gfx::Tween::RectValueBetween(expand, rest, grown);
  }

  const raw_ptr<views::View> region_;
  const raw_ref<BrowserView> browser_view_;
  PrefChangeRegistrar prefs_;

  raw_ptr<FrontCard> front_ = nullptr;
  std::array<raw_ptr<BackCard>, kMaxBack> back_ = {};
  // The sessions that show, and the cards that have one, which stay as they
  // were while the cards go.
  size_t count_ = 0;
  size_t displayed_count_ = 0;
  // The sessions of the cards, front first, in the order they show in.
  std::vector<base::UnguessableToken> shown_ids_;
  // The strip is wide enough for a card.
  bool fits_ = false;
  bool hovered_ = false;
  bool focus_within_ = false;
  // Where the pointer was last seen on the cards, as the events' root
  // location gives it, and whether that was on the front card and on its
  // play/pause.
  std::optional<gfx::Point> last_pointer_;
  bool pointer_on_front_ = false;
  bool pointer_on_play_ = false;
  // Where the pointer stood when the front card began to grow under it,
  // while it still stands there.
  std::optional<gfx::Point> held_pointer_;
  std::optional<GlassLook> glass_look_;

  // Before the values they are the delegates of.
  StepDelegate presence_delegate_{
      *this, base::BindRepeating(&SidebarMediaPlayer::OnPresenceStep,
                                 base::Unretained(this))};
  StepDelegate expand_delegate_{
      *this, base::BindRepeating(&SidebarMediaPlayer::OnExpandStep,
                                 base::Unretained(this))};
  // The room below the tabs (GetReservedHeight()).
  SpringValue reserved_{&presence_delegate_};
  // 0 at rest, 1 grown under the pointer.
  SpringValue expand_{&expand_delegate_};
  base::OneShotTimer hover_timer_;
  base::RepeatingTimer progress_timer_;

  // Last, so it goes first: it calls OnItemsChanged().
  std::unique_ptr<MediaSessionTracker> tracker_;
  base::WeakPtrFactory<SidebarMediaPlayer> weak_factory_{this};
};

BEGIN_METADATA(SidebarMediaPlayer)
END_METADATA

SidebarMediaPlayer* FindPlayer(const views::View& region) {
  return views::AsViewClass<SidebarMediaPlayer>(FindSidebarMediaPlayer(region));
}

}  // namespace

std::unique_ptr<views::View> CreateSidebarMediaPlayer(
    views::View* region,
    BrowserView& browser_view) {
  return std::make_unique<SidebarMediaPlayer>(region, browser_view);
}

views::View* FindSidebarMediaPlayer(const views::View& region) {
  for (views::View* const child : region.children()) {
    if (views::IsViewClass<SidebarMediaPlayer>(child)) {
      return child;
    }
  }
  return nullptr;
}

int GetSidebarMediaPlayerReservedHeight(const views::View& region) {
  const SidebarMediaPlayer* const player = FindPlayer(region);
  return player ? player->GetReservedHeight() : 0;
}

void PlaceSidebarMediaPlayer(const views::View& region,
                             views::ProposedLayout& layout,
                             gfx::Rect& available) {
  SidebarMediaPlayer* const player = FindPlayer(region);
  if (!player) {
    return;
  }
  const int height = std::clamp(kOverlayHeight, 0, available.height());
  layout.child_layouts.push_back(
      {.child_view = player,
       .visible = true,
       .bounds = gfx::Rect(available.x(), available.bottom() - height,
                           available.width(), height)});
  available.set_height(
      std::max(0, available.height() - player->GetReservedHeight()));
}

}  // namespace zelium
