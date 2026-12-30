// Copyright 2026 The zelium Authors
// Use, redistribution and modification are governed by the GPL-3.0 license.

#ifndef CHROME_BROWSER_PROFILES_ZELIUM_PROFILE_SELECTION_H_
#define CHROME_BROWSER_PROFILES_ZELIUM_PROFILE_SELECTION_H_

#include <cstdint>
#include <string>
#include <string_view>

namespace zelium::profiles {

// Compare only metadata. A stale preference must never authorize loading a
// profile to discover whether it is eligible.
class AutomaticSelection {
 public:
  AutomaticSelection(std::string_view selected, std::string_view last)
      : selected_(selected), last_(last) {}

  void Consider(const std::string& id, int64_t active_time, bool restricted) {
    if (restricted || id.empty()) {
      return;
    }
    const int priority = id == selected_ ? 2 : id == last_ ? 1 : 0;
    if (priority > best_priority_ ||
        (priority == best_priority_ && active_time > best_time_)) {
      best_ = id;
      best_time_ = active_time;
      best_priority_ = priority;
    }
  }

  const std::string& result() const { return best_; }

 private:
  const std::string_view selected_;
  const std::string_view last_;
  std::string best_;
  int64_t best_time_ = 0;
  int best_priority_ = -1;
};

template <typename CheckInterface>
bool MayLoad(std::string_view required,
             bool manual_selection,
             CheckInterface check_interface) {
  return required.empty() || (manual_selection && check_interface(required));
}

}  // namespace zelium::profiles

#endif  // CHROME_BROWSER_PROFILES_ZELIUM_PROFILE_SELECTION_H_
