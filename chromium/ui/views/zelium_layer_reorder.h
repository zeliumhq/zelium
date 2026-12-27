// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef UI_VIEWS_ZELIUM_LAYER_REORDER_H_
#define UI_VIEWS_ZELIUM_LAYER_REORDER_H_

#include "base/memory/raw_ptr.h"
#include "ui/views/view.h"
#include "ui/views/views_export.h"

namespace views {

// Orders the layers inside `view`'s layer once, as it goes out of scope, and
// not each time one of the views in it gets or loses a layer. Every such change
// walks all the views in that layer, so giving a hundred rows a layer each
// walks them a hundred times. `view` must outlive the scope, and nothing may
// rely on the order within it. A scope inside another one does nothing.
class VIEWS_EXPORT ScopedLayerReorder {
 public:
  explicit ScopedLayerReorder(View* view);
  ScopedLayerReorder(const ScopedLayerReorder&) = delete;
  ScopedLayerReorder& operator=(const ScopedLayerReorder&) = delete;
  ~ScopedLayerReorder();

  // Whether the layers inside `owner`'s layer are ordered later, by calling
  // `reorder` on it. For View::ReorderLayers() alone, which is protected and so
  // hands itself over.
  static bool Defer(const View* owner, void (View::*reorder)());

 private:
  // The view whose layer the changed layers go into, null in a scope that does
  // nothing.
  raw_ptr<View> owner_;
  // Null until a layer changes.
  void (View::*reorder_)() = nullptr;
};

}  // namespace views

#endif  // UI_VIEWS_ZELIUM_LAYER_REORDER_H_
