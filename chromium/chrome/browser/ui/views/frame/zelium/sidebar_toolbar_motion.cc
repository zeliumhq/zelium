// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar_motion.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>
#include <vector>

#include "base/time/time.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar_zones.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "ui/base/class_property.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/size_f.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::sidebar_toolbar_internal::ZoneMotion*)

namespace zelium::sidebar_toolbar_internal {

namespace {

// How the zones' items move when one is dragged among them: as the strip's
// rows do (docs/strip-motion.md), on a critically damped spring.
constexpr base::TimeDelta kItemMotionDuration = base::Milliseconds(320);

// Set on an item that clipped its layer to what of it shows before it was
// drawn moved, see SetItemTransform().
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kClipsLayerKey, false)

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(ZoneMotion, kZoneMotionKey)

// The middle of the step response of a critically damped spring, as the
// strip's rows move (docs/strip-motion.md): how far it has come after
// `time`, 0 to 1. It leaves at once and comes to rest without going past.
double SpringProgress(double time) {
  constexpr double kEnd = 7.5;
  const auto position = [](double wt) {
    return 1.0 - (1.0 + wt) * std::exp(-wt);
  };
  return std::clamp(position(kEnd * time) / position(kEnd), 0.0, 1.0);
}

}  // namespace

gfx::PointF GetLayoutOrigin(const views::View& toolbar,
                            const views::View& item) {
  gfx::Point origin = item.GetMirroredPosition();
  views::View::ConvertPointToTarget(item.parent(), &toolbar, &origin);
  return gfx::PointF(origin);
}

gfx::RectF GetLayoutRect(const views::View& toolbar, const views::View& item) {
  return gfx::RectF(GetLayoutOrigin(toolbar, item), gfx::SizeF(item.size()));
}

gfx::Transform MakeItemTransform(const views::View& item,
                                 const gfx::Vector2dF& offset,
                                 float scale) {
  gfx::Transform transform;
  transform.Translate(offset);
  if (scale != 1.0f) {
    const float x = item.width() / 2.0f;
    const float y = item.height() / 2.0f;
    transform.Translate(x, y);
    transform.Scale(scale, scale);
    transform.Translate(-x, -y);
  }
  return transform;
}

void SetItemTransform(views::View& item, const gfx::Transform& transform) {
  // The extensions container clips its layer to what of it shows within its
  // parents on Linux (ToolbarIconContainerView), and works that out when
  // bounds change, not as it moves: lifted out of its zone, its icons were
  // cut away where it was last laid out. Not while it is drawn moved.
  if (item.GetClipLayerToVisibleBounds()) {
    item.SetProperty(kClipsLayerKey, true);
    item.SetClipLayerToVisibleBounds(false);
  }
  const bool had_layer = item.layer();
  item.SetTransform(transform);
  if (!had_layer && item.layer()) {
    item.layer()->SetFillsBoundsOpaquely(false);
  }
}

void ClearItemTransform(views::View& item) {
  if (!item.GetTransform().IsIdentity()) {
    item.SetTransform(gfx::Transform());
  }
  if (item.GetProperty(kClipsLayerKey)) {
    item.ClearProperty(kClipsLayerKey);
    item.SetClipLayerToVisibleBounds(true);
  }
}

struct ZoneMotion::Entry {
  Entry(views::View& item, const gfx::Vector2dF& offset, float scale)
      : offset(offset), scale(scale), now_offset(offset), now_scale(scale) {
    view.SetView(&item);
  }
  views::ViewTracker view;
  // Where it starts.
  gfx::Vector2dF offset;
  float scale;
  // Where it is.
  gfx::Vector2dF now_offset;
  float now_scale;
};

ZoneMotion::ZoneMotion(ToolbarView& toolbar)
    : views::AnimationDelegateViews(&toolbar), toolbar_(toolbar) {
  animation_.SetTweenType(gfx::Tween::LINEAR);
  animation_.SetSlideDuration(
      gfx::Animation::RichAnimationDuration(kItemMotionDuration));
}

ZoneMotion::~ZoneMotion() = default;

// static
ZoneMotion& ZoneMotion::For(ToolbarView& toolbar) {
  if (!toolbar.GetProperty(kZoneMotionKey)) {
    toolbar.SetProperty(kZoneMotionKey, std::make_unique<ZoneMotion>(toolbar));
  }
  return *toolbar.GetProperty(kZoneMotionKey);
}

// static
ZoneMotion* ZoneMotion::GetIfExists(const ToolbarView& toolbar) {
  return toolbar.GetProperty(kZoneMotionKey);
}

template <typename Function>
void ZoneMotion::ForEachItem(Function function) const {
  for (const Zone zone : kZones) {
    SidebarZone* const view = FindZone(*toolbar_, zone);
    if (!view) {
      continue;
    }
    for (views::View* const child : view->children()) {
      if (!views::IsViewClass<ItemSlot>(child)) {
        function(*child);
      }
    }
  }
}

ZoneMotion::Shot ZoneMotion::Take(const views::View& item) const {
  Shot shot{GetLayoutOrigin(*toolbar_, item)};
  if (const Entry* const entry = Find(&item)) {
    shot.origin += entry->now_offset;
    shot.scale = entry->now_scale;
  }
  return shot;
}

ZoneMotion::Shots ZoneMotion::TakeAll(const views::View* except) const {
  Shots shots;
  ForEachItem([&](views::View& item) {
    if (&item != except && item.GetVisible()) {
      shots[&item] = Take(item);
    }
  });
  return shots;
}

void ZoneMotion::Animate(const Shots& before, const views::View* except) {
  // Stopping doesn't end the motion under way (it is cancelled), and the
  // items it moved are drawn where `before` saw them again below.
  std::vector<std::unique_ptr<Entry>> old = std::move(entries_);
  entries_.clear();
  animation_.Reset(0.0);
  ForEachItem([&](views::View& item) {
    if (&item == except) {
      return;
    }
    const auto shot = before.find(&item);
    if (shot == before.end() || !item.GetVisible()) {
      ClearItemTransform(item);
      return;
    }
    const gfx::Vector2dF offset =
        shot->second.origin - GetLayoutOrigin(*toolbar_, item);
    if (std::abs(offset.x()) < 0.5f && std::abs(offset.y()) < 0.5f &&
        shot->second.scale == 1.0f) {
      ClearItemTransform(item);
      return;
    }
    entries_.push_back(
        std::make_unique<Entry>(item, offset, shot->second.scale));
  });
  // What moved and is no item of a zone any more.
  for (const std::unique_ptr<Entry>& entry : old) {
    views::View* const view = entry->view.view();
    if (view && view != except &&
        !views::IsViewClass<SidebarZone>(view->parent())) {
      ClearItemTransform(*view);
    }
  }
  if (entries_.empty()) {
    FinishLanding();
    return;
  }
  Apply(0.0);
  // The layers just made for the items stack in the order of the views.
  KeepLiftedOnTop();
  animation_.Show();
}

void ZoneMotion::Forget(const views::View* item) {
  std::erase_if(entries_, [item](const std::unique_ptr<Entry>& entry) {
    return entry->view.view() == item;
  });
}

void ZoneMotion::Stop() {
  std::vector<std::unique_ptr<Entry>> entries = std::move(entries_);
  entries_.clear();
  animation_.Reset(0.0);
  for (const std::unique_ptr<Entry>& entry : entries) {
    if (views::View* const view = entry->view.view()) {
      ClearItemTransform(*view);
    }
  }
  FinishLanding();
}

void ZoneMotion::Lift(views::View* item) {
  lifted_.SetView(item);
  landing_ = false;
  KeepLiftedOnTop();
}

void ZoneMotion::KeepLiftedOnTop() {
  views::View* const item = lifted_.view();
  ui::Layer* const layer = item ? item->layer() : nullptr;
  if (layer && layer->parent()) {
    layer->parent()->StackAtTop(layer);
  }
}

void ZoneMotion::AnimationProgressed(const gfx::Animation* animation) {
  Apply(animation->GetCurrentValue());
}

void ZoneMotion::AnimationEnded(const gfx::Animation* animation) {
  Apply(1.0);
  entries_.clear();
  FinishLanding();
}

const ZoneMotion::Entry* ZoneMotion::Find(const views::View* item) const {
  for (const std::unique_ptr<Entry>& entry : entries_) {
    if (entry->view.view() == item) {
      return entry.get();
    }
  }
  return nullptr;
}

void ZoneMotion::Apply(double progress) {
  const float left = static_cast<float>(1.0 - SpringProgress(progress));
  for (const std::unique_ptr<Entry>& entry : entries_) {
    views::View* const view = entry->view.view();
    if (!view) {
      continue;
    }
    entry->now_offset = gfx::ScaleVector2d(entry->offset, left);
    entry->now_scale = 1.0f + (entry->scale - 1.0f) * left;
    // Not an item of a zone any more: Chromium took a pinned button back.
    if (left == 0.0f || !views::IsViewClass<SidebarZone>(view->parent())) {
      ClearItemTransform(*view);
    } else {
      SetItemTransform(
          *view, MakeItemTransform(*view, entry->now_offset, entry->now_scale));
    }
  }
}

void ZoneMotion::FinishLanding() {
  if (landing_) {
    landing_ = false;
    lifted_.SetView(nullptr);
  }
  if (SidebarZone* const zone = FindZone(*toolbar_, Zone::kTopNear)) {
    zone->RestackLayers();
  }
  KeepLiftedOnTop();
}

}  // namespace zelium::sidebar_toolbar_internal
