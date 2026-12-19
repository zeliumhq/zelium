// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "ui/views/controls/menu/menu_icons.h"

#include <iterator>
#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/notreached.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/image/canvas_image_source.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/vector_icon_types.h"

namespace views {

namespace {

// Lucide's icons on their own 24 unit canvas with a stroke of 2, as
// lucide-static 1.91.0 draws them, under the licence in LUCIDE_LICENSE. Each
// element of an SVG is a contour of one stroked path. The caps are round as
// lucide's are, but the joins are mitred, which at 14 DIP lands a tenth of a
// pixel from lucide's round ones.
// clang-format off
// lucide "activity".
constexpr gfx::PathElement kActivityPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 22, 12,
    gfx::LINE_TO, 19.52f, 12,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 17.59f, 13.46f,
    gfx::LINE_TO, 15.24f, 21.82f,
    gfx::ARC_TO, 0.25f, 0.25f, 0, 0, 1, 14.76f, 21.82f,
    gfx::LINE_TO, 9.24f, 2.18f,
    gfx::ARC_TO, 0.25f, 0.25f, 0, 0, 0, 8.76f, 2.18f,
    gfx::LINE_TO, 6.41f, 10.54f,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 4.49f, 12,
    gfx::LINE_TO, 2, 12
};

// lucide "app-window".
constexpr gfx::PathElement kAppWindowPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::ROUND_RECT, 2, 4, 20, 16, 2,
    gfx::MOVE_TO, 14, 4,
    gfx::LINE_TO, 14, 8,
    gfx::MOVE_TO, 18, 4,
    gfx::LINE_TO, 18, 8,
    gfx::MOVE_TO, 2, 8,
    gfx::LINE_TO, 22, 8
};

// lucide "arrow-down-to-line".
constexpr gfx::PathElement kArrowDownToLinePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 12, 17,
    gfx::LINE_TO, 12, 3,
    gfx::MOVE_TO, 6, 11,
    gfx::LINE_TO, 12, 17,
    gfx::LINE_TO, 18, 11,
    gfx::MOVE_TO, 19, 21,
    gfx::LINE_TO, 5, 21
};

// lucide "arrow-down-up".
constexpr gfx::PathElement kArrowDownUpPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 3, 16,
    gfx::LINE_TO, 7, 20,
    gfx::LINE_TO, 11, 16,
    gfx::MOVE_TO, 7, 20,
    gfx::LINE_TO, 7, 4,
    gfx::MOVE_TO, 21, 8,
    gfx::LINE_TO, 17, 4,
    gfx::LINE_TO, 13, 8,
    gfx::MOVE_TO, 17, 4,
    gfx::LINE_TO, 17, 20
};

// lucide "arrow-left".
constexpr gfx::PathElement kArrowLeftPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::FLIPS_IN_RTL,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 12, 19,
    gfx::LINE_TO, 5, 12,
    gfx::LINE_TO, 12, 5,
    gfx::MOVE_TO, 19, 12,
    gfx::LINE_TO, 5, 12
};

// lucide "arrow-left-to-line".
constexpr gfx::PathElement kArrowLeftToLinePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 3, 19,
    gfx::LINE_TO, 3, 5,
    gfx::MOVE_TO, 13, 6,
    gfx::LINE_TO, 7, 12,
    gfx::LINE_TO, 13, 18,
    gfx::MOVE_TO, 7, 12,
    gfx::LINE_TO, 21, 12
};

// lucide "arrow-right".
constexpr gfx::PathElement kArrowRightPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::FLIPS_IN_RTL,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 5, 12,
    gfx::LINE_TO, 19, 12,
    gfx::MOVE_TO, 12, 5,
    gfx::LINE_TO, 19, 12,
    gfx::LINE_TO, 12, 19
};

// lucide "arrow-right-left".
constexpr gfx::PathElement kArrowRightLeftPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 16, 3,
    gfx::LINE_TO, 20, 7,
    gfx::LINE_TO, 16, 11,
    gfx::MOVE_TO, 20, 7,
    gfx::LINE_TO, 4, 7,
    gfx::MOVE_TO, 8, 21,
    gfx::LINE_TO, 4, 17,
    gfx::LINE_TO, 8, 13,
    gfx::MOVE_TO, 4, 17,
    gfx::LINE_TO, 20, 17
};

// lucide "arrow-right-to-line".
constexpr gfx::PathElement kArrowRightToLinePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 17, 12,
    gfx::LINE_TO, 3, 12,
    gfx::MOVE_TO, 11, 18,
    gfx::LINE_TO, 17, 12,
    gfx::LINE_TO, 11, 6,
    gfx::MOVE_TO, 21, 5,
    gfx::LINE_TO, 21, 19
};

// lucide "arrow-up-to-line".
constexpr gfx::PathElement kArrowUpToLinePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 5, 3,
    gfx::LINE_TO, 19, 3,
    gfx::MOVE_TO, 18, 13,
    gfx::LINE_TO, 12, 7,
    gfx::LINE_TO, 6, 13,
    gfx::MOVE_TO, 12, 7,
    gfx::LINE_TO, 12, 21
};

// lucide "audio-lines".
constexpr gfx::PathElement kAudioLinesPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 2, 10,
    gfx::LINE_TO, 2, 13,
    gfx::MOVE_TO, 6, 6,
    gfx::LINE_TO, 6, 17,
    gfx::MOVE_TO, 10, 3,
    gfx::LINE_TO, 10, 21,
    gfx::MOVE_TO, 14, 8,
    gfx::LINE_TO, 14, 15,
    gfx::MOVE_TO, 18, 5,
    gfx::LINE_TO, 18, 18,
    gfx::MOVE_TO, 22, 10,
    gfx::LINE_TO, 22, 13
};

// lucide "ban".
constexpr gfx::PathElement kBanPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::CIRCLE, 12, 12, 10,
    gfx::MOVE_TO, 4.929f, 4.929f,
    gfx::LINE_TO, 19.07f, 19.071f
};

// lucide "book-a".
constexpr gfx::PathElement kBookAPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 4, 19.5f,
    gfx::LINE_TO, 4, 4.5f,
    gfx::ARC_TO, 2.5f, 2.5f, 0, 0, 1, 6.5f, 2,
    gfx::LINE_TO, 19, 2,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 20, 3,
    gfx::LINE_TO, 20, 21,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 19, 22,
    gfx::LINE_TO, 6.5f, 22,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 6.5f, 17,
    gfx::LINE_TO, 20, 17,
    gfx::MOVE_TO, 8, 13,
    gfx::LINE_TO, 12, 6,
    gfx::LINE_TO, 16, 13,
    gfx::MOVE_TO, 9.1f, 11,
    gfx::LINE_TO, 14.8f, 11
};

// lucide "bookmark".
constexpr gfx::PathElement kBookmarkPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 17, 3,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 19, 5,
    gfx::LINE_TO, 19, 20,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 17.504f, 20.868f,
    gfx::LINE_TO, 12.992f, 18.29f,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 11.008f, 18.29f,
    gfx::LINE_TO, 6.496f, 20.868f,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 5, 20,
    gfx::LINE_TO, 5, 5,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 7, 3,
    gfx::CLOSE
};

// lucide "bookmark-plus".
constexpr gfx::PathElement kBookmarkPlusPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 12, 7,
    gfx::LINE_TO, 12, 13,
    gfx::MOVE_TO, 15, 10,
    gfx::LINE_TO, 9, 10,
    gfx::MOVE_TO, 17, 3,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 19, 5,
    gfx::LINE_TO, 19, 20,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 17.504f, 20.868f,
    gfx::LINE_TO, 12.992f, 18.29f,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 11.008f, 18.29f,
    gfx::LINE_TO, 6.496f, 20.868f,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 5, 20,
    gfx::LINE_TO, 5, 5,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 7, 3,
    gfx::CLOSE
};

// lucide "book-minus".
constexpr gfx::PathElement kBookMinusPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 4, 19.5f,
    gfx::LINE_TO, 4, 4.5f,
    gfx::ARC_TO, 2.5f, 2.5f, 0, 0, 1, 6.5f, 2,
    gfx::LINE_TO, 19, 2,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 20, 3,
    gfx::LINE_TO, 20, 21,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 19, 22,
    gfx::LINE_TO, 6.5f, 22,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 6.5f, 17,
    gfx::LINE_TO, 20, 17,
    gfx::MOVE_TO, 9, 10,
    gfx::LINE_TO, 15, 10
};

// lucide "book-open".
constexpr gfx::PathElement kBookOpenPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 12, 5,
    gfx::LINE_TO, 12, 21,
    gfx::MOVE_TO, 20.001f, 19,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 22, 17,
    gfx::LINE_TO, 22, 5,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 20.001f, 3,
    gfx::LINE_TO, 16, 3.002f,
    gfx::ARC_TO, 5, 5, 0, 0, 0, 12, 5,
    gfx::ARC_TO, 5, 5, 0, 0, 0, 8, 3,
    gfx::LINE_TO, 4, 3,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 2, 5,
    gfx::LINE_TO, 2, 17,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 3.999f, 19,
    gfx::LINE_TO, 8, 19,
    gfx::ARC_TO, 5, 5, 0, 0, 1, 12, 21,
    gfx::ARC_TO, 5, 5, 0, 0, 1, 16, 19,
    gfx::CLOSE
};

// lucide "book-open-text".
constexpr gfx::PathElement kBookOpenTextPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 12, 5,
    gfx::LINE_TO, 12, 21,
    gfx::MOVE_TO, 16, 13,
    gfx::LINE_TO, 18, 13,
    gfx::MOVE_TO, 16, 9,
    gfx::LINE_TO, 18, 9,
    gfx::MOVE_TO, 20.001f, 19,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 22, 17,
    gfx::LINE_TO, 22, 5,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 20.001f, 3,
    gfx::LINE_TO, 16, 3.002f,
    gfx::ARC_TO, 5, 5, 0, 0, 0, 12, 5,
    gfx::ARC_TO, 5, 5, 0, 0, 0, 8, 3,
    gfx::LINE_TO, 4, 3,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 2, 5,
    gfx::LINE_TO, 2, 17,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 3.999f, 19,
    gfx::LINE_TO, 8, 19,
    gfx::ARC_TO, 5, 5, 0, 0, 1, 12, 21,
    gfx::ARC_TO, 5, 5, 0, 0, 1, 16, 19,
    gfx::CLOSE,
    gfx::MOVE_TO, 6, 13,
    gfx::LINE_TO, 8, 13,
    gfx::MOVE_TO, 6, 9,
    gfx::LINE_TO, 8, 9
};

// lucide "book-plus".
constexpr gfx::PathElement kBookPlusPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 12, 7,
    gfx::LINE_TO, 12, 13,
    gfx::MOVE_TO, 4, 19.5f,
    gfx::LINE_TO, 4, 4.5f,
    gfx::ARC_TO, 2.5f, 2.5f, 0, 0, 1, 6.5f, 2,
    gfx::LINE_TO, 19, 2,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 20, 3,
    gfx::LINE_TO, 20, 21,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 19, 22,
    gfx::LINE_TO, 6.5f, 22,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 6.5f, 17,
    gfx::LINE_TO, 20, 17,
    gfx::MOVE_TO, 9, 10,
    gfx::LINE_TO, 15, 10
};

// lucide "building-2".
constexpr gfx::PathElement kBuilding2Path[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 10, 12,
    gfx::LINE_TO, 14, 12,
    gfx::MOVE_TO, 10, 8,
    gfx::LINE_TO, 14, 8,
    gfx::MOVE_TO, 14, 21,
    gfx::LINE_TO, 14, 18,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 10, 18,
    gfx::LINE_TO, 10, 21,
    gfx::MOVE_TO, 6, 10,
    gfx::LINE_TO, 4, 10,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 2, 12,
    gfx::LINE_TO, 2, 19,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 4, 21,
    gfx::LINE_TO, 20, 21,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 22, 19,
    gfx::LINE_TO, 22, 9,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 20, 7,
    gfx::LINE_TO, 18, 7,
    gfx::MOVE_TO, 6, 21,
    gfx::LINE_TO, 6, 5,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 8, 3,
    gfx::LINE_TO, 16, 3,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 18, 5,
    gfx::LINE_TO, 18, 21
};

// lucide "captions".
constexpr gfx::PathElement kCaptionsPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::ROUND_RECT, 3, 5, 18, 14, 2,
    gfx::MOVE_TO, 7, 15,
    gfx::LINE_TO, 11, 15,
    gfx::MOVE_TO, 15, 15,
    gfx::LINE_TO, 17, 15,
    gfx::MOVE_TO, 7, 11,
    gfx::LINE_TO, 9, 11,
    gfx::MOVE_TO, 13, 11,
    gfx::LINE_TO, 17, 11
};

// lucide "cast".
constexpr gfx::PathElement kCastPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 2, 8,
    gfx::LINE_TO, 2, 6,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 4, 4,
    gfx::LINE_TO, 20, 4,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 22, 6,
    gfx::LINE_TO, 22, 18,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 20, 20,
    gfx::LINE_TO, 14, 20,
    gfx::MOVE_TO, 2, 12,
    gfx::ARC_TO, 9, 9, 0, 0, 1, 10, 20,
    gfx::MOVE_TO, 2, 16,
    gfx::ARC_TO, 5, 5, 0, 0, 1, 6, 20,
    gfx::MOVE_TO, 2, 20,
    gfx::LINE_TO, 2.01f, 20
};

// lucide "check".
constexpr gfx::PathElement kCheckPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 20, 6,
    gfx::LINE_TO, 9, 17,
    gfx::LINE_TO, 4, 12
};

// lucide "chevron-right".
constexpr gfx::PathElement kChevronRightPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::FLIPS_IN_RTL,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 9, 18,
    gfx::LINE_TO, 15, 12,
    gfx::LINE_TO, 9, 6
};

// lucide "chevrons-down".
constexpr gfx::PathElement kChevronsDownPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 7, 6,
    gfx::LINE_TO, 12, 11,
    gfx::LINE_TO, 17, 6,
    gfx::MOVE_TO, 7, 13,
    gfx::LINE_TO, 12, 18,
    gfx::LINE_TO, 17, 13
};

// lucide "chevrons-up".
constexpr gfx::PathElement kChevronsUpPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 17, 11,
    gfx::LINE_TO, 12, 6,
    gfx::LINE_TO, 7, 11,
    gfx::MOVE_TO, 17, 18,
    gfx::LINE_TO, 12, 13,
    gfx::LINE_TO, 7, 18
};

// lucide "circle-check".
constexpr gfx::PathElement kCircleCheckPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::CIRCLE, 12, 12, 10,
    gfx::MOVE_TO, 16, 9,
    gfx::LINE_TO, 10.5f, 14.5f,
    gfx::LINE_TO, 8, 12
};

// lucide "circle-dot".
constexpr gfx::PathElement kCircleDotPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::CIRCLE, 12, 12, 1,
    gfx::CIRCLE, 12, 12, 10
};

// lucide "circle-small".
constexpr gfx::PathElement kCircleSmallPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::CIRCLE, 12, 12, 6
};

// lucide "clipboard-paste".
constexpr gfx::PathElement kClipboardPastePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 12, 14,
    gfx::LINE_TO, 20, 14,
    gfx::MOVE_TO, 16, 4,
    gfx::LINE_TO, 18, 4,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 20, 6,
    gfx::LINE_TO, 20, 8.37f,
    gfx::MOVE_TO, 17, 17,
    gfx::LINE_TO, 20, 14,
    gfx::LINE_TO, 17, 11,
    gfx::MOVE_TO, 8, 4,
    gfx::LINE_TO, 6, 4,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 4, 6,
    gfx::LINE_TO, 4, 20,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 6, 22,
    gfx::LINE_TO, 18, 22,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 20, 20,
    gfx::LINE_TO, 20, 19.63f,
    gfx::ROUND_RECT, 8, 2, 8, 4, 1
};

// lucide "clipboard-type".
constexpr gfx::PathElement kClipboardTypePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::ROUND_RECT, 8, 2, 8, 4, 1,
    gfx::MOVE_TO, 16, 4,
    gfx::LINE_TO, 18, 4,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 20, 6,
    gfx::LINE_TO, 20, 20,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 18, 22,
    gfx::LINE_TO, 6, 22,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 4, 20,
    gfx::LINE_TO, 4, 6,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 6, 4,
    gfx::LINE_TO, 8, 4,
    gfx::MOVE_TO, 9, 12,
    gfx::LINE_TO, 9, 11,
    gfx::LINE_TO, 15, 11,
    gfx::LINE_TO, 15, 12,
    gfx::MOVE_TO, 11, 17,
    gfx::LINE_TO, 13, 17,
    gfx::MOVE_TO, 12, 11,
    gfx::LINE_TO, 12, 17
};

// lucide "code-xml".
constexpr gfx::PathElement kCodeXmlPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 18, 16,
    gfx::LINE_TO, 22, 12,
    gfx::LINE_TO, 18, 8,
    gfx::MOVE_TO, 6, 8,
    gfx::LINE_TO, 2, 12,
    gfx::LINE_TO, 6, 16,
    gfx::MOVE_TO, 14.5f, 4,
    gfx::LINE_TO, 9.5f, 20
};

// lucide "columns-2".
constexpr gfx::PathElement kColumns2Path[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::ROUND_RECT, 3, 3, 18, 18, 2,
    gfx::MOVE_TO, 12, 3,
    gfx::LINE_TO, 12, 21
};

// lucide "copy".
constexpr gfx::PathElement kCopyPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::ROUND_RECT, 8, 8, 14, 14, 2,
    gfx::MOVE_TO, 4, 16,
    gfx::CUBIC_TO, 2.9f, 16, 2, 15.1f, 2, 14,
    gfx::LINE_TO, 2, 4,
    gfx::CUBIC_TO, 2, 2.9f, 2.9f, 2, 4, 2,
    gfx::LINE_TO, 14, 2,
    gfx::CUBIC_TO, 15.1f, 2, 16, 2.9f, 16, 4
};

// lucide "copy-plus".
constexpr gfx::PathElement kCopyPlusPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 15, 12,
    gfx::LINE_TO, 15, 18,
    gfx::MOVE_TO, 12, 15,
    gfx::LINE_TO, 18, 15,
    gfx::ROUND_RECT, 8, 8, 14, 14, 2,
    gfx::MOVE_TO, 4, 16,
    gfx::CUBIC_TO, 2.9f, 16, 2, 15.1f, 2, 14,
    gfx::LINE_TO, 2, 4,
    gfx::CUBIC_TO, 2, 2.9f, 2.9f, 2, 4, 2,
    gfx::LINE_TO, 14, 2,
    gfx::CUBIC_TO, 15.1f, 2, 16, 2.9f, 16, 4
};

// lucide "copy-x".
constexpr gfx::PathElement kCopyXPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 4, 16,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 2, 14,
    gfx::LINE_TO, 2, 4,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 4, 2,
    gfx::LINE_TO, 14, 2,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 16, 4,
    gfx::ROUND_RECT, 8, 8, 14, 14, 2,
    gfx::MOVE_TO, 12.5f, 12.5f,
    gfx::LINE_TO, 17.5f, 17.5f,
    gfx::MOVE_TO, 12.5f, 17.5f,
    gfx::LINE_TO, 17.5f, 12.5f
};

// lucide "download".
constexpr gfx::PathElement kDownloadPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 12, 15,
    gfx::LINE_TO, 12, 3,
    gfx::MOVE_TO, 21, 15,
    gfx::LINE_TO, 21, 19,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 19, 21,
    gfx::LINE_TO, 5, 21,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 3, 19,
    gfx::LINE_TO, 3, 15,
    gfx::MOVE_TO, 7, 10,
    gfx::LINE_TO, 12, 15,
    gfx::LINE_TO, 17, 10
};

// lucide "earth".
constexpr gfx::PathElement kEarthPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 21.54f, 15,
    gfx::LINE_TO, 17, 15,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 15, 17,
    gfx::LINE_TO, 15, 21.54f,
    gfx::MOVE_TO, 7, 3.34f,
    gfx::LINE_TO, 7, 5,
    gfx::ARC_TO, 3, 3, 0, 0, 0, 10, 8,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 12, 10,
    gfx::CUBIC_TO, 12, 11.1f, 12.9f, 12, 14, 12,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 16, 10,
    gfx::CUBIC_TO, 16, 8.9f, 16.9f, 8, 18, 8,
    gfx::LINE_TO, 21.17f, 8,
    gfx::MOVE_TO, 11, 21.95f,
    gfx::LINE_TO, 11, 18,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 9, 16,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 7, 14,
    gfx::LINE_TO, 7, 13,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 5, 11,
    gfx::LINE_TO, 2.05f, 11,
    gfx::CIRCLE, 12, 12, 10
};

// lucide "eraser".
constexpr gfx::PathElement kEraserPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 21, 21,
    gfx::LINE_TO, 8, 21,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 6.58f, 20.413f,
    gfx::LINE_TO, 2.586f, 16.414f,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 2.586f, 13.586f,
    gfx::LINE_TO, 12.586f, 3.586f,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 15.415f, 3.586f,
    gfx::LINE_TO, 21.414f, 9.586f,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 21.414f, 12.414f,
    gfx::LINE_TO, 12.834f, 21,
    gfx::MOVE_TO, 5.082f, 11.09f,
    gfx::LINE_TO, 13.91f, 19.918f
};

// lucide "eye".
constexpr gfx::PathElement kEyePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 2.062f, 12.348f,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 2.062f, 11.652f,
    gfx::ARC_TO, 10.75f, 10.75f, 0, 0, 1, 21.938f, 11.652f,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 21.938f, 12.348f,
    gfx::ARC_TO, 10.75f, 10.75f, 0, 0, 1, 2.062f, 12.348f,
    gfx::CIRCLE, 12, 12, 3
};

// lucide "eye-off".
constexpr gfx::PathElement kEyeOffPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 10.733f, 5.076f,
    gfx::ARC_TO, 10.744f, 10.744f, 0, 0, 1, 21.938f, 11.651f,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 21.938f, 12.347f,
    gfx::ARC_TO, 10.8f, 10.8f, 0, 0, 1, 20.494f, 14.837f,
    gfx::MOVE_TO, 14.084f, 14.158f,
    gfx::ARC_TO, 3, 3, 0, 0, 1, 9.842f, 9.916f,
    gfx::MOVE_TO, 17.479f, 17.499f,
    gfx::ARC_TO, 10.75f, 10.75f, 0, 0, 1, 2.062f, 12.348f,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 2.062f, 11.652f,
    gfx::ARC_TO, 10.75f, 10.75f, 0, 0, 1, 6.508f, 6.509f,
    gfx::MOVE_TO, 2, 2,
    gfx::LINE_TO, 22, 22
};

// lucide "file".
constexpr gfx::PathElement kFilePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 6, 22,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 4, 20,
    gfx::LINE_TO, 4, 4,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 6, 2,
    gfx::LINE_TO, 14, 2,
    gfx::ARC_TO, 2.4f, 2.4f, 0, 0, 1, 15.704f, 2.706f,
    gfx::LINE_TO, 19.292f, 6.294f,
    gfx::ARC_TO, 2.4f, 2.4f, 0, 0, 1, 20, 8,
    gfx::LINE_TO, 20, 20,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 18, 22,
    gfx::CLOSE,
    gfx::MOVE_TO, 14, 2,
    gfx::LINE_TO, 14, 7,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 15, 8,
    gfx::LINE_TO, 20, 8
};

// lucide "file-check".
constexpr gfx::PathElement kFileCheckPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 6, 22,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 4, 20,
    gfx::LINE_TO, 4, 4,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 6, 2,
    gfx::LINE_TO, 14, 2,
    gfx::ARC_TO, 2.4f, 2.4f, 0, 0, 1, 15.704f, 2.706f,
    gfx::LINE_TO, 19.292f, 6.294f,
    gfx::ARC_TO, 2.4f, 2.4f, 0, 0, 1, 20, 8,
    gfx::LINE_TO, 20, 20,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 18, 22,
    gfx::CLOSE,
    gfx::MOVE_TO, 14, 2,
    gfx::LINE_TO, 14, 7,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 15, 8,
    gfx::LINE_TO, 20, 8,
    gfx::MOVE_TO, 9, 15,
    gfx::LINE_TO, 11, 17,
    gfx::LINE_TO, 15, 13
};

// lucide "file-clock".
constexpr gfx::PathElement kFileClockPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 14, 2,
    gfx::LINE_TO, 14, 7,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 15, 8,
    gfx::LINE_TO, 20, 8,
    gfx::MOVE_TO, 14.5f, 22,
    gfx::LINE_TO, 18, 22,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 20, 20,
    gfx::LINE_TO, 20, 8,
    gfx::ARC_TO, 2.4f, 2.4f, 0, 0, 0, 19.294f, 6.294f,
    gfx::LINE_TO, 15.706f, 2.706f,
    gfx::ARC_TO, 2.4f, 2.4f, 0, 0, 0, 14, 2,
    gfx::LINE_TO, 6, 2,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 4, 4,
    gfx::LINE_TO, 4, 8.512f,
    gfx::MOVE_TO, 7, 15.5f,
    gfx::LINE_TO, 7, 17.2f,
    gfx::LINE_TO, 8, 17.825f,
    gfx::CIRCLE, 7, 17, 5
};

// lucide "folder-open".
constexpr gfx::PathElement kFolderOpenPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 6, 14,
    gfx::LINE_TO, 7.5f, 11.1f,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 9.24f, 10,
    gfx::LINE_TO, 20, 10,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 21.94f, 12.5f,
    gfx::LINE_TO, 20.4f, 18.5f,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 18.45f, 20,
    gfx::LINE_TO, 4, 20,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 2, 18,
    gfx::LINE_TO, 2, 5,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 4, 3,
    gfx::LINE_TO, 7.9f, 3,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 9.59f, 3.9f,
    gfx::LINE_TO, 10.4f, 5.1f,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 12.07f, 6,
    gfx::LINE_TO, 18, 6,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 20, 8,
    gfx::LINE_TO, 20, 10
};

// lucide "folder-plus".
constexpr gfx::PathElement kFolderPlusPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 12, 10,
    gfx::LINE_TO, 12, 16,
    gfx::MOVE_TO, 9, 13,
    gfx::LINE_TO, 15, 13,
    gfx::MOVE_TO, 20, 20,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 22, 18,
    gfx::LINE_TO, 22, 8,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 20, 6,
    gfx::LINE_TO, 12.1f, 6,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 10.41f, 5.1f,
    gfx::LINE_TO, 9.6f, 3.9f,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 7.93f, 3,
    gfx::LINE_TO, 4, 3,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 2, 5,
    gfx::LINE_TO, 2, 18,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 4, 20,
    gfx::CLOSE
};

// lucide "globe".
constexpr gfx::PathElement kGlobePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::CIRCLE, 12, 12, 10,
    gfx::MOVE_TO, 12, 2,
    gfx::ARC_TO, 14.5f, 14.5f, 0, 0, 0, 12, 22,
    gfx::ARC_TO, 14.5f, 14.5f, 0, 0, 0, 12, 2,
    gfx::MOVE_TO, 2, 12,
    gfx::LINE_TO, 22, 12
};

// lucide "grid-2x2-plus".
constexpr gfx::PathElement kGrid2x2PlusPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 12, 3,
    gfx::LINE_TO, 12, 20,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 11, 21,
    gfx::LINE_TO, 5, 21,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 3, 19,
    gfx::LINE_TO, 3, 5,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 5, 3,
    gfx::LINE_TO, 19, 3,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 21, 5,
    gfx::LINE_TO, 21, 11,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 20, 12,
    gfx::LINE_TO, 3, 12,
    gfx::MOVE_TO, 16, 19,
    gfx::LINE_TO, 22, 19,
    gfx::MOVE_TO, 19, 22,
    gfx::LINE_TO, 19, 16
};

// lucide "grid-2x2-x".
constexpr gfx::PathElement kGrid2x2XPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 12, 3,
    gfx::LINE_TO, 12, 20,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 11, 21,
    gfx::LINE_TO, 5, 21,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 3, 19,
    gfx::LINE_TO, 3, 5,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 5, 3,
    gfx::LINE_TO, 19, 3,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 21, 5,
    gfx::LINE_TO, 21, 11,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 20, 12,
    gfx::LINE_TO, 3, 12,
    gfx::MOVE_TO, 16.5f, 16.5f,
    gfx::LINE_TO, 21.5f, 21.5f,
    gfx::MOVE_TO, 16.5f, 21.5f,
    gfx::LINE_TO, 21.5f, 16.5f
};

// lucide "grip".
constexpr gfx::PathElement kGripPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::CIRCLE, 12, 5, 1,
    gfx::CIRCLE, 19, 5, 1,
    gfx::CIRCLE, 5, 5, 1,
    gfx::CIRCLE, 12, 12, 1,
    gfx::CIRCLE, 19, 12, 1,
    gfx::CIRCLE, 5, 12, 1,
    gfx::CIRCLE, 12, 19, 1,
    gfx::CIRCLE, 19, 19, 1,
    gfx::CIRCLE, 5, 19, 1
};

// lucide "group".
constexpr gfx::PathElement kGroupPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 3, 7,
    gfx::LINE_TO, 3, 5,
    gfx::CUBIC_TO, 3, 3.9f, 3.9f, 3, 5, 3,
    gfx::LINE_TO, 7, 3,
    gfx::MOVE_TO, 17, 3,
    gfx::LINE_TO, 19, 3,
    gfx::CUBIC_TO, 20.1f, 3, 21, 3.9f, 21, 5,
    gfx::LINE_TO, 21, 7,
    gfx::MOVE_TO, 21, 17,
    gfx::LINE_TO, 21, 19,
    gfx::CUBIC_TO, 21, 20.1f, 20.1f, 21, 19, 21,
    gfx::LINE_TO, 17, 21,
    gfx::MOVE_TO, 7, 21,
    gfx::LINE_TO, 5, 21,
    gfx::CUBIC_TO, 3.9f, 21, 3, 20.1f, 3, 19,
    gfx::LINE_TO, 3, 17,
    gfx::ROUND_RECT, 7, 7, 7, 5, 1,
    gfx::ROUND_RECT, 10, 12, 7, 5, 1
};

// lucide "hat-glasses".
constexpr gfx::PathElement kHatGlassesPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 14, 18,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 10, 18,
    gfx::MOVE_TO, 19, 11,
    gfx::LINE_TO, 16.89f, 4.343f,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 14.138f, 3.195f,
    gfx::LINE_TO, 12.862f, 3.805f,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 12, 4,
    gfx::LINE_TO, 8.5f, 4,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 6.575f, 5.456f,
    gfx::LINE_TO, 5, 11,
    gfx::MOVE_TO, 2, 11,
    gfx::LINE_TO, 22, 11,
    gfx::CIRCLE, 17, 18, 3,
    gfx::CIRCLE, 7, 18, 3
};

// lucide "history".
constexpr gfx::PathElement kHistoryPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 3, 12,
    gfx::ARC_TO, 9, 9, 0, 1, 0, 12, 3,
    gfx::ARC_TO, 9.75f, 9.75f, 0, 0, 0, 5.26f, 5.74f,
    gfx::LINE_TO, 3, 8,
    gfx::MOVE_TO, 3, 3,
    gfx::LINE_TO, 3, 8,
    gfx::LINE_TO, 8, 8,
    gfx::MOVE_TO, 12, 7,
    gfx::LINE_TO, 12, 12,
    gfx::LINE_TO, 16, 14
};

// lucide "house".
constexpr gfx::PathElement kHousePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 15, 21,
    gfx::LINE_TO, 15, 13,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 14, 12,
    gfx::LINE_TO, 10, 12,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 9, 13,
    gfx::LINE_TO, 9, 21,
    gfx::MOVE_TO, 3, 10,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 3.709f, 8.472f,
    gfx::LINE_TO, 10.709f, 2.472f,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 13.291f, 2.472f,
    gfx::LINE_TO, 20.291f, 8.472f,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 21, 10,
    gfx::LINE_TO, 21, 19,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 19, 21,
    gfx::LINE_TO, 5, 21,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 3, 19,
    gfx::CLOSE
};

// lucide "image".
constexpr gfx::PathElement kImagePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::ROUND_RECT, 3, 3, 18, 18, 2,
    gfx::CIRCLE, 9, 9, 2,
    gfx::MOVE_TO, 21, 15,
    gfx::LINE_TO, 17.914f, 11.914f,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 15.086f, 11.914f,
    gfx::LINE_TO, 6, 21
};

// lucide "info".
constexpr gfx::PathElement kInfoPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::CIRCLE, 12, 12, 10,
    gfx::MOVE_TO, 12, 16,
    gfx::LINE_TO, 12, 12,
    gfx::MOVE_TO, 12, 8,
    gfx::LINE_TO, 12.01f, 8
};

// lucide "key-round".
constexpr gfx::PathElement kKeyRoundPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 2.586f, 17.414f,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 2, 18.828f,
    gfx::LINE_TO, 2, 21,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 3, 22,
    gfx::LINE_TO, 6, 22,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 7, 21,
    gfx::LINE_TO, 7, 20,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 8, 19,
    gfx::LINE_TO, 9, 19,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 10, 18,
    gfx::LINE_TO, 10, 17,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 11, 16,
    gfx::LINE_TO, 11.172f, 16,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 12.586f, 15.414f,
    gfx::LINE_TO, 13.4f, 14.6f,
    gfx::ARC_TO, 6.5f, 6.5f, 0, 1, 0, 9.4f, 10.6f,
    gfx::CLOSE,
    gfx::CIRCLE, 16.5f, 7.5f, 0.5f
};

// lucide "delete".
constexpr gfx::PathElement kKeyBackspacePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 10, 5,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 8.656f, 5.519f,
    gfx::LINE_TO, 2.328f, 11.259f,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 2.328f, 12.74f,
    gfx::LINE_TO, 8.656f, 18.481f,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 10, 19,
    gfx::LINE_TO, 20, 19,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 22, 17,
    gfx::LINE_TO, 22, 7,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 20, 5,
    gfx::CLOSE,
    gfx::MOVE_TO, 12, 9,
    gfx::LINE_TO, 18, 15,
    gfx::MOVE_TO, 18, 9,
    gfx::LINE_TO, 12, 15
};

// lucide "arrow-down".
constexpr gfx::PathElement kKeyDownPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 12, 5,
    gfx::LINE_TO, 12, 19,
    gfx::MOVE_TO, 19, 12,
    gfx::LINE_TO, 12, 19,
    gfx::LINE_TO, 5, 12
};

// lucide "corner-down-left".
constexpr gfx::PathElement kKeyEnterPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 20, 4,
    gfx::LINE_TO, 20, 11,
    gfx::ARC_TO, 4, 4, 0, 0, 1, 16, 15,
    gfx::LINE_TO, 4, 15,
    gfx::MOVE_TO, 9, 10,
    gfx::LINE_TO, 4, 15,
    gfx::LINE_TO, 9, 20
};

// lucide "arrow-left".
constexpr gfx::PathElement kKeyLeftPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 12, 19,
    gfx::LINE_TO, 5, 12,
    gfx::LINE_TO, 12, 5,
    gfx::MOVE_TO, 19, 12,
    gfx::LINE_TO, 5, 12
};

// lucide "arrow-right".
constexpr gfx::PathElement kKeyRightPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 5, 12,
    gfx::LINE_TO, 19, 12,
    gfx::MOVE_TO, 12, 5,
    gfx::LINE_TO, 19, 12,
    gfx::LINE_TO, 12, 19
};

// lucide "arrow-big-up".
constexpr gfx::PathElement kKeyShiftPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 9, 19,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 10, 20,
    gfx::LINE_TO, 14, 20,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 15, 19,
    gfx::LINE_TO, 15, 13,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 16, 12,
    gfx::LINE_TO, 19.293f, 12,
    gfx::ARC_TO, 0.707f, 0.707f, 0, 0, 0, 19.793f, 10.793f,
    gfx::LINE_TO, 12.707f, 3.707f,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 11.293f, 3.707f,
    gfx::LINE_TO, 4.207f, 10.793f,
    gfx::ARC_TO, 0.707f, 0.707f, 0, 0, 0, 4.707f, 12,
    gfx::LINE_TO, 8, 12,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 9, 13,
    gfx::CLOSE
};

// lucide "space".
constexpr gfx::PathElement kKeySpacePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 22, 17,
    gfx::LINE_TO, 22, 18,
    gfx::CUBIC_TO, 22, 18.5f, 21.5f, 19, 21, 19,
    gfx::LINE_TO, 3, 19,
    gfx::CUBIC_TO, 2.5f, 19, 2, 18.5f, 2, 18,
    gfx::LINE_TO, 2, 17
};

// lucide "arrow-up".
constexpr gfx::PathElement kKeyUpPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 5, 12,
    gfx::LINE_TO, 12, 5,
    gfx::LINE_TO, 19, 12,
    gfx::MOVE_TO, 12, 19,
    gfx::LINE_TO, 12, 5
};

// lucide "languages".
constexpr gfx::PathElement kLanguagesPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 5, 8,
    gfx::LINE_TO, 11, 14,
    gfx::MOVE_TO, 4, 14,
    gfx::LINE_TO, 10, 8,
    gfx::LINE_TO, 12, 5,
    gfx::MOVE_TO, 2, 5,
    gfx::LINE_TO, 14, 5,
    gfx::MOVE_TO, 7, 2,
    gfx::LINE_TO, 8, 2,
    gfx::MOVE_TO, 22, 22,
    gfx::LINE_TO, 17, 12,
    gfx::LINE_TO, 12, 22,
    gfx::MOVE_TO, 14, 18,
    gfx::LINE_TO, 20, 18
};

// lucide "layers-plus".
constexpr gfx::PathElement kLayersPlusPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 12.83f, 2.18f,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 11.17f, 2.18f,
    gfx::LINE_TO, 2.6f, 6.08f,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 2.6f, 7.91f,
    gfx::LINE_TO, 11.18f, 11.82f,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 12.01f, 12,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 12.84f, 11.82f,
    gfx::LINE_TO, 21.42f, 7.92f,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 21.42f, 6.089f,
    gfx::CLOSE,
    gfx::MOVE_TO, 16, 17,
    gfx::LINE_TO, 22, 17,
    gfx::MOVE_TO, 19, 14,
    gfx::LINE_TO, 19, 20,
    gfx::MOVE_TO, 2, 12,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 2.58f, 12.91f,
    gfx::LINE_TO, 11.18f, 16.82f,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 12.005f, 16.998f,
    gfx::MOVE_TO, 2, 17,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 2.58f, 17.91f,
    gfx::LINE_TO, 11.18f, 21.82f,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 12.83f, 21.82f,
    gfx::LINE_TO, 14.946f, 20.858f
};

// lucide "layout-grid".
constexpr gfx::PathElement kLayoutGridPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::ROUND_RECT, 3, 3, 7, 7, 1,
    gfx::ROUND_RECT, 14, 3, 7, 7, 1,
    gfx::ROUND_RECT, 14, 14, 7, 7, 1,
    gfx::ROUND_RECT, 3, 14, 7, 7, 1
};

// lucide "library-big".
constexpr gfx::PathElement kLibraryBigPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::ROUND_RECT, 3, 3, 8, 18, 1,
    gfx::MOVE_TO, 7, 3,
    gfx::LINE_TO, 7, 21,
    gfx::MOVE_TO, 20.4f, 18.9f,
    gfx::CUBIC_TO, 20.6f, 19.4f, 20.3f, 20, 19.8f, 20.2f,
    gfx::LINE_TO, 17.9f, 20.9f,
    gfx::CUBIC_TO, 17.4f, 21.1f, 16.8f, 20.8f, 16.6f, 20.3f,
    gfx::LINE_TO, 11.1f, 5.1f,
    gfx::CUBIC_TO, 10.9f, 4.6f, 11.2f, 4, 11.7f, 3.8f,
    gfx::LINE_TO, 13.6f, 3.1f,
    gfx::CUBIC_TO, 14.1f, 2.9f, 14.7f, 3.2f, 14.9f, 3.7f,
    gfx::CLOSE
};

// lucide "link".
constexpr gfx::PathElement kLinkPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 11, 6,
    gfx::LINE_TO, 12.5f, 4.5f,
    gfx::ARC_TO, 5, 5, 0, 0, 1, 20.915f, 8.01f,
    gfx::ARC_TO, 5, 5, 0, 0, 1, 19.5f, 11.5f,
    gfx::LINE_TO, 18, 13,
    gfx::MOVE_TO, 13, 18,
    gfx::LINE_TO, 11.5f, 19.5f,
    gfx::ARC_TO, 5, 5, 0, 0, 1, 3.085f, 15.99f,
    gfx::ARC_TO, 5, 5, 0, 0, 1, 4.5f, 12.5f,
    gfx::LINE_TO, 6, 11,
    gfx::MOVE_TO, 9, 15,
    gfx::LINE_TO, 15, 9
};

// lucide "list-tree".
constexpr gfx::PathElement kListTreePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 8, 5,
    gfx::LINE_TO, 21, 5,
    gfx::MOVE_TO, 13, 12,
    gfx::LINE_TO, 21, 12,
    gfx::MOVE_TO, 13, 19,
    gfx::LINE_TO, 21, 19,
    gfx::MOVE_TO, 3, 10,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 5, 12,
    gfx::LINE_TO, 8, 12,
    gfx::MOVE_TO, 3, 5,
    gfx::LINE_TO, 3, 17,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 5, 19,
    gfx::LINE_TO, 8, 19
};

// lucide "list-x".
constexpr gfx::PathElement kListXPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 16, 5,
    gfx::LINE_TO, 3, 5,
    gfx::MOVE_TO, 11, 12,
    gfx::LINE_TO, 3, 12,
    gfx::MOVE_TO, 16, 19,
    gfx::LINE_TO, 3, 19,
    gfx::MOVE_TO, 15.5f, 9.5f,
    gfx::LINE_TO, 20.5f, 14.5f,
    gfx::MOVE_TO, 20.5f, 9.5f,
    gfx::LINE_TO, 15.5f, 14.5f
};

// lucide "maximize-2".
constexpr gfx::PathElement kMaximize2Path[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 15, 3,
    gfx::LINE_TO, 21, 3,
    gfx::LINE_TO, 21, 9,
    gfx::MOVE_TO, 21, 3,
    gfx::LINE_TO, 14, 10,
    gfx::MOVE_TO, 3, 21,
    gfx::LINE_TO, 10, 14,
    gfx::MOVE_TO, 9, 21,
    gfx::LINE_TO, 3, 21,
    gfx::LINE_TO, 3, 15
};

// lucide "minimize".
constexpr gfx::PathElement kMinimizePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 8, 3,
    gfx::LINE_TO, 8, 6,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 6, 8,
    gfx::LINE_TO, 3, 8,
    gfx::MOVE_TO, 21, 8,
    gfx::LINE_TO, 18, 8,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 16, 6,
    gfx::LINE_TO, 16, 3,
    gfx::MOVE_TO, 3, 16,
    gfx::LINE_TO, 6, 16,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 8, 18,
    gfx::LINE_TO, 8, 21,
    gfx::MOVE_TO, 16, 21,
    gfx::LINE_TO, 16, 18,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 18, 16,
    gfx::LINE_TO, 21, 16
};

// lucide "minimize-2".
constexpr gfx::PathElement kMinimize2Path[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 14, 10,
    gfx::LINE_TO, 21, 3,
    gfx::MOVE_TO, 20, 10,
    gfx::LINE_TO, 14, 10,
    gfx::LINE_TO, 14, 4,
    gfx::MOVE_TO, 3, 21,
    gfx::LINE_TO, 10, 14,
    gfx::MOVE_TO, 4, 14,
    gfx::LINE_TO, 10, 14,
    gfx::LINE_TO, 10, 20
};

// lucide "minus".
constexpr gfx::PathElement kMinusPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 5, 12,
    gfx::LINE_TO, 19, 12
};

// lucide "moon".
constexpr gfx::PathElement kMoonPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 20.985f, 12.486f,
    gfx::ARC_TO, 9, 9, 0, 1, 1, 11.512f, 3.014f,
    gfx::CUBIC_TO, 11.917f, 2.992f, 12.129f, 3.474f, 11.914f, 3.817f,
    gfx::ARC_TO, 6, 6, 0, 0, 0, 20.182f, 12.085f,
    gfx::CUBIC_TO, 20.526f, 11.87f, 21.007f, 12.081f, 20.985f, 12.486f
};

// lucide "moon-star".
constexpr gfx::PathElement kMoonStarPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 18, 5,
    gfx::LINE_TO, 22, 5,
    gfx::MOVE_TO, 20, 3,
    gfx::LINE_TO, 20, 7,
    gfx::MOVE_TO, 20.985f, 12.486f,
    gfx::ARC_TO, 9, 9, 0, 1, 1, 11.512f, 3.014f,
    gfx::CUBIC_TO, 11.917f, 2.992f, 12.129f, 3.474f, 11.914f, 3.817f,
    gfx::ARC_TO, 6, 6, 0, 0, 0, 20.182f, 12.085f,
    gfx::CUBIC_TO, 20.526f, 11.87f, 21.007f, 12.081f, 20.985f, 12.486f
};

// lucide "mouse-pointer-click".
constexpr gfx::PathElement kMousePointerClickPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 14, 4.1f,
    gfx::LINE_TO, 12, 6,
    gfx::MOVE_TO, 5.1f, 8,
    gfx::LINE_TO, 2.2f, 7.2f,
    gfx::MOVE_TO, 6, 12,
    gfx::LINE_TO, 4.1f, 14,
    gfx::MOVE_TO, 7.2f, 2.2f,
    gfx::LINE_TO, 8, 5.1f,
    gfx::MOVE_TO, 9.037f, 9.69f,
    gfx::ARC_TO, 0.498f, 0.498f, 0, 0, 1, 9.69f, 9.037f,
    gfx::LINE_TO, 20.69f, 13.537f,
    gfx::ARC_TO, 0.5f, 0.5f, 0, 0, 1, 20.616f, 14.486f,
    gfx::LINE_TO, 16.267f, 15.527f,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 15.527f, 16.266f,
    gfx::LINE_TO, 14.487f, 20.616f,
    gfx::ARC_TO, 0.5f, 0.5f, 0, 0, 1, 13.537f, 20.69f,
    gfx::CLOSE
};

// lucide "palette".
constexpr gfx::PathElement kPalettePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 12, 22,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 12, 2,
    gfx::ARC_TO, 10, 9, 0, 0, 1, 22, 11,
    gfx::ARC_TO, 5, 5, 0, 0, 1, 17, 16,
    gfx::LINE_TO, 14.75f, 16,
    gfx::ARC_TO, 1.75f, 1.75f, 0, 0, 0, 13.35f, 18.8f,
    gfx::LINE_TO, 13.65f, 19.2f,
    gfx::ARC_TO, 1.75f, 1.75f, 0, 0, 1, 12.25f, 22,
    gfx::CLOSE,
    gfx::CIRCLE, 13.5f, 6.5f, 0.5f,
    gfx::CIRCLE, 17.5f, 10.5f, 0.5f,
    gfx::CIRCLE, 6.5f, 12.5f, 0.5f,
    gfx::CIRCLE, 8.5f, 7.5f, 0.5f
};

// lucide "panel-bottom".
constexpr gfx::PathElement kPanelBottomPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::ROUND_RECT, 3, 3, 18, 18, 2,
    gfx::MOVE_TO, 3, 15,
    gfx::LINE_TO, 21, 15
};

// lucide "panel-bottom-close".
constexpr gfx::PathElement kPanelBottomClosePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::ROUND_RECT, 3, 3, 18, 18, 2,
    gfx::MOVE_TO, 3, 15,
    gfx::LINE_TO, 21, 15,
    gfx::MOVE_TO, 15, 8,
    gfx::LINE_TO, 12, 11,
    gfx::LINE_TO, 9, 8
};

// lucide "panel-left".
constexpr gfx::PathElement kPanelLeftPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::ROUND_RECT, 3, 3, 18, 18, 2,
    gfx::MOVE_TO, 9, 3,
    gfx::LINE_TO, 9, 21
};

// lucide "panel-left-close".
constexpr gfx::PathElement kPanelLeftClosePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::ROUND_RECT, 3, 3, 18, 18, 2,
    gfx::MOVE_TO, 9, 3,
    gfx::LINE_TO, 9, 21,
    gfx::MOVE_TO, 16, 15,
    gfx::LINE_TO, 13, 12,
    gfx::LINE_TO, 16, 9
};

// lucide "panel-left-open".
constexpr gfx::PathElement kPanelLeftOpenPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::ROUND_RECT, 3, 3, 18, 18, 2,
    gfx::MOVE_TO, 9, 3,
    gfx::LINE_TO, 9, 21,
    gfx::MOVE_TO, 14, 9,
    gfx::LINE_TO, 17, 12,
    gfx::LINE_TO, 14, 15
};

// lucide "panel-right".
constexpr gfx::PathElement kPanelRightPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::ROUND_RECT, 3, 3, 18, 18, 2,
    gfx::MOVE_TO, 15, 3,
    gfx::LINE_TO, 15, 21
};

// lucide "panel-right-close".
constexpr gfx::PathElement kPanelRightClosePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::ROUND_RECT, 3, 3, 18, 18, 2,
    gfx::MOVE_TO, 15, 3,
    gfx::LINE_TO, 15, 21,
    gfx::MOVE_TO, 8, 9,
    gfx::LINE_TO, 11, 12,
    gfx::LINE_TO, 8, 15
};

// lucide "panel-top".
constexpr gfx::PathElement kPanelTopPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::ROUND_RECT, 3, 3, 18, 18, 2,
    gfx::MOVE_TO, 3, 9,
    gfx::LINE_TO, 21, 9
};

// lucide "panel-top-close".
constexpr gfx::PathElement kPanelTopClosePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::ROUND_RECT, 3, 3, 18, 18, 2,
    gfx::MOVE_TO, 3, 9,
    gfx::LINE_TO, 21, 9,
    gfx::MOVE_TO, 9, 16,
    gfx::LINE_TO, 12, 13,
    gfx::LINE_TO, 15, 16
};

// lucide "pause".
constexpr gfx::PathElement kPausePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::ROUND_RECT, 14, 3, 5, 18, 1,
    gfx::ROUND_RECT, 5, 3, 5, 18, 1
};

// lucide "pencil".
constexpr gfx::PathElement kPencilPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 21.174f, 6.812f,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 17.188f, 2.825f,
    gfx::LINE_TO, 3.842f, 16.174f,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 3.342f, 17.004f,
    gfx::LINE_TO, 2.021f, 21.356f,
    gfx::ARC_TO, 0.5f, 0.5f, 0, 0, 0, 2.644f, 21.978f,
    gfx::LINE_TO, 6.997f, 20.658f,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 7.827f, 20.161f,
    gfx::CLOSE,
    gfx::MOVE_TO, 15, 5,
    gfx::LINE_TO, 19, 9
};

// lucide "picture-in-picture-2".
constexpr gfx::PathElement kPictureInPicturePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 21, 9,
    gfx::LINE_TO, 21, 6,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 19, 4,
    gfx::LINE_TO, 4, 4,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 2, 6,
    gfx::LINE_TO, 2, 16,
    gfx::CUBIC_TO, 2, 17.1f, 2.9f, 18, 4, 18,
    gfx::LINE_TO, 8, 18,
    gfx::ROUND_RECT, 12, 13, 10, 7, 2
};

// lucide "pilcrow".
constexpr gfx::PathElement kPilcrowPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 13, 4,
    gfx::LINE_TO, 13, 20,
    gfx::MOVE_TO, 17, 4,
    gfx::LINE_TO, 17, 20,
    gfx::MOVE_TO, 19, 4,
    gfx::LINE_TO, 9.5f, 4,
    gfx::ARC_TO, 4.5f, 4.5f, 0, 0, 0, 9.5f, 13,
    gfx::LINE_TO, 13, 13
};

// lucide "pilcrow-left".
constexpr gfx::PathElement kPilcrowLeftPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 14, 3,
    gfx::LINE_TO, 14, 14,
    gfx::MOVE_TO, 14, 9,
    gfx::LINE_TO, 11, 9,
    gfx::ARC_TO, 3, 3, 0, 0, 1, 11, 3,
    gfx::LINE_TO, 20, 3,
    gfx::MOVE_TO, 18, 3,
    gfx::LINE_TO, 18, 14,
    gfx::MOVE_TO, 22, 18,
    gfx::LINE_TO, 2, 18,
    gfx::LINE_TO, 6, 14,
    gfx::MOVE_TO, 6, 22,
    gfx::LINE_TO, 2, 18
};

// lucide "pilcrow-right".
constexpr gfx::PathElement kPilcrowRightPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 10, 3,
    gfx::LINE_TO, 10, 14,
    gfx::MOVE_TO, 10, 9,
    gfx::LINE_TO, 7, 9,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 7, 3,
    gfx::LINE_TO, 15, 3,
    gfx::MOVE_TO, 14, 3,
    gfx::LINE_TO, 14, 14,
    gfx::MOVE_TO, 18, 14,
    gfx::LINE_TO, 22, 18,
    gfx::LINE_TO, 2, 18,
    gfx::MOVE_TO, 22, 18,
    gfx::LINE_TO, 18, 22
};

// lucide "pin".
constexpr gfx::PathElement kPinPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 12, 17,
    gfx::LINE_TO, 12, 22,
    gfx::MOVE_TO, 9, 10.76f,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 7.89f, 12.55f,
    gfx::LINE_TO, 6.11f, 13.45f,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 5, 15.24f,
    gfx::LINE_TO, 5, 16,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 6, 17,
    gfx::LINE_TO, 18, 17,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 19, 16,
    gfx::LINE_TO, 19, 15.24f,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 17.89f, 13.45f,
    gfx::LINE_TO, 16.11f, 12.55f,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 15, 10.76f,
    gfx::LINE_TO, 15, 7,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 16, 6,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 16, 2,
    gfx::LINE_TO, 8, 2,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 8, 6,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 9, 7,
    gfx::CLOSE
};

// lucide "pin-off".
constexpr gfx::PathElement kPinOffPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 12, 17,
    gfx::LINE_TO, 12, 22,
    gfx::MOVE_TO, 15, 9.34f,
    gfx::LINE_TO, 15, 7,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 16, 6,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 16, 2,
    gfx::LINE_TO, 7.89f, 2,
    gfx::MOVE_TO, 2, 2,
    gfx::LINE_TO, 22, 22,
    gfx::MOVE_TO, 9, 9,
    gfx::LINE_TO, 9, 10.76f,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 7.89f, 12.55f,
    gfx::LINE_TO, 6.11f, 13.45f,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 5, 15.24f,
    gfx::LINE_TO, 5, 16,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 6, 17,
    gfx::LINE_TO, 17, 17
};

// lucide "play".
constexpr gfx::PathElement kPlayPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 5, 5,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 8.008f, 3.272f,
    gfx::LINE_TO, 20.005f, 10.27f,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 20.008f, 13.728f,
    gfx::LINE_TO, 8.008f, 20.728f,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 5, 19,
    gfx::CLOSE
};

// lucide "plus".
constexpr gfx::PathElement kPlusPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 5, 12,
    gfx::LINE_TO, 19, 12,
    gfx::MOVE_TO, 12, 5,
    gfx::LINE_TO, 12, 19
};

// lucide "printer".
constexpr gfx::PathElement kPrinterPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 6, 18,
    gfx::LINE_TO, 4, 18,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 2, 16,
    gfx::LINE_TO, 2, 11,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 4, 9,
    gfx::LINE_TO, 20, 9,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 22, 11,
    gfx::LINE_TO, 22, 16,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 20, 18,
    gfx::LINE_TO, 18, 18,
    gfx::MOVE_TO, 6, 9,
    gfx::LINE_TO, 6, 3,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 7, 2,
    gfx::LINE_TO, 17, 2,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 18, 3,
    gfx::LINE_TO, 18, 9,
    gfx::ROUND_RECT, 6, 14, 12, 8, 1
};

// lucide "puzzle".
constexpr gfx::PathElement kPuzzlePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 15.39f, 4.39f,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 17.07f, 3.916f,
    gfx::ARC_TO, 2.5f, 2.5f, 0, 1, 1, 20.084f, 6.931f,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 19.61f, 8.611f,
    gfx::LINE_TO, 21.293f, 10.293f,
    gfx::ARC_TO, 2.414f, 2.414f, 0, 0, 1, 21.293f, 13.707f,
    gfx::LINE_TO, 19.61f, 15.39f,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 17.93f, 14.916f,
    gfx::ARC_TO, 2.5f, 2.5f, 0, 1, 0, 14.916f, 17.931f,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 15.39f, 19.611f,
    gfx::LINE_TO, 13.707f, 21.293f,
    gfx::ARC_TO, 2.414f, 2.414f, 0, 0, 1, 10.293f, 21.293f,
    gfx::LINE_TO, 8.61f, 19.61f,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 6.93f, 20.084f,
    gfx::ARC_TO, 2.5f, 2.5f, 0, 1, 1, 3.916f, 17.069f,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 4.39f, 15.389f,
    gfx::LINE_TO, 2.707f, 13.707f,
    gfx::ARC_TO, 2.414f, 2.414f, 0, 0, 1, 2.707f, 10.293f,
    gfx::LINE_TO, 4.39f, 8.61f,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 6.07f, 9.084f,
    gfx::ARC_TO, 2.5f, 2.5f, 0, 1, 0, 9.084f, 6.069f,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 8.61f, 4.389f,
    gfx::LINE_TO, 10.293f, 2.707f,
    gfx::ARC_TO, 2.414f, 2.414f, 0, 0, 1, 13.707f, 2.707f,
    gfx::CLOSE
};

// lucide "qr-code".
constexpr gfx::PathElement kQrCodePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::ROUND_RECT, 3, 3, 5, 5, 1,
    gfx::ROUND_RECT, 16, 3, 5, 5, 1,
    gfx::ROUND_RECT, 3, 16, 5, 5, 1,
    gfx::MOVE_TO, 21, 16,
    gfx::LINE_TO, 18, 16,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 16, 18,
    gfx::LINE_TO, 16, 21,
    gfx::MOVE_TO, 21, 21,
    gfx::LINE_TO, 21, 21.01f,
    gfx::MOVE_TO, 12, 7,
    gfx::LINE_TO, 12, 10,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 10, 12,
    gfx::LINE_TO, 7, 12,
    gfx::MOVE_TO, 3, 12,
    gfx::LINE_TO, 3.01f, 12,
    gfx::MOVE_TO, 12, 3,
    gfx::LINE_TO, 12.01f, 3,
    gfx::MOVE_TO, 12, 16,
    gfx::LINE_TO, 12, 16.01f,
    gfx::MOVE_TO, 16, 12,
    gfx::LINE_TO, 17, 12,
    gfx::MOVE_TO, 21, 12,
    gfx::LINE_TO, 21, 12.01f,
    gfx::MOVE_TO, 12, 21,
    gfx::LINE_TO, 12, 20
};

// lucide "redo-2".
constexpr gfx::PathElement kRedoPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::FLIPS_IN_RTL,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 15, 14,
    gfx::LINE_TO, 20, 9,
    gfx::LINE_TO, 15, 4,
    gfx::MOVE_TO, 20, 9,
    gfx::LINE_TO, 9.5f, 9,
    gfx::ARC_TO, 5.5f, 5.5f, 0, 0, 0, 4, 14.5f,
    gfx::ARC_TO, 5.5f, 5.5f, 0, 0, 0, 9.5f, 20,
    gfx::LINE_TO, 13, 20
};

// lucide "refresh-cw".
constexpr gfx::PathElement kRefreshCwPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 3, 12,
    gfx::ARC_TO, 9, 9, 0, 0, 1, 12, 3,
    gfx::ARC_TO, 9.75f, 9.75f, 0, 0, 1, 18.74f, 5.74f,
    gfx::LINE_TO, 21, 8,
    gfx::MOVE_TO, 21, 3,
    gfx::LINE_TO, 21, 8,
    gfx::LINE_TO, 16, 8,
    gfx::MOVE_TO, 21, 12,
    gfx::ARC_TO, 9, 9, 0, 0, 1, 12, 21,
    gfx::ARC_TO, 9.75f, 9.75f, 0, 0, 1, 5.26f, 18.26f,
    gfx::LINE_TO, 3, 16,
    gfx::MOVE_TO, 8, 16,
    gfx::LINE_TO, 3, 16,
    gfx::LINE_TO, 3, 21
};

// lucide "repeat".
constexpr gfx::PathElement kRepeatPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 17, 2,
    gfx::LINE_TO, 21, 6,
    gfx::LINE_TO, 17, 10,
    gfx::MOVE_TO, 3, 11,
    gfx::LINE_TO, 3, 10,
    gfx::ARC_TO, 4, 4, 0, 0, 1, 7, 6,
    gfx::LINE_TO, 21, 6,
    gfx::MOVE_TO, 7, 22,
    gfx::LINE_TO, 3, 18,
    gfx::LINE_TO, 7, 14,
    gfx::MOVE_TO, 21, 13,
    gfx::LINE_TO, 21, 14,
    gfx::ARC_TO, 4, 4, 0, 0, 1, 17, 18,
    gfx::LINE_TO, 3, 18
};

// lucide "replace".
constexpr gfx::PathElement kReplacePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 14, 4,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 15, 3,
    gfx::MOVE_TO, 15, 10,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 14, 9,
    gfx::MOVE_TO, 21, 4,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 20, 3,
    gfx::MOVE_TO, 21, 9,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 20, 10,
    gfx::MOVE_TO, 3, 7,
    gfx::LINE_TO, 6, 10,
    gfx::LINE_TO, 9, 7,
    gfx::MOVE_TO, 6, 10,
    gfx::LINE_TO, 6, 5,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 8, 3,
    gfx::LINE_TO, 10, 3,
    gfx::ROUND_RECT, 3, 14, 7, 7, 1
};

// lucide "rotate-ccw".
constexpr gfx::PathElement kRotateCcwPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 3, 12,
    gfx::ARC_TO, 9, 9, 0, 1, 0, 12, 3,
    gfx::ARC_TO, 9.75f, 9.75f, 0, 0, 0, 5.26f, 5.74f,
    gfx::LINE_TO, 3, 8,
    gfx::MOVE_TO, 3, 3,
    gfx::LINE_TO, 3, 8,
    gfx::LINE_TO, 8, 8
};

// lucide "rotate-ccw-square".
constexpr gfx::PathElement kRotateCcwSquarePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 20, 9,
    gfx::LINE_TO, 20, 7,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 18, 5,
    gfx::LINE_TO, 12, 5,
    gfx::MOVE_TO, 15, 2,
    gfx::LINE_TO, 12, 5,
    gfx::LINE_TO, 15, 8,
    gfx::MOVE_TO, 20, 13,
    gfx::LINE_TO, 20, 18,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 18, 20,
    gfx::LINE_TO, 6, 20,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 4, 18,
    gfx::LINE_TO, 4, 7,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 6, 5,
    gfx::LINE_TO, 8, 5
};

// lucide "rotate-cw".
constexpr gfx::PathElement kRotateCwPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 21, 12,
    gfx::ARC_TO, 9, 9, 0, 1, 1, 12, 3,
    gfx::CUBIC_TO, 14.52f, 3, 16.93f, 4, 18.74f, 5.74f,
    gfx::LINE_TO, 21, 8,
    gfx::MOVE_TO, 21, 3,
    gfx::LINE_TO, 21, 8,
    gfx::LINE_TO, 16, 8
};

// lucide "rotate-cw-square".
constexpr gfx::PathElement kRotateCwSquarePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 12, 5,
    gfx::LINE_TO, 6, 5,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 4, 7,
    gfx::LINE_TO, 4, 10,
    gfx::MOVE_TO, 9, 8,
    gfx::LINE_TO, 12, 5,
    gfx::LINE_TO, 9, 2,
    gfx::MOVE_TO, 4, 14,
    gfx::LINE_TO, 4, 18,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 6, 20,
    gfx::LINE_TO, 18, 20,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 20, 18,
    gfx::LINE_TO, 20, 7,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 18, 5,
    gfx::LINE_TO, 16, 5
};

// lucide "rows-2".
constexpr gfx::PathElement kRows2Path[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::ROUND_RECT, 3, 3, 18, 18, 2,
    gfx::MOVE_TO, 3, 12,
    gfx::LINE_TO, 21, 12
};

// lucide "save".
constexpr gfx::PathElement kSavePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 15.2f, 3,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 16.6f, 3.6f,
    gfx::LINE_TO, 20.4f, 7.4f,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 21, 8.8f,
    gfx::LINE_TO, 21, 19,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 19, 21,
    gfx::LINE_TO, 5, 21,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 3, 19,
    gfx::LINE_TO, 3, 5,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 5, 3,
    gfx::CLOSE,
    gfx::MOVE_TO, 17, 21,
    gfx::LINE_TO, 17, 14,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 16, 13,
    gfx::LINE_TO, 8, 13,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 7, 14,
    gfx::LINE_TO, 7, 21,
    gfx::MOVE_TO, 7, 3,
    gfx::LINE_TO, 7, 7,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 8, 8,
    gfx::LINE_TO, 15, 8
};

// lucide "scan-search".
constexpr gfx::PathElement kScanSearchPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 3, 7,
    gfx::LINE_TO, 3, 5,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 5, 3,
    gfx::LINE_TO, 7, 3,
    gfx::MOVE_TO, 17, 3,
    gfx::LINE_TO, 19, 3,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 21, 5,
    gfx::LINE_TO, 21, 7,
    gfx::MOVE_TO, 21, 17,
    gfx::LINE_TO, 21, 19,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 19, 21,
    gfx::LINE_TO, 17, 21,
    gfx::MOVE_TO, 7, 21,
    gfx::LINE_TO, 5, 21,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 3, 19,
    gfx::LINE_TO, 3, 17,
    gfx::CIRCLE, 12, 12, 3,
    gfx::MOVE_TO, 16, 16,
    gfx::LINE_TO, 14.1f, 14.1f
};

// lucide "scissors".
constexpr gfx::PathElement kScissorsPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::CIRCLE, 6, 6, 3,
    gfx::MOVE_TO, 8.12f, 8.12f,
    gfx::LINE_TO, 12, 12,
    gfx::MOVE_TO, 20, 4,
    gfx::LINE_TO, 8.12f, 15.88f,
    gfx::CIRCLE, 6, 18, 3,
    gfx::MOVE_TO, 14.8f, 14.8f,
    gfx::LINE_TO, 20, 20
};

// lucide "search".
constexpr gfx::PathElement kSearchPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 21, 21,
    gfx::LINE_TO, 16.66f, 16.66f,
    gfx::CIRCLE, 11, 11, 8
};

// lucide "send".
constexpr gfx::PathElement kSendPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 10.03f, 15.76f,
    gfx::ARC_TO, 3, 3, 0, 0, 0, 8.23f, 13.96f,
    gfx::LINE_TO, 2.52f, 11.88f,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 2.62f, 10.08f,
    gfx::LINE_TO, 19.62f, 3.08f,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 20.92f, 4.38f,
    gfx::LINE_TO, 13.92f, 21.38f,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 12.06f, 21.34f,
    gfx::CLOSE,
    gfx::MOVE_TO, 20.7f, 3.3f,
    gfx::LINE_TO, 9.34f, 14.66f
};

// lucide "settings".
constexpr gfx::PathElement kSettingsPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 9.671f, 4.136f,
    gfx::ARC_TO, 2.34f, 2.34f, 0, 0, 1, 14.33f, 4.136f,
    gfx::ARC_TO, 2.34f, 2.34f, 0, 0, 0, 17.649f, 6.051f,
    gfx::ARC_TO, 2.34f, 2.34f, 0, 0, 1, 19.979f, 10.084f,
    gfx::ARC_TO, 2.34f, 2.34f, 0, 0, 0, 19.979f, 13.915f,
    gfx::ARC_TO, 2.34f, 2.34f, 0, 0, 1, 17.649f, 17.948f,
    gfx::ARC_TO, 2.34f, 2.34f, 0, 0, 0, 14.33f, 19.863f,
    gfx::ARC_TO, 2.34f, 2.34f, 0, 0, 1, 9.671f, 19.863f,
    gfx::ARC_TO, 2.34f, 2.34f, 0, 0, 0, 6.351f, 17.948f,
    gfx::ARC_TO, 2.34f, 2.34f, 0, 0, 1, 4.021f, 13.915f,
    gfx::ARC_TO, 2.34f, 2.34f, 0, 0, 0, 4.021f, 10.084f,
    gfx::ARC_TO, 2.34f, 2.34f, 0, 0, 1, 6.35f, 6.051f,
    gfx::ARC_TO, 2.34f, 2.34f, 0, 0, 0, 9.669f, 4.136f,
    gfx::CIRCLE, 12, 12, 3
};

// lucide "shield".
constexpr gfx::PathElement kShieldPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 20, 13,
    gfx::CUBIC_TO, 20, 18, 16.5f, 20.5f, 12.34f, 21.95f,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 11.67f, 21.94f,
    gfx::CUBIC_TO, 7.5f, 20.5f, 4, 18, 4, 13,
    gfx::LINE_TO, 4, 6,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 5, 5,
    gfx::CUBIC_TO, 7, 5, 9.5f, 3.8f, 11.24f, 2.28f,
    gfx::ARC_TO, 1.17f, 1.17f, 0, 0, 1, 12.76f, 2.28f,
    gfx::CUBIC_TO, 14.51f, 3.81f, 17, 5, 19, 5,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 20, 6,
    gfx::CLOSE
};

// lucide "sliders-horizontal".
constexpr gfx::PathElement kSlidersHorizontalPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 10, 5,
    gfx::LINE_TO, 3, 5,
    gfx::MOVE_TO, 12, 19,
    gfx::LINE_TO, 3, 19,
    gfx::MOVE_TO, 14, 3,
    gfx::LINE_TO, 14, 7,
    gfx::MOVE_TO, 16, 17,
    gfx::LINE_TO, 16, 21,
    gfx::MOVE_TO, 21, 12,
    gfx::LINE_TO, 12, 12,
    gfx::MOVE_TO, 21, 19,
    gfx::LINE_TO, 16, 19,
    gfx::MOVE_TO, 21, 5,
    gfx::LINE_TO, 14, 5,
    gfx::MOVE_TO, 8, 10,
    gfx::LINE_TO, 8, 14,
    gfx::MOVE_TO, 8, 12,
    gfx::LINE_TO, 3, 12
};

// lucide "smile".
constexpr gfx::PathElement kSmilePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 15, 10,
    gfx::LINE_TO, 15, 9,
    gfx::MOVE_TO, 16.472f, 15,
    gfx::ARC_TO, 6, 6, 0, 0, 1, 7.529f, 15,
    gfx::MOVE_TO, 9, 10,
    gfx::LINE_TO, 9, 9,
    gfx::CIRCLE, 12, 12, 10
};

// lucide "smile-plus".
constexpr gfx::PathElement kSmilePlusPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 13.267f, 2.08f,
    gfx::ARC_TO, 10, 10, 0, 1, 0, 21.92f, 10.733f,
    gfx::MOVE_TO, 15, 10,
    gfx::LINE_TO, 15, 9,
    gfx::MOVE_TO, 16, 5,
    gfx::LINE_TO, 22, 5,
    gfx::MOVE_TO, 16.472f, 15,
    gfx::ARC_TO, 6, 6, 0, 0, 1, 7.529f, 15,
    gfx::MOVE_TO, 19, 2,
    gfx::LINE_TO, 19, 8,
    gfx::MOVE_TO, 9, 10,
    gfx::LINE_TO, 9, 9
};

// lucide "spell-check".
constexpr gfx::PathElement kSpellCheckPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 20, 15,
    gfx::LINE_TO, 14.5f, 20.5f,
    gfx::LINE_TO, 12, 18,
    gfx::MOVE_TO, 4, 16,
    gfx::LINE_TO, 10, 4,
    gfx::LINE_TO, 15.115f, 14.23f,
    gfx::MOVE_TO, 6, 12,
    gfx::LINE_TO, 14, 12
};

// lucide "spell-check-2".
constexpr gfx::PathElement kSpellCheck2Path[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 6, 16,
    gfx::LINE_TO, 12, 4,
    gfx::LINE_TO, 18, 16,
    gfx::MOVE_TO, 8, 12,
    gfx::LINE_TO, 16, 12,
    gfx::MOVE_TO, 4, 21,
    gfx::CUBIC_TO, 5.1f, 21, 5.1f, 20, 6.3f, 20,
    gfx::CUBIC_TO, 7.5f, 20, 7.4f, 21, 8.6f, 21,
    gfx::CUBIC_TO, 9.7f, 21, 9.7f, 20, 10.9f, 20,
    gfx::CUBIC_TO, 12, 20, 12, 21, 13.2f, 21,
    gfx::CUBIC_TO, 14.3f, 21, 14.3f, 20, 15.5f, 20,
    gfx::CUBIC_TO, 16.6f, 20, 16.6f, 21, 17.8f, 21,
    gfx::CUBIC_TO, 18.9f, 21, 18.9f, 20, 20.1f, 20
};

// lucide "square-arrow-out-up-right".
constexpr gfx::PathElement kSquareArrowOutUpRightPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 21, 13,
    gfx::LINE_TO, 21, 19,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 19, 21,
    gfx::LINE_TO, 5, 21,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 3, 19,
    gfx::LINE_TO, 3, 5,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 5, 3,
    gfx::LINE_TO, 11, 3,
    gfx::MOVE_TO, 21, 3,
    gfx::LINE_TO, 12, 12,
    gfx::MOVE_TO, 15, 3,
    gfx::LINE_TO, 21, 3,
    gfx::LINE_TO, 21, 9
};

// lucide "square-mouse-pointer".
constexpr gfx::PathElement kSquareMousePointerPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 12.034f, 12.681f,
    gfx::ARC_TO, 0.498f, 0.498f, 0, 0, 1, 12.681f, 12.034f,
    gfx::LINE_TO, 21.681f, 15.534f,
    gfx::ARC_TO, 0.5f, 0.5f, 0, 0, 1, 21.648f, 16.477f,
    gfx::LINE_TO, 18.204f, 17.545f,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 17.544f, 18.205f,
    gfx::LINE_TO, 16.477f, 21.648f,
    gfx::ARC_TO, 0.5f, 0.5f, 0, 0, 1, 15.534f, 21.681f,
    gfx::CLOSE,
    gfx::MOVE_TO, 21, 11,
    gfx::LINE_TO, 21, 5,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 19, 3,
    gfx::LINE_TO, 5, 3,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 3, 5,
    gfx::LINE_TO, 3, 19,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 5, 21,
    gfx::LINE_TO, 11, 21
};

// lucide "square-plus".
constexpr gfx::PathElement kSquarePlusPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::ROUND_RECT, 3, 3, 18, 18, 2,
    gfx::MOVE_TO, 8, 12,
    gfx::LINE_TO, 16, 12,
    gfx::MOVE_TO, 12, 8,
    gfx::LINE_TO, 12, 16
};

// lucide "star".
constexpr gfx::PathElement kStarPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 11.525f, 2.295f,
    gfx::ARC_TO, 0.53f, 0.53f, 0, 0, 1, 12.475f, 2.295f,
    gfx::LINE_TO, 14.785f, 6.974f,
    gfx::ARC_TO, 2.12f, 2.12f, 0, 0, 0, 16.38f, 8.134f,
    gfx::LINE_TO, 21.546f, 8.89f,
    gfx::ARC_TO, 0.53f, 0.53f, 0, 0, 1, 21.84f, 9.794f,
    gfx::LINE_TO, 18.104f, 13.432f,
    gfx::ARC_TO, 2.12f, 2.12f, 0, 0, 0, 17.493f, 15.31f,
    gfx::LINE_TO, 18.375f, 20.45f,
    gfx::ARC_TO, 0.53f, 0.53f, 0, 0, 1, 17.604f, 21.01f,
    gfx::LINE_TO, 12.986f, 18.582f,
    gfx::ARC_TO, 2.12f, 2.12f, 0, 0, 0, 11.013f, 18.582f,
    gfx::LINE_TO, 6.396f, 21.01f,
    gfx::ARC_TO, 0.53f, 0.53f, 0, 0, 1, 5.626f, 20.45f,
    gfx::LINE_TO, 6.507f, 15.311f,
    gfx::ARC_TO, 2.12f, 2.12f, 0, 0, 0, 5.896f, 13.432f,
    gfx::LINE_TO, 2.16f, 9.795f,
    gfx::ARC_TO, 0.53f, 0.53f, 0, 0, 1, 2.454f, 8.889f,
    gfx::LINE_TO, 7.619f, 8.134f,
    gfx::ARC_TO, 2.12f, 2.12f, 0, 0, 0, 9.216f, 6.974f,
    gfx::CLOSE
};

// lucide "text-select".
constexpr gfx::PathElement kTextSelectPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 14, 21,
    gfx::LINE_TO, 15, 21,
    gfx::MOVE_TO, 14, 3,
    gfx::LINE_TO, 15, 3,
    gfx::MOVE_TO, 19, 3,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 21, 5,
    gfx::MOVE_TO, 21, 14,
    gfx::LINE_TO, 21, 15,
    gfx::MOVE_TO, 21, 19,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 19, 21,
    gfx::MOVE_TO, 21, 9,
    gfx::LINE_TO, 21, 10,
    gfx::MOVE_TO, 3, 14,
    gfx::LINE_TO, 3, 15,
    gfx::MOVE_TO, 3, 9,
    gfx::LINE_TO, 3, 10,
    gfx::MOVE_TO, 5, 21,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 3, 19,
    gfx::MOVE_TO, 5, 3,
    gfx::ARC_TO, 2, 2, 0, 0, 0, 3, 5,
    gfx::MOVE_TO, 7, 12,
    gfx::LINE_TO, 17, 12,
    gfx::MOVE_TO, 7, 16,
    gfx::LINE_TO, 13, 16,
    gfx::MOVE_TO, 7, 8,
    gfx::LINE_TO, 15, 8,
    gfx::MOVE_TO, 9, 21,
    gfx::LINE_TO, 10, 21,
    gfx::MOVE_TO, 9, 3,
    gfx::LINE_TO, 10, 3
};

// lucide "trash-2".
constexpr gfx::PathElement kTrashPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 10, 11,
    gfx::LINE_TO, 10, 17,
    gfx::MOVE_TO, 14, 11,
    gfx::LINE_TO, 14, 17,
    gfx::MOVE_TO, 19, 6,
    gfx::LINE_TO, 19, 20,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 17, 22,
    gfx::LINE_TO, 7, 22,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 5, 20,
    gfx::LINE_TO, 5, 6,
    gfx::MOVE_TO, 3, 6,
    gfx::LINE_TO, 21, 6,
    gfx::MOVE_TO, 8, 6,
    gfx::LINE_TO, 8, 4,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 10, 2,
    gfx::LINE_TO, 14, 2,
    gfx::ARC_TO, 2, 2, 0, 0, 1, 16, 4,
    gfx::LINE_TO, 16, 6
};

// lucide "undo-2".
constexpr gfx::PathElement kUndoPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::FLIPS_IN_RTL,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 9, 14,
    gfx::LINE_TO, 4, 9,
    gfx::LINE_TO, 9, 4,
    gfx::MOVE_TO, 4, 9,
    gfx::LINE_TO, 14.5f, 9,
    gfx::ARC_TO, 5.5f, 5.5f, 0, 0, 1, 20, 14.5f,
    gfx::ARC_TO, 5.5f, 5.5f, 0, 0, 1, 14.5f, 20,
    gfx::LINE_TO, 11, 20
};

// lucide "ungroup".
constexpr gfx::PathElement kUngroupPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::ROUND_RECT, 11, 14, 10, 7, 2,
    gfx::ROUND_RECT, 3, 3, 10, 7, 2
};

// lucide "unlink".
constexpr gfx::PathElement kUnlinkPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 11, 6,
    gfx::LINE_TO, 12.5f, 4.5f,
    gfx::ARC_TO, 5, 5, 0, 0, 1, 20.915f, 8.01f,
    gfx::ARC_TO, 5, 5, 0, 0, 1, 19.5f, 11.5f,
    gfx::LINE_TO, 18, 13,
    gfx::MOVE_TO, 13, 18,
    gfx::LINE_TO, 11.5f, 19.5f,
    gfx::ARC_TO, 5, 5, 0, 0, 1, 3.085f, 15.99f,
    gfx::ARC_TO, 5, 5, 0, 0, 1, 4.5f, 12.5f,
    gfx::LINE_TO, 6, 11,
    gfx::MOVE_TO, 17, 20,
    gfx::LINE_TO, 17, 22,
    gfx::MOVE_TO, 2, 7,
    gfx::LINE_TO, 4, 7,
    gfx::MOVE_TO, 20, 17,
    gfx::LINE_TO, 22, 17,
    gfx::MOVE_TO, 7, 2,
    gfx::LINE_TO, 7, 4
};

// lucide "user-round".
constexpr gfx::PathElement kUserRoundPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::CIRCLE, 12, 8, 5,
    gfx::MOVE_TO, 20, 21,
    gfx::ARC_TO, 8, 8, 0, 0, 0, 4, 21
};

// lucide "volume-2".
constexpr gfx::PathElement kVolumePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 11, 4.702f,
    gfx::ARC_TO, 0.705f, 0.705f, 0, 0, 0, 9.797f, 4.204f,
    gfx::LINE_TO, 6.413f, 7.587f,
    gfx::ARC_TO, 1.4f, 1.4f, 0, 0, 1, 5.416f, 8,
    gfx::LINE_TO, 3, 8,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 2, 9,
    gfx::LINE_TO, 2, 15,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 3, 16,
    gfx::LINE_TO, 5.416f, 16,
    gfx::ARC_TO, 1.4f, 1.4f, 0, 0, 1, 6.413f, 16.413f,
    gfx::LINE_TO, 9.796f, 19.797f,
    gfx::ARC_TO, 0.705f, 0.705f, 0, 0, 0, 11, 19.298f,
    gfx::CLOSE,
    gfx::MOVE_TO, 16, 9,
    gfx::ARC_TO, 5, 5, 0, 0, 1, 16, 15,
    gfx::MOVE_TO, 19.364f, 18.364f,
    gfx::ARC_TO, 9, 9, 0, 0, 0, 19.364f, 5.636f
};

// lucide "volume-x".
constexpr gfx::PathElement kVolumeXPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 11, 4.702f,
    gfx::ARC_TO, 0.7f, 0.7f, 0, 0, 0, 9.797f, 4.204f,
    gfx::LINE_TO, 6.413f, 7.587f,
    gfx::ARC_TO, 1.4f, 1.4f, 0, 0, 1, 5.416f, 8,
    gfx::LINE_TO, 3, 8,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 2, 9,
    gfx::LINE_TO, 2, 15,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 3, 16,
    gfx::LINE_TO, 5.416f, 16,
    gfx::ARC_TO, 1.4f, 1.4f, 0, 0, 1, 6.413f, 16.413f,
    gfx::LINE_TO, 9.796f, 19.797f,
    gfx::ARC_TO, 0.7f, 0.7f, 0, 0, 0, 11, 19.298f,
    gfx::CLOSE,
    gfx::MOVE_TO, 16.5f, 14.5f,
    gfx::LINE_TO, 21.5f, 9.5f,
    gfx::MOVE_TO, 16.5f, 9.5f,
    gfx::LINE_TO, 21.5f, 14.5f
};

// lucide "wrench".
constexpr gfx::PathElement kWrenchPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 14.7f, 6.3f,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 14.7f, 7.7f,
    gfx::LINE_TO, 16.3f, 9.3f,
    gfx::ARC_TO, 1, 1, 0, 0, 0, 17.7f, 9.3f,
    gfx::LINE_TO, 20.806f, 6.195f,
    gfx::CUBIC_TO, 21.126f, 5.873f, 21.669f, 5.975f, 21.789f, 6.413f,
    gfx::ARC_TO, 6, 6, 0, 0, 1, 13.53f, 13.47f,
    gfx::LINE_TO, 5.62f, 21.38f,
    gfx::ARC_TO, 1, 1, 0, 0, 1, 2.621f, 18.38f,
    gfx::LINE_TO, 10.531f, 10.47f,
    gfx::ARC_TO, 6, 6, 0, 0, 1, 17.588f, 2.211f,
    gfx::CUBIC_TO, 18.026f, 2.331f, 18.128f, 2.873f, 17.807f, 3.195f,
    gfx::CLOSE
};

// lucide "x".
constexpr gfx::PathElement kXPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::MOVE_TO, 18, 6,
    gfx::LINE_TO, 6, 18,
    gfx::MOVE_TO, 6, 6,
    gfx::LINE_TO, 18, 18
};

// lucide "zoom-in".
constexpr gfx::PathElement kZoomInPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::CIRCLE, 11, 11, 8,
    gfx::MOVE_TO, 21, 21,
    gfx::LINE_TO, 16.65f, 16.65f,
    gfx::MOVE_TO, 11, 8,
    gfx::LINE_TO, 11, 14,
    gfx::MOVE_TO, 8, 11,
    gfx::LINE_TO, 14, 11
};

// lucide "zoom-out".
constexpr gfx::PathElement kZoomOutPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    gfx::STROKE, 2,
    gfx::CIRCLE, 11, 11, 8,
    gfx::MOVE_TO, 21, 21,
    gfx::LINE_TO, 16.65f, 16.65f,
    gfx::MOVE_TO, 8, 11,
    gfx::LINE_TO, 14, 11
};
// clang-format on

#define MENU_ICON(name)                                               \
  constexpr gfx::VectorIconRep name##Reps[] = {{name##Path}};         \
  constexpr gfx::VectorIcon name##Icon = {name##Reps, std::size(name##Reps), \
                                          "views::" #name "MenuIcon"};
MENU_ICON(kActivity)
MENU_ICON(kAppWindow)
MENU_ICON(kArrowDownToLine)
MENU_ICON(kArrowDownUp)
MENU_ICON(kArrowLeft)
MENU_ICON(kArrowLeftToLine)
MENU_ICON(kArrowRight)
MENU_ICON(kArrowRightLeft)
MENU_ICON(kArrowRightToLine)
MENU_ICON(kArrowUpToLine)
MENU_ICON(kAudioLines)
MENU_ICON(kBan)
MENU_ICON(kBookA)
MENU_ICON(kBookmark)
MENU_ICON(kBookmarkPlus)
MENU_ICON(kBookMinus)
MENU_ICON(kBookOpen)
MENU_ICON(kBookOpenText)
MENU_ICON(kBookPlus)
MENU_ICON(kBuilding2)
MENU_ICON(kCaptions)
MENU_ICON(kCast)
MENU_ICON(kCheck)
MENU_ICON(kChevronRight)
MENU_ICON(kChevronsDown)
MENU_ICON(kChevronsUp)
MENU_ICON(kCircleCheck)
MENU_ICON(kCircleDot)
MENU_ICON(kCircleSmall)
MENU_ICON(kClipboardPaste)
MENU_ICON(kClipboardType)
MENU_ICON(kCodeXml)
MENU_ICON(kColumns2)
MENU_ICON(kCopy)
MENU_ICON(kCopyPlus)
MENU_ICON(kCopyX)
MENU_ICON(kDownload)
MENU_ICON(kEarth)
MENU_ICON(kEraser)
MENU_ICON(kEye)
MENU_ICON(kEyeOff)
MENU_ICON(kFile)
MENU_ICON(kFileCheck)
MENU_ICON(kFileClock)
MENU_ICON(kFolderOpen)
MENU_ICON(kFolderPlus)
MENU_ICON(kGlobe)
MENU_ICON(kGrid2x2Plus)
MENU_ICON(kGrid2x2X)
MENU_ICON(kGrip)
MENU_ICON(kGroup)
MENU_ICON(kHatGlasses)
MENU_ICON(kHistory)
MENU_ICON(kHouse)
MENU_ICON(kImage)
MENU_ICON(kInfo)
MENU_ICON(kKeyRound)
MENU_ICON(kKeyBackspace)
MENU_ICON(kKeyDown)
MENU_ICON(kKeyEnter)
MENU_ICON(kKeyLeft)
MENU_ICON(kKeyRight)
MENU_ICON(kKeyShift)
MENU_ICON(kKeySpace)
MENU_ICON(kKeyUp)
MENU_ICON(kLanguages)
MENU_ICON(kLayersPlus)
MENU_ICON(kLayoutGrid)
MENU_ICON(kLibraryBig)
MENU_ICON(kLink)
MENU_ICON(kListTree)
MENU_ICON(kListX)
MENU_ICON(kMaximize2)
MENU_ICON(kMinimize)
MENU_ICON(kMinimize2)
MENU_ICON(kMinus)
MENU_ICON(kMoon)
MENU_ICON(kMoonStar)
MENU_ICON(kMousePointerClick)
MENU_ICON(kPalette)
MENU_ICON(kPanelBottom)
MENU_ICON(kPanelBottomClose)
MENU_ICON(kPanelLeft)
MENU_ICON(kPanelLeftClose)
MENU_ICON(kPanelLeftOpen)
MENU_ICON(kPanelRight)
MENU_ICON(kPanelRightClose)
MENU_ICON(kPanelTop)
MENU_ICON(kPanelTopClose)
MENU_ICON(kPause)
MENU_ICON(kPencil)
MENU_ICON(kPictureInPicture)
MENU_ICON(kPilcrow)
MENU_ICON(kPilcrowLeft)
MENU_ICON(kPilcrowRight)
MENU_ICON(kPin)
MENU_ICON(kPinOff)
MENU_ICON(kPlay)
MENU_ICON(kPlus)
MENU_ICON(kPrinter)
MENU_ICON(kPuzzle)
MENU_ICON(kQrCode)
MENU_ICON(kRedo)
MENU_ICON(kRefreshCw)
MENU_ICON(kRepeat)
MENU_ICON(kReplace)
MENU_ICON(kRotateCcw)
MENU_ICON(kRotateCcwSquare)
MENU_ICON(kRotateCw)
MENU_ICON(kRotateCwSquare)
MENU_ICON(kRows2)
MENU_ICON(kSave)
MENU_ICON(kScanSearch)
MENU_ICON(kScissors)
MENU_ICON(kSearch)
MENU_ICON(kSend)
MENU_ICON(kSettings)
MENU_ICON(kShield)
MENU_ICON(kSlidersHorizontal)
MENU_ICON(kSmile)
MENU_ICON(kSmilePlus)
MENU_ICON(kSpellCheck)
MENU_ICON(kSpellCheck2)
MENU_ICON(kSquareArrowOutUpRight)
MENU_ICON(kSquareMousePointer)
MENU_ICON(kSquarePlus)
MENU_ICON(kStar)
MENU_ICON(kTextSelect)
MENU_ICON(kTrash)
MENU_ICON(kUndo)
MENU_ICON(kUngroup)
MENU_ICON(kUnlink)
MENU_ICON(kUserRound)
MENU_ICON(kVolume)
MENU_ICON(kVolumeX)
MENU_ICON(kWrench)
MENU_ICON(kX)
MENU_ICON(kZoomIn)
MENU_ICON(kZoomOut)
#undef MENU_ICON

MenuIconResolver& Resolver() {
  static MenuIconResolver resolver = nullptr;
  return resolver;
}

// An emoji's glyph stands about a sixth larger than the font's size, so at
// this size it fills the 14 DIP of an icon as lucide's ink does.
constexpr int kTextMenuIconFontSize = kMenuIconSize - 3;

class TextMenuIconSource : public gfx::CanvasImageSource {
 public:
  TextMenuIconSource(std::u16string text, SkColor color)
      : gfx::CanvasImageSource(gfx::Size(kMenuIconSize, kMenuIconSize)),
        text_(std::move(text)),
        color_(color) {}

  // gfx::CanvasImageSource:
  void Draw(gfx::Canvas* canvas) override {
    const gfx::FontList base;
    canvas->DrawStringRectWithFlags(
        text_,
        base.DeriveWithSizeDelta(kTextMenuIconFontSize - base.GetFontSize()),
        color_, gfx::Rect(size()),
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_ELLIPSIS |
            gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

 private:
  const std::u16string text_;
  const SkColor color_;
};

}  // namespace

const gfx::VectorIcon& GetMenuVectorIcon(MenuIcon icon) {
  switch (icon) {
    case MenuIcon::kActivity:
      return kActivityIcon;
    case MenuIcon::kAppWindow:
      return kAppWindowIcon;
    case MenuIcon::kArrowDownToLine:
      return kArrowDownToLineIcon;
    case MenuIcon::kArrowDownUp:
      return kArrowDownUpIcon;
    case MenuIcon::kArrowLeft:
      return kArrowLeftIcon;
    case MenuIcon::kArrowLeftToLine:
      return kArrowLeftToLineIcon;
    case MenuIcon::kArrowRight:
      return kArrowRightIcon;
    case MenuIcon::kArrowRightLeft:
      return kArrowRightLeftIcon;
    case MenuIcon::kArrowRightToLine:
      return kArrowRightToLineIcon;
    case MenuIcon::kArrowUpToLine:
      return kArrowUpToLineIcon;
    case MenuIcon::kAudioLines:
      return kAudioLinesIcon;
    case MenuIcon::kBan:
      return kBanIcon;
    case MenuIcon::kBookA:
      return kBookAIcon;
    case MenuIcon::kBookmark:
      return kBookmarkIcon;
    case MenuIcon::kBookmarkPlus:
      return kBookmarkPlusIcon;
    case MenuIcon::kBookMinus:
      return kBookMinusIcon;
    case MenuIcon::kBookOpen:
      return kBookOpenIcon;
    case MenuIcon::kBookOpenText:
      return kBookOpenTextIcon;
    case MenuIcon::kBookPlus:
      return kBookPlusIcon;
    case MenuIcon::kBuilding2:
      return kBuilding2Icon;
    case MenuIcon::kCaptions:
      return kCaptionsIcon;
    case MenuIcon::kCast:
      return kCastIcon;
    case MenuIcon::kCheck:
      return kCheckIcon;
    case MenuIcon::kChevronRight:
      return kChevronRightIcon;
    case MenuIcon::kChevronsDown:
      return kChevronsDownIcon;
    case MenuIcon::kChevronsUp:
      return kChevronsUpIcon;
    case MenuIcon::kCircleCheck:
      return kCircleCheckIcon;
    case MenuIcon::kCircleDot:
      return kCircleDotIcon;
    case MenuIcon::kCircleSmall:
      return kCircleSmallIcon;
    case MenuIcon::kClipboardPaste:
      return kClipboardPasteIcon;
    case MenuIcon::kClipboardType:
      return kClipboardTypeIcon;
    case MenuIcon::kCodeXml:
      return kCodeXmlIcon;
    case MenuIcon::kColumns2:
      return kColumns2Icon;
    case MenuIcon::kCopy:
      return kCopyIcon;
    case MenuIcon::kCopyPlus:
      return kCopyPlusIcon;
    case MenuIcon::kCopyX:
      return kCopyXIcon;
    case MenuIcon::kDownload:
      return kDownloadIcon;
    case MenuIcon::kEarth:
      return kEarthIcon;
    case MenuIcon::kEraser:
      return kEraserIcon;
    case MenuIcon::kEye:
      return kEyeIcon;
    case MenuIcon::kEyeOff:
      return kEyeOffIcon;
    case MenuIcon::kFile:
      return kFileIcon;
    case MenuIcon::kFileCheck:
      return kFileCheckIcon;
    case MenuIcon::kFileClock:
      return kFileClockIcon;
    case MenuIcon::kFolderOpen:
      return kFolderOpenIcon;
    case MenuIcon::kFolderPlus:
      return kFolderPlusIcon;
    case MenuIcon::kGlobe:
      return kGlobeIcon;
    case MenuIcon::kGrid2x2Plus:
      return kGrid2x2PlusIcon;
    case MenuIcon::kGrid2x2X:
      return kGrid2x2XIcon;
    case MenuIcon::kGrip:
      return kGripIcon;
    case MenuIcon::kGroup:
      return kGroupIcon;
    case MenuIcon::kHatGlasses:
      return kHatGlassesIcon;
    case MenuIcon::kHistory:
      return kHistoryIcon;
    case MenuIcon::kHouse:
      return kHouseIcon;
    case MenuIcon::kImage:
      return kImageIcon;
    case MenuIcon::kInfo:
      return kInfoIcon;
    case MenuIcon::kKeyRound:
      return kKeyRoundIcon;
    case MenuIcon::kKeyBackspace:
      return kKeyBackspaceIcon;
    case MenuIcon::kKeyDown:
      return kKeyDownIcon;
    case MenuIcon::kKeyEnter:
      return kKeyEnterIcon;
    case MenuIcon::kKeyLeft:
      return kKeyLeftIcon;
    case MenuIcon::kKeyRight:
      return kKeyRightIcon;
    case MenuIcon::kKeyShift:
      return kKeyShiftIcon;
    case MenuIcon::kKeySpace:
      return kKeySpaceIcon;
    case MenuIcon::kKeyUp:
      return kKeyUpIcon;
    case MenuIcon::kLanguages:
      return kLanguagesIcon;
    case MenuIcon::kLayersPlus:
      return kLayersPlusIcon;
    case MenuIcon::kLayoutGrid:
      return kLayoutGridIcon;
    case MenuIcon::kLibraryBig:
      return kLibraryBigIcon;
    case MenuIcon::kLink:
      return kLinkIcon;
    case MenuIcon::kListTree:
      return kListTreeIcon;
    case MenuIcon::kListX:
      return kListXIcon;
    case MenuIcon::kMaximize2:
      return kMaximize2Icon;
    case MenuIcon::kMinimize:
      return kMinimizeIcon;
    case MenuIcon::kMinimize2:
      return kMinimize2Icon;
    case MenuIcon::kMinus:
      return kMinusIcon;
    case MenuIcon::kMoon:
      return kMoonIcon;
    case MenuIcon::kMoonStar:
      return kMoonStarIcon;
    case MenuIcon::kMousePointerClick:
      return kMousePointerClickIcon;
    case MenuIcon::kPalette:
      return kPaletteIcon;
    case MenuIcon::kPanelBottom:
      return kPanelBottomIcon;
    case MenuIcon::kPanelBottomClose:
      return kPanelBottomCloseIcon;
    case MenuIcon::kPanelLeft:
      return kPanelLeftIcon;
    case MenuIcon::kPanelLeftClose:
      return kPanelLeftCloseIcon;
    case MenuIcon::kPanelLeftOpen:
      return kPanelLeftOpenIcon;
    case MenuIcon::kPanelRight:
      return kPanelRightIcon;
    case MenuIcon::kPanelRightClose:
      return kPanelRightCloseIcon;
    case MenuIcon::kPanelTop:
      return kPanelTopIcon;
    case MenuIcon::kPanelTopClose:
      return kPanelTopCloseIcon;
    case MenuIcon::kPause:
      return kPauseIcon;
    case MenuIcon::kPencil:
      return kPencilIcon;
    case MenuIcon::kPictureInPicture:
      return kPictureInPictureIcon;
    case MenuIcon::kPilcrow:
      return kPilcrowIcon;
    case MenuIcon::kPilcrowLeft:
      return kPilcrowLeftIcon;
    case MenuIcon::kPilcrowRight:
      return kPilcrowRightIcon;
    case MenuIcon::kPin:
      return kPinIcon;
    case MenuIcon::kPinOff:
      return kPinOffIcon;
    case MenuIcon::kPlay:
      return kPlayIcon;
    case MenuIcon::kPlus:
      return kPlusIcon;
    case MenuIcon::kPrinter:
      return kPrinterIcon;
    case MenuIcon::kPuzzle:
      return kPuzzleIcon;
    case MenuIcon::kQrCode:
      return kQrCodeIcon;
    case MenuIcon::kRedo:
      return kRedoIcon;
    case MenuIcon::kRefreshCw:
      return kRefreshCwIcon;
    case MenuIcon::kRepeat:
      return kRepeatIcon;
    case MenuIcon::kReplace:
      return kReplaceIcon;
    case MenuIcon::kRotateCcw:
      return kRotateCcwIcon;
    case MenuIcon::kRotateCcwSquare:
      return kRotateCcwSquareIcon;
    case MenuIcon::kRotateCw:
      return kRotateCwIcon;
    case MenuIcon::kRotateCwSquare:
      return kRotateCwSquareIcon;
    case MenuIcon::kRows2:
      return kRows2Icon;
    case MenuIcon::kSave:
      return kSaveIcon;
    case MenuIcon::kScanSearch:
      return kScanSearchIcon;
    case MenuIcon::kScissors:
      return kScissorsIcon;
    case MenuIcon::kSearch:
      return kSearchIcon;
    case MenuIcon::kSend:
      return kSendIcon;
    case MenuIcon::kSettings:
      return kSettingsIcon;
    case MenuIcon::kShield:
      return kShieldIcon;
    case MenuIcon::kSlidersHorizontal:
      return kSlidersHorizontalIcon;
    case MenuIcon::kSmile:
      return kSmileIcon;
    case MenuIcon::kSmilePlus:
      return kSmilePlusIcon;
    case MenuIcon::kSpellCheck:
      return kSpellCheckIcon;
    case MenuIcon::kSpellCheck2:
      return kSpellCheck2Icon;
    case MenuIcon::kSquareArrowOutUpRight:
      return kSquareArrowOutUpRightIcon;
    case MenuIcon::kSquareMousePointer:
      return kSquareMousePointerIcon;
    case MenuIcon::kSquarePlus:
      return kSquarePlusIcon;
    case MenuIcon::kStar:
      return kStarIcon;
    case MenuIcon::kTextSelect:
      return kTextSelectIcon;
    case MenuIcon::kTrash:
      return kTrashIcon;
    case MenuIcon::kUndo:
      return kUndoIcon;
    case MenuIcon::kUngroup:
      return kUngroupIcon;
    case MenuIcon::kUnlink:
      return kUnlinkIcon;
    case MenuIcon::kUserRound:
      return kUserRoundIcon;
    case MenuIcon::kVolume:
      return kVolumeIcon;
    case MenuIcon::kVolumeX:
      return kVolumeXIcon;
    case MenuIcon::kWrench:
      return kWrenchIcon;
    case MenuIcon::kX:
      return kXIcon;
    case MenuIcon::kZoomIn:
      return kZoomInIcon;
    case MenuIcon::kZoomOut:
      return kZoomOutIcon;
  }
  NOTREACHED();
}

ui::ImageModel GetMenuIcon(MenuIcon icon) {
  return ui::ImageModel::FromVectorIcon(GetMenuVectorIcon(icon),
                                        ui::kColorMenuIcon, kMenuIconSize);
}

void SetMenuIconResolver(MenuIconResolver resolver) {
  Resolver() = resolver;
}

ui::ImageModel GetFallbackMenuIcon(int command_id) {
  if (!Resolver()) {
    return ui::ImageModel();
  }
  const std::optional<MenuIcon> icon = Resolver()(command_id);
  return icon ? GetMenuIcon(*icon) : ui::ImageModel();
}

ui::ImageModel GetTextMenuIcon(const std::u16string& text) {
  const gfx::Size size(kMenuIconSize, kMenuIconSize);
  return ui::ImageModel::FromImageGenerator(
      base::BindRepeating(
          [](const std::u16string& text, const gfx::Size& size,
             const ui::ColorProvider* color_provider) {
            return gfx::ImageSkia(
                std::make_unique<TextMenuIconSource>(
                    text, color_provider->GetColor(ui::kColorMenuIcon)),
                size);
          },
          text, size),
      size);
}

}  // namespace views
