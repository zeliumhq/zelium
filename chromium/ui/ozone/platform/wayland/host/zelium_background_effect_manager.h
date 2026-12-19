// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef UI_OZONE_PLATFORM_WAYLAND_HOST_ZELIUM_BACKGROUND_EFFECT_MANAGER_H_
#define UI_OZONE_PLATFORM_WAYLAND_HOST_ZELIUM_BACKGROUND_EFFECT_MANAGER_H_

#include <cstdint>
#include <string>

#include "ui/ozone/platform/wayland/common/wayland_object.h"

namespace ui {

class WaylandConnection;

// zelium: the global ext_background_effect_manager_v1 (wayland-protocols,
// staging): the compositor blurs what is behind the parts of a surface the
// client names, as KWin does since Plasma 6.5. It says what it can do in its
// `capabilities` event, sent as it is bound and whenever that changes: blur
// is all the protocol has. WaylandSurface asks it for the effect of its own
// surface (GetBackgroundEffect()); zelium's frosted window sets the region
// (ZeliumBackgroundBlurExtension). See docs/glass.md.
class ZeliumBackgroundEffectManager
    : public wl::GlobalObjectRegistrar<ZeliumBackgroundEffectManager> {
 public:
  static constexpr char kInterfaceName[] = "ext_background_effect_manager_v1";

  static void Instantiate(WaylandConnection* connection,
                          wl_registry* registry,
                          uint32_t name,
                          const std::string& interface,
                          uint32_t version);

  explicit ZeliumBackgroundEffectManager(
      ext_background_effect_manager_v1* manager);
  ZeliumBackgroundEffectManager(const ZeliumBackgroundEffectManager&) =
      delete;
  ZeliumBackgroundEffectManager& operator=(
      const ZeliumBackgroundEffectManager&) = delete;
  ~ZeliumBackgroundEffectManager();

  // Whether the compositor blurs now: it said so in its last `capabilities`
  // event. Before any, it doesn't.
  bool SupportsBlur() const { return supports_blur_; }

  // The background effect of `surface`. A surface may have one at a time: a
  // second is a protocol error (`background_effect_exists`). It must go
  // before the surface does, which makes its requests protocol errors.
  wl::Object<ext_background_effect_surface_v1> GetBackgroundEffect(
      wl_surface* surface);

 private:
  // ext_background_effect_manager_v1_listener:
  static void OnCapabilities(void* data,
                             ext_background_effect_manager_v1* manager,
                             uint32_t flags);

  wl::Object<ext_background_effect_manager_v1> manager_;
  bool supports_blur_ = false;
};

}  // namespace ui

#endif  // UI_OZONE_PLATFORM_WAYLAND_HOST_ZELIUM_BACKGROUND_EFFECT_MANAGER_H_
