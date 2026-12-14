// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_COLOR_ZELIUM_COLOR_MIXER_H_
#define CHROME_BROWSER_UI_COLOR_ZELIUM_COLOR_MIXER_H_

namespace ui {
class ColorProvider;
struct ColorProviderKey;
}  // namespace ui

// zelium: the colours of the vertical layout's surface (kColorZelium*): the
// tinted sidebar that also shows around the page, the cards on it and the
// page's edge. See docs/compact-layout.md.
void AddZeliumColorMixer(ui::ColorProvider* provider,
                         const ui::ColorProviderKey& key);

#endif  // CHROME_BROWSER_UI_COLOR_ZELIUM_COLOR_MIXER_H_
