// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/omnibox/zelium/powerbar_state.h"

namespace zelium {

namespace {

// Compared, never dereferenced: the field may be gone.
const void* g_powerbar_field = nullptr;

}  // namespace

void SetPowerbarField(const LocationBar* location_bar, bool in_powerbar) {
  if (in_powerbar) {
    g_powerbar_field = location_bar;
  } else if (g_powerbar_field == location_bar) {
    g_powerbar_field = nullptr;
  }
}

bool IsPowerbarField(const LocationBar* location_bar) {
  return location_bar && g_powerbar_field == location_bar;
}

int GetPowerbarRowHeight(const views::View& row) {
  return IsInClassicPowerbarCard(row) ? 38 : 40;
}

int GetPowerbarRowSideInset() {
  return 8;
}

int GetPowerbarRowsBottomPadding() {
  return 8;
}

}  // namespace zelium
