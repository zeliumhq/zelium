// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_POWERBAR_PANEL_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_POWERBAR_PANEL_H_

#include <memory>
#include <optional>

#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/ui/views/frame/zelium/glass_material.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_tracker.h"

class LocationBarView;

namespace gfx {
class Canvas;
}  // namespace gfx

namespace ui {
class ColorProvider;
class LayerTreeOwner;
}  // namespace ui

// The powerbar's views: the panel over the page that holds the address field
// and the suggestions' rows, and what keeps the field's place in the toolbar
// meanwhile. How they look and where they are; what is in them, and when, is
// powerbar.cc's (PowerbarFieldLease, Powerbar) and powerbar_rows.cc's. See
// powerbar.h and docs/powerbar.md.
namespace zelium {

// Has `view` work out again what of its layer is in sight, which it does when
// its bounds change and not when it is given another parent with the bounds
// it has.
void RefreshLayerClip(views::View& view);

// An empty field in the address field's place in the toolbar, so the toolbar
// keeps its shape while the field is away.
class PowerbarPlaceholder : public views::View {
  METADATA_HEADER(PowerbarPlaceholder, views::View)

 public:
  explicit PowerbarPlaceholder(const LocationBarView& location_bar);
  PowerbarPlaceholder(const PowerbarPlaceholder&) = delete;
  PowerbarPlaceholder& operator=(const PowerbarPlaceholder&) = delete;
  ~PowerbarPlaceholder() override;

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  gfx::Size GetMinimumSize() const override;
  void OnPaint(gfx::Canvas* canvas) override;
  void OnThemeChanged() override;

 private:
  const gfx::Size preferred_size_;
  const gfx::Size minimum_size_;
  // The field's bounds in the toolbar when it left.
  const gfx::Rect field_bounds_;
  const int radius_;
};

// The panel over the page that holds the address field, and the suggestions'
// rows under it while they are open. The view is larger than the panel it
// paints, by the room its shadow takes. A child of the browser view, with a
// layer: the card and its shadow are drawn in it, and the field and the rows
// in layers of their own inside it, so what they show changes without the
// card being drawn again. The panel's layer fades and scales them with it, as
// one.
class PowerbarPanel : public views::View, public views::ViewObserver {
  METADATA_HEADER(PowerbarPanel, views::View)

 public:
  // The default look: the field's text starts this far from the card's
  // edge, where the rows' icons start (the rows' side inset and the row's
  // own padding, powerbar_state.h), and ends as far from the other edge.
  static constexpr int kTextInset = 20;

  PowerbarPanel();
  PowerbarPanel(const PowerbarPanel&) = delete;
  PowerbarPanel& operator=(const PowerbarPanel&) = delete;
  ~PowerbarPanel() override;

  // The classic look (kPowerbarClassicPref) or the default one, for the
  // next opening. Set while the panel is closed.
  void SetClassic(bool classic);
  bool classic() const { return classic_; }

  // What is in the field is this much further from the field's ends than in
  // a toolbar: in the classic look as far as the rows under it are from the
  // card's sides, in the default one to kTextInset from the card's edge.
  int GetFieldPadding() const;

  // The field's place in the default look, in the panel's coordinates, see
  // PlaceField(); the classic look's is the field's bounds.
  gfx::Rect GetFieldBounds() const;

  // How far below the card's top the suggestions' rows start.
  int GetRowsTop() const;

  // The radius of the card's corners.
  int GetRadius() const;

  // Puts the panel in the middle of a browser view with `window` as its
  // local bounds, as high as the field with the suggestions under it,
  // `popup_height` high together (0 without them), and the field in it.
  void SetBoundsInWindow(const gfx::Rect& window, int popup_height);

  // The painted panel, in the view's coordinates: the field, and the
  // suggestions under it while they are open.
  gfx::Rect GetPanelBounds() const;

  // The part of the panel the field is in.
  gfx::Rect GetFieldPanelBounds() const;

  // Puts the address field into the panel. Its bounds are set here and not
  // only by a layout: the field clips its layer to what is seen of it
  // (View::SetClipLayerToVisibleBounds()), which is worked out when its bounds
  // change, and comes out empty in a panel that is still hidden.
  void PlaceField();

  // The suggestions' `rows` go under the field. The location bar owns them
  // (OmniboxPopupViewViews). They may come from the toolbar's popup window,
  // which is still fading out and lays out what it had in it once more: the
  // panel puts them back. In the panel they have a layer of their own, which
  // they lose as they leave it.
  void AddRows(views::View& rows);
  // The rows in the panel, open or not; null without.
  views::View* rows() { return rows_.view(); }
  // The rows closed and stay as last painted, taking no events: they are
  // stale. See PowerbarRows::Release().
  void FreezeRows();
  // The rows leave the panel.
  void RemoveRows();

  // The panel is unseen and a little smaller, until AnimateIn().
  void SetAway();
  // Up to its size from SetAway() while it fades in, or at once without
  // animations.
  void AnimateIn();

  // The card goes as it was, the field and the rows in it, while its views
  // may change at once: the panel's layers, the field's among them, are kept
  // as last painted and fade out and get smaller, and the views get new
  // ones. The copy is layers alone, has no caret, takes no events and is
  // deleted when it faded; a copy still fading from before goes at once.
  // Nothing without animations, or when the panel isn't seen.
  void FadeOutCopy();

  // views::ViewObserver:
  void OnViewBoundsChanged(views::View* observed_view) override;
  void OnViewIsDeleting(views::View* observed_view) override;

  // views::View:
  void Layout(PassKey) override;
  void OnBoundsChanged(const gfx::Rect& previous_bounds) override;
  void OnPaint(gfx::Canvas* canvas) override;
  void OnThemeChanged() override;

 private:
  // The card is frosted glass while the window's material is, with the
  // backdrop in its shape alone and not in the room its shadow takes
  // (glass_material.h).
  void UpdateGlass();

  // The panel a little smaller about the middle of the field's card.
  gfx::Transform GetAwayTransform() const;

  // The height of the part of the card the field is in.
  int GetFieldZoneHeight() const;

  // Paints the default look's card: the fill with its shadows and a hairline
  // just inside the edge, on the screen's pixels as a menu's card is.
  void PaintCard(gfx::Canvas* canvas, const ui::ColorProvider& colors) const;

  // The copy of FadeOutCopy() faded. Not within the animation of its own
  // layer.
  void OnCopyFaded();

  bool classic_ = false;
  // How the card's glass looks; none while it is solid.
  std::optional<GlassLook> glass_look_;
  views::ViewTracker rows_;
  base::ScopedObservation<views::View, views::ViewObserver> rows_observation_{
      this};
  // Whether the panel gave the rows the layer they have, see AddRows().
  bool rows_layer_ = false;
  // The closing card's layers as they were last painted, see FadeOutCopy().
  std::unique_ptr<ui::LayerTreeOwner> fading_copy_;
  // For the end of that fade alone.
  base::WeakPtrFactory<PowerbarPanel> weak_factory_{this};
};

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_POWERBAR_PANEL_H_
