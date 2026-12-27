// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "ui/views/zelium_layer_reorder.h"

namespace views {

namespace {

// The scope in force. Views live on the UI thread alone.
ScopedLayerReorder* g_scope = nullptr;

}  // namespace

ScopedLayerReorder::ScopedLayerReorder(View* view) {
  if (g_scope) {
    return;
  }
  while (view && !view->layer()) {
    view = view->parent();
  }
  owner_ = view;
  if (owner_) {
    g_scope = this;
  }
}

ScopedLayerReorder::~ScopedLayerReorder() {
  if (!owner_) {
    return;
  }
  g_scope = nullptr;
  if (reorder_) {
    (owner_.get()->*reorder_)();
  }
}

// static
bool ScopedLayerReorder::Defer(const View* owner, void (View::*reorder)()) {
  if (!g_scope || g_scope->owner_ != owner) {
    return false;
  }
  g_scope->reorder_ = reorder;
  return true;
}

}  // namespace views
