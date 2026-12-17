// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "ui/ozone/platform/wayland/host/zelium_background_effect_manager.h"

#include <ext-background-effect-v1-client-protocol.h>

#include <algorithm>
#include <memory>

#include "base/check_op.h"
#include "base/logging.h"
#include "ui/ozone/platform/wayland/host/wayland_connection.h"

namespace ui {

namespace {

// Version 1 is all there is. A later one may add requests and events this
// client doesn't know, which binding version 1 leaves out.
constexpr uint32_t kMinVersion = 1;
constexpr uint32_t kMaxVersion = 1;

}  // namespace

// static
void ZeliumBackgroundEffectManager::Instantiate(WaylandConnection* connection,
                                                wl_registry* registry,
                                                uint32_t name,
                                                const std::string& interface,
                                                uint32_t version) {
  CHECK_EQ(interface, kInterfaceName) << "Expected \"" << kInterfaceName
                                      << "\" but got \"" << interface << "\"";

  if (connection->zelium_background_effect_manager_ ||
      !wl::CanBind(interface, version, kMinVersion, kMaxVersion)) {
    return;
  }

  auto manager = wl::Bind<ext_background_effect_manager_v1>(
      registry, name, std::min(version, kMaxVersion));
  if (!manager) {
    LOG(ERROR) << "Failed to bind " << kInterfaceName;
    return;
  }
  connection->zelium_background_effect_manager_ =
      std::make_unique<ZeliumBackgroundEffectManager>(manager.release());
}

ZeliumBackgroundEffectManager::ZeliumBackgroundEffectManager(
    ext_background_effect_manager_v1* manager)
    : manager_(manager) {
  static constexpr ext_background_effect_manager_v1_listener kListener = {
      .capabilities = &OnCapabilities,
  };
  ext_background_effect_manager_v1_add_listener(manager_.get(), &kListener,
                                                this);
}

ZeliumBackgroundEffectManager::~ZeliumBackgroundEffectManager() = default;

wl::Object<ext_background_effect_surface_v1>
ZeliumBackgroundEffectManager::GetBackgroundEffect(wl_surface* surface) {
  return wl::Object<ext_background_effect_surface_v1>(
      ext_background_effect_manager_v1_get_background_effect(manager_.get(),
                                                             surface));
}

// static
void ZeliumBackgroundEffectManager::OnCapabilities(
    void* data,
    ext_background_effect_manager_v1* manager,
    uint32_t flags) {
  auto* self = static_cast<ZeliumBackgroundEffectManager*>(data);
  self->supports_blur_ =
      flags & EXT_BACKGROUND_EFFECT_MANAGER_V1_CAPABILITY_BLUR;
  VLOG(1) << kInterfaceName << " capabilities " << flags;
}

}  // namespace ui
