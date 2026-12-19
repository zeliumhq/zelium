// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef UI_VIEWS_CONTROLS_NATIVE_NATIVE_VIEW_HOST_ROUNDED_CORNERS_H_
#define UI_VIEWS_CONTROLS_NATIVE_NATIVE_VIEW_HOST_ROUNDED_CORNERS_H_

#include "ui/base/class_property.h"
#include "ui/views/views_export.h"

namespace views {

// zelium: whether a NativeViewHost clips its native view with a fast rounded
// corner (the default). A fast corner clips each quad of the hosted content on
// its own, so where a layer of the content that doesn't hide what's below it
// lies in a corner, the layers below show through its anti-aliased edge as a
// bright arc. False draws the content into a pass of its own and clips that
// once; the browser's page area sets it. Its own header, not
// native_view_host.h, which hundreds of files include through webview.h.
VIEWS_EXPORT extern const ui::ClassProperty<bool>* const
    kNativeViewHostFastRoundedCornersKey;

}  // namespace views

#endif  // UI_VIEWS_CONTROLS_NATIVE_NATIVE_VIEW_HOST_ROUNDED_CORNERS_H_
