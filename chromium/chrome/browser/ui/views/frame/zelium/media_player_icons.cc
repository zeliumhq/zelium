// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/media_player_icons.h"

#include <iterator>

#include "ui/gfx/vector_icon_types.h"

namespace zelium {

namespace {

// clang-format off

// Each icon is lucide's shape filled and then stroked 2 units wide, as
// lucide's own filled variants are drawn (fill and stroke in the current
// colour): the stroke keeps the rounded corners and the weight of the
// outlined icons beside them.

#define TRIANGLE_PLAY                                   \
    gfx::MOVE_TO, 5, 5,                                 \
    gfx::ARC_TO, 2, 2, 0, 0, 1, 8.008f, 3.272f,         \
    gfx::LINE_TO, 20.005f, 10.27f,                      \
    gfx::ARC_TO, 2, 2, 0, 0, 1, 20.008f, 13.728f,       \
    gfx::LINE_TO, 8.008f, 20.728f,                      \
    gfx::ARC_TO, 2, 2, 0, 0, 1, 5, 19,                  \
    gfx::CLOSE

#define BARS_PAUSE                                      \
    gfx::ROUND_RECT, 14, 3, 5, 18, 1,                   \
    gfx::ROUND_RECT, 5, 3, 5, 18, 1

#define TRIANGLE_PREVIOUS                               \
    gfx::MOVE_TO, 17.971f, 4.285f,                      \
    gfx::ARC_TO, 2, 2, 0, 0, 1, 21, 6,                  \
    gfx::LINE_TO, 21, 18,                               \
    gfx::ARC_TO, 2, 2, 0, 0, 1, 17.971f, 19.715f,       \
    gfx::LINE_TO, 7.974f, 13.717f,                      \
    gfx::ARC_TO, 2, 2, 0, 0, 1, 7.971f, 10.285f,        \
    gfx::CLOSE

#define TRIANGLE_NEXT                                   \
    gfx::MOVE_TO, 6.029f, 4.285f,                       \
    gfx::ARC_TO, 2, 2, 0, 0, 0, 3, 6,                   \
    gfx::LINE_TO, 3, 18,                                \
    gfx::ARC_TO, 2, 2, 0, 0, 0, 6.029f, 19.715f,        \
    gfx::LINE_TO, 16.026f, 13.717f,                     \
    gfx::ARC_TO, 2, 2, 0, 0, 0, 16.029f, 10.285f,       \
    gfx::CLOSE

// lucide "play".
constexpr gfx::PathElement kMediaPlayPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    TRIANGLE_PLAY,
    gfx::NEW_PATH,
    gfx::STROKE, 2,
    TRIANGLE_PLAY
};

// lucide "pause".
constexpr gfx::PathElement kMediaPausePath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    BARS_PAUSE,
    gfx::NEW_PATH,
    gfx::STROKE, 2,
    BARS_PAUSE
};

// lucide "skip-back": the triangle filled, and its bar stroked as lucide
// draws it.
constexpr gfx::PathElement kMediaPreviousPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    TRIANGLE_PREVIOUS,
    gfx::NEW_PATH,
    gfx::STROKE, 2,
    TRIANGLE_PREVIOUS,
    gfx::MOVE_TO, 3, 20,
    gfx::LINE_TO, 3, 4
};

// lucide "skip-forward".
constexpr gfx::PathElement kMediaNextPath[] = {
    gfx::CANVAS_DIMENSIONS, 24,
    TRIANGLE_NEXT,
    gfx::NEW_PATH,
    gfx::STROKE, 2,
    TRIANGLE_NEXT,
    gfx::MOVE_TO, 21, 4,
    gfx::LINE_TO, 21, 20
};

#undef TRIANGLE_PLAY
#undef BARS_PAUSE
#undef TRIANGLE_PREVIOUS
#undef TRIANGLE_NEXT

// clang-format on

constexpr gfx::VectorIconRep kMediaPlayReps[] = {{kMediaPlayPath}};
constexpr gfx::VectorIconRep kMediaPauseReps[] = {{kMediaPausePath}};
constexpr gfx::VectorIconRep kMediaPreviousReps[] = {{kMediaPreviousPath}};
constexpr gfx::VectorIconRep kMediaNextReps[] = {{kMediaNextPath}};

}  // namespace

const gfx::VectorIcon kMediaPlayIcon = {
    kMediaPlayReps, std::size(kMediaPlayReps), "zelium::kMediaPlayIcon"};
const gfx::VectorIcon kMediaPauseIcon = {
    kMediaPauseReps, std::size(kMediaPauseReps), "zelium::kMediaPauseIcon"};
const gfx::VectorIcon kMediaPreviousIcon = {kMediaPreviousReps,
                                            std::size(kMediaPreviousReps),
                                            "zelium::kMediaPreviousIcon"};
const gfx::VectorIcon kMediaNextIcon = {
    kMediaNextReps, std::size(kMediaNextReps), "zelium::kMediaNextIcon"};

}  // namespace zelium
