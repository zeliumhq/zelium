// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_OMNIBOX_ROWS_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_OMNIBOX_ROWS_HOOKS_H_

#include "third_party/skia/include/core/SkColor.h"

class OmniboxMatchCellView;
class OmniboxTextView;
struct AutocompleteMatch;

namespace gfx {
class Rect;
class RenderText;
}  // namespace gfx

namespace views {
class MdTextButton;
class View;
}  // namespace views

// zelium: what omnibox_match_cell_view.cc, omnibox_result_view.cc,
// omnibox_suggestion_button_row_view.cc and omnibox_text_view.cc call of
// zelium's code for the suggestions' rows, besides common_hooks.h, which says
// why. Each declaration is a copy of one in the header named above it, which
// has its documentation.
namespace zelium {

// powerbar.h
bool SetPowerbarRowTexts(OmniboxMatchCellView& cell,
                         const AutocompleteMatch& match);
bool LayoutPowerbarRow(OmniboxMatchCellView& cell, const gfx::Rect& bounds);
void StylePowerbarRowText(const OmniboxTextView& text_view,
                          gfx::RenderText& render_text);
int GetPowerbarRowImageIndent(const views::View& cell, int value);
int GetPowerbarRowTextIndent(const views::View& cell, int value);
int GetPowerbarRowEndInset(const views::View& cell, int value);
float GetPowerbarRowRadius(const views::View& row, float radius);
void UpdatePowerbarRowEnd(OmniboxMatchCellView& cell,
                          views::View& button_row,
                          const views::View& remove_button,
                          bool active);
void StylePowerbarRowButton(views::MdTextButton& button);
void TintPowerbarRowButton(const views::View& button,
                           SkColor& fill,
                           SkColor& stroke);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_OMNIBOX_ROWS_HOOKS_H_
