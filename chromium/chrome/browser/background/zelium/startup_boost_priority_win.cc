// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/background/zelium/startup_boost_priority_win.h"

#include "base/logging.h"
#include "base/process/process_handle.h"
#include "base/trace_event/trace_event.h"
#include "base/win/win_util.h"

namespace zelium::startup_boost {

namespace {

// EcoQoS through Chromium's own helper, which keeps the process's other power
// throttling flags and does nothing before Windows 11 22H2 (where Windows can't
// report the state back, base::Process::GetPriority() relies on that).
void SetEcoQoS(base::win::ProcessPowerState state) {
  base::win::SetProcessEcoQoSState(base::GetCurrentProcessHandle(), state);
}

}  // namespace

BackgroundPriority::BackgroundPriority() = default;

BackgroundPriority::~BackgroundPriority() = default;

void BackgroundPriority::Lower() {
  if (state_ != State::kNormal) {
    return;
  }
  state_ = State::kLowered;
  TRACE_EVENT0("browser,startup", "StartupBoost::BackgroundPriority::Lower");
  VLOG(1) << "startup boost: EcoQoS while waiting";
  SetEcoQoS(base::win::ProcessPowerState::kEnabled);
}

void BackgroundPriority::Raise() {
  if (state_ != State::kLowered) {
    return;
  }
  state_ = State::kRaised;
  TRACE_EVENT0("browser,startup", "StartupBoost::BackgroundPriority::Raise");
  VLOG(1) << "startup boost: high QoS for the launch";
  SetEcoQoS(base::win::ProcessPowerState::kDisabled);
}

void BackgroundPriority::Restore() {
  if (state_ == State::kNormal) {
    return;
  }
  state_ = State::kNormal;
  TRACE_EVENT0("browser,startup", "StartupBoost::BackgroundPriority::Restore");
  VLOG(1) << "startup boost: the QoS Windows decides";
  SetEcoQoS(base::win::ProcessPowerState::kUnset);
}

}  // namespace zelium::startup_boost
