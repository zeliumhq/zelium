// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_BACKGROUND_ZELIUM_STARTUP_BOOST_PRIORITY_WIN_H_
#define CHROME_BROWSER_BACKGROUND_ZELIUM_STARTUP_BOOST_PRIORITY_WIN_H_

namespace zelium::startup_boost {

// The priority of the browser process while a background launch waits for the
// user without windows (docs/startup-boost.md, "Priority while waiting"):
// EcoQoS, so Windows runs it on efficient cores at efficient frequencies, and
// nothing else. The children's EcoQoS is left to Chromium
// (base::Process::SetPriority() for renderers).
//
// On purpose not:
// - MEMORY_PRIORITY_VERY_LOW: it saves no memory, it only makes the pages the
//   waiting process warms up (the profile, uBlock Origin's V8 heap) the first
//   to go under memory pressure, which undoes Startup boost. A page keeps the
//   memory priority it was faulted in with, so they would stay at priority 1
//   after the user's launch, and the children inherit it.
// - IDLE_PRIORITY_CLASS: any busy program would delay the UI thread that
//   takes the process singleton's WM_COPYDATA from the user's launch, and
//   every child would inherit it.
// - EmptyWorkingSet(): the first window would fault its pages back in from
//   the page file, which is the slow start Startup boost exists to avoid.
//
// UI thread only.
class BackgroundPriority {
 public:
  BackgroundPriority();
  BackgroundPriority(const BackgroundPriority&) = delete;
  BackgroundPriority& operator=(const BackgroundPriority&) = delete;
  ~BackgroundPriority();

  // The background launch starts to wait: EcoQoS on. Nothing unless the
  // process has the normal priority.
  void Lower();

  // The user launches Zelium, or a window opens: EcoQoS explicitly off (high
  // QoS), so Windows' heuristics can't hold back a process that has no window
  // yet. Nothing unless Lower() came first.
  void Raise();

  // The process waits no more, or ends: EcoQoS unset, so Windows decides, as
  // for a browser that never waited. Nothing unless Lower() came first.
  void Restore();

 private:
  enum class State {
    kNormal,
    kLowered,
    kRaised,
  };

  State state_ = State::kNormal;
};

}  // namespace zelium::startup_boost

#endif  // CHROME_BROWSER_BACKGROUND_ZELIUM_STARTUP_BOOST_PRIORITY_WIN_H_
