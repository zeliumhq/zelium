// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "ui/platform_window/extensions/zelium_background_blur_extension.h"

#include "ui/base/class_property.h"
#include "ui/platform_window/platform_window.h"

DEFINE_UI_CLASS_PROPERTY_TYPE(ui::ZeliumBackgroundBlurExtension*)

namespace ui {

DEFINE_UI_CLASS_PROPERTY_KEY(ZeliumBackgroundBlurExtension*,
                             kZeliumBackgroundBlurExtensionKey,
                             nullptr)

ZeliumBackgroundBlurExtension::~ZeliumBackgroundBlurExtension() = default;

void ZeliumBackgroundBlurExtension::SetZeliumBackgroundBlurExtension(
    PlatformWindow* window,
    ZeliumBackgroundBlurExtension* extension) {
  window->SetProperty(kZeliumBackgroundBlurExtensionKey, extension);
}

ZeliumBackgroundBlurExtension* GetZeliumBackgroundBlurExtension(
    const PlatformWindow& window) {
  return window.GetProperty(kZeliumBackgroundBlurExtensionKey);
}

}  // namespace ui
