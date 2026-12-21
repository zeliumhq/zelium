// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TAB_CYCLE_PREVIEW_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TAB_CYCLE_PREVIEW_H_

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/ui/thumbnails/thumbnail_image.h"
#include "chrome/browser/ui/views/frame/zelium/glass_material.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/views/paint_info.h"
#include "ui/views/view.h"

namespace zelium {

// The card in the middle of the window while Ctrl+Tab cycles through the
// tabs: a row of the tabs in the order they were last used, each with its
// page's preview, its icon and its title, and the one that Ctrl's release
// activates marked. A child of the browser view with a layer, over every
// other overlay (browser_overlays.h). The view is larger than the card by the
// room its shadow takes. The card and its shadow are drawn in the view's
// layer, and the row in a layer of its own over it, so a step, the pointer
// and a preview coming in repaint the tabs they change and not the card.
// TabCycler (tab_cycler.cc) decides what it shows.
class TabCyclePreview : public views::View {
  METADATA_HEADER(TabCyclePreview, views::View)

 public:
  // `choose` is called with the tab a click in the card picked.
  explicit TabCyclePreview(
      base::RepeatingCallback<void(tabs::TabInterface*)> choose);
  TabCyclePreview(const TabCyclePreview&) = delete;
  TabCyclePreview& operator=(const TabCyclePreview&) = delete;
  ~TabCyclePreview() override;

  // Shows `tabs` with `selected` marked, in the middle of a browser view with
  // `window` as its local bounds. As many as fit are shown, and the row
  // scrolls with the selection. Previews of the tabs come in as they are
  // captured.
  void Update(const std::vector<tabs::TabInterface*>& tabs,
              size_t selected,
              const gfx::Rect& window);

  // Forgets the tabs shown and their previews, and starts the row from its
  // start again. For a new cycle.
  void Clear();

  // Whether the card is up or coming, not gone or going.
  bool IsShown() const { return GetVisible() && !fading_out_; }

  // Whether `point`, in the view's coordinates, is on the card.
  bool IsInCard(const gfx::Point& point) const;

  // Comes in from a little smaller while it fades in.
  void AnimateIn();
  // Fades out and is hidden at the end, taking no events meanwhile. At once
  // without animations.
  void AnimateOut();

  // views::View:
  bool OnMousePressed(const ui::MouseEvent& event) override;
  void OnMouseMoved(const ui::MouseEvent& event) override;
  void OnMouseExited(const ui::MouseEvent& event) override;
  void OnBoundsChanged(const gfx::Rect& previous_bounds) override;
  void OnPaint(gfx::Canvas* canvas) override;
  void OnThemeChanged() override;
  views::PaintInfo::ScaleType GetPaintScaleType() const override;

 private:
  // A tab of the row and what is shown for it.
  struct Item {
    Item();
    ~Item();

    tabs::TabHandle tab;
    std::u16string title;
    ui::ImageModel favicon;
    // The page's preview, empty until one is captured.
    gfx::ImageSkia thumbnail;
    // Keeps the preview coming for this tab while the item lives.
    std::unique_ptr<ThumbnailImage::Subscription> subscription;
  };

  // The item for `tab`, made and subscribed to its preview the first time.
  Item& GetItem(tabs::TabInterface& tab);

  // The preview of the tab with the handle `tab` came in.
  void OnThumbnail(int32_t tab, gfx::ImageSkia image);

  // The card in the view's coordinates.
  gfx::Rect GetCardBounds() const;
  // The bounds of the `index`th tab shown, in the view's coordinates.
  gfx::Rect GetItemBounds(size_t index) const;
  // The index among the tabs shown of the one under `point`.
  std::optional<size_t> GetItemAt(const gfx::Point& point) const;

  // Paints the row's layer: the tabs shown, in the view's coordinates.
  void PaintRow(gfx::Canvas& canvas) const;
  void PaintItem(gfx::Canvas& canvas, const Item& item, size_t index) const;

  // Has the `index`th tab shown painted again, in the row's layer alone.
  void SchedulePaintItem(size_t index);

  // The card is frosted glass while the window's material is, with the
  // backdrop in its shape alone and not in the room its shadow takes
  // (glass_material.h).
  void UpdateGlass();

  // The faded card is hidden, unless it came back meanwhile.
  void OnFadedOut();

  const base::RepeatingCallback<void(tabs::TabInterface*)> choose_;
  // The child that paints the row, as large as the view.
  raw_ptr<views::View> row_ = nullptr;
  // Every tab shown since AnimateIn(), by its handle's value, so a tab
  // scrolled out and back keeps its preview.
  std::map<int32_t, std::unique_ptr<Item>> items_;
  // The tabs shown, from the left.
  std::vector<int32_t> shown_;
  // Where in the tabs of the last Update() the row starts.
  size_t first_ = 0;
  // The index among the tabs shown of the selected one, and of the one under
  // the pointer.
  size_t selected_ = 0;
  std::optional<size_t> hovered_;
  bool fading_out_ = false;
  // How the card's glass looks; none while it is solid.
  std::optional<GlassLook> glass_look_;
  base::WeakPtrFactory<TabCyclePreview> weak_factory_{this};
};

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TAB_CYCLE_PREVIEW_H_
