// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_TOOLBAR_MOTION_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_TOOLBAR_MOTION_H_

#include <map>
#include <memory>
#include <vector>

#include "base/memory/raw_ref.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/geometry/vector2d_f.h"
#include "ui/views/animation/animation_delegate_views.h"
#include "ui/views/view_tracker.h"

class ToolbarView;

namespace gfx {
class Animation;
}  // namespace gfx

namespace views {
class View;
}  // namespace views

// How the items of the zones of the toolbar in the strip
// (sidebar_toolbar_zones.h) are drawn on their way to their places, as one of
// them is dragged among them (sidebar_toolbar_drag.h). Only for the
// sidebar_toolbar*.cc files.
namespace zelium::sidebar_toolbar_internal {

// Where `item`, a view of a zone, is placed in the toolbar, before any
// transform of its own.
gfx::PointF GetLayoutOrigin(const views::View& toolbar,
                            const views::View& item);

gfx::RectF GetLayoutRect(const views::View& toolbar, const views::View& item);

// Draws `item` `offset` from where it is placed and `scale` times as large,
// around its middle.
gfx::Transform MakeItemTransform(const views::View& item,
                                 const gfx::Vector2dF& offset,
                                 float scale);

// Draws `item` moved by `transform`. A layer Views makes for a transform
// fills its bounds opaquely, which shows black around the item's icon.
void SetItemTransform(views::View& item, const gfx::Transform& transform);

void ClearItemTransform(views::View& item);

// Moves the zones' items from where they were seen to where the layout puts
// them. A change of the zones is laid out at once; every item that moved is
// then drawn where it was, by a transform of its layer, and brought to its
// place on the strip's spring. A change while they move starts from where
// they are. A lifted item, the one dragged or landing, is drawn over the
// others.
class ZoneMotion : public views::AnimationDelegateViews {
 public:
  // Where an item is seen: the origin of its box in the toolbar, as if it
  // had its own size, and how much larger it is drawn, around its middle.
  struct Shot {
    gfx::PointF origin;
    float scale = 1.0f;
  };
  using Shots = std::map<const views::View*, Shot>;

  explicit ZoneMotion(ToolbarView& toolbar);
  ZoneMotion(const ZoneMotion&) = delete;
  ZoneMotion& operator=(const ZoneMotion&) = delete;
  ~ZoneMotion() override;

  // The motion of `toolbar`, made at the first call.
  static ZoneMotion& For(ToolbarView& toolbar);
  // The motion of `toolbar` if it has one: unlike For(), makes none.
  static ZoneMotion* GetIfExists(const ToolbarView& toolbar);

  Shot Take(const views::View& item) const;

  // Where the zones' items that show are seen, but `except`.
  Shots TakeAll(const views::View* except = nullptr) const;

  // Once the zones changed and were laid out: the items of `before` move
  // from there to their places. `except` is moved by someone else.
  void Animate(const Shots& before, const views::View* except = nullptr);

  // `item` is moved by someone else from now on.
  void Forget(const views::View* item);

  // Puts every item in its place at once.
  void Stop();

  // The item that is dragged, drawn over the others; null when there is
  // none.
  void Lift(views::View* item);

  // The lifted item stays over the others until it is in its place.
  void Land() { landing_ = true; }

  // Draws the lifted item over the other items, which may have layers of
  // their own.
  void KeepLiftedOnTop();

  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation* animation) override;
  void AnimationEnded(const gfx::Animation* animation) override;

 private:
  struct Entry;

  template <typename Function>
  void ForEachItem(Function function) const;

  const Entry* Find(const views::View* item) const;

  void Apply(double progress);

  // A lifted item that landed is one like the others again, and the layers
  // stack in the order of the views once more.
  void FinishLanding();

  const raw_ref<ToolbarView> toolbar_;
  std::vector<std::unique_ptr<Entry>> entries_;
  views::ViewTracker lifted_;
  bool landing_ = false;
  gfx::SlideAnimation animation_{this};
};

}  // namespace zelium::sidebar_toolbar_internal

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_TOOLBAR_MOTION_H_
