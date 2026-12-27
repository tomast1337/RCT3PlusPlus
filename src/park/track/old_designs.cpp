// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/track/old_designs.hpp"

#include "core/types.hpp"
#include "park/turns.hpp"
#include "save/model/design.hpp"
#include "strings/ascii.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/glm.hpp>
#include <limits>

namespace rct3::park::track
{

    namespace
    {

        // The shapes of the earlier games' track pieces, by type. Values taken from OpenRCT2 (GPL-3.0),
        // src/openrct2/ride/TrackData.cpp and src/openrct2/ride/ted/TED.*.h: each kTED<piece>'s coordinates (its last
        // tile, the ways it starts and ends up heading, its heights at either end) and definition (its pitch and roll
        // at either end); names from src/openrct2/ride/ted/TrackElemType.h, TrackElemType. Where a piece leaves off
        // is worked out from those as this game's pieces meet: along the grid in the middle of a tile's edge, along a
        // diagonal in the middle of a tile (which the earlier games' diagonal pieces share with the next), and a
        // vertical climb or drop in the middle of its tile, half a tile on from where the earlier games stood it
        // (but for an air-powered coaster's tower, which they stood where this game does). Type 101 is a maze's
        // piece in OpenRCT2's numbering, and the inverted quarter loop up out of a vertical climb in the second game's
        // files (src/openrct2/rct12/RCT12.h, invertedUp90ToFlatQuarterLoopAlias), which it has here.
        constexpr std::array<OldShape, 256> kShapes { {
            { .type = 0, .name = "flat", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 0, .use = OldUse::Plain },
            { .type = 1, .name = "end station", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 0, .use = OldUse::Station },
            { .type = 2, .name = "begin station", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 0, .use = OldUse::Station },
            { .type = 3, .name = "middle station", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 0, .use = OldUse::Station },
            { .type = 4, .name = "up 25", .entry = { 1, 0 }, .exit = { 1, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 16, .use = OldUse::Plain },
            { .type = 5, .name = "up 60", .entry = { 2, 0 }, .exit = { 2, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 64, .use = OldUse::Plain },
            { .type = 6, .name = "flat to up 25", .entry = { 0, 0 }, .exit = { 1, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 8, .use = OldUse::Plain },
            { .type = 7, .name = "up 25 to up 60", .entry = { 1, 0 }, .exit = { 2, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 32, .use = OldUse::Plain },
            { .type = 8, .name = "up 60 to up 25", .entry = { 2, 0 }, .exit = { 1, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 32, .use = OldUse::Plain },
            { .type = 9, .name = "up 25 to flat", .entry = { 1, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 8, .use = OldUse::Plain },
            { .type = 10, .name = "down 25", .entry = { -1, 0 }, .exit = { -1, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -16, .use = OldUse::Plain },
            { .type = 11, .name = "down 60", .entry = { -2, 0 }, .exit = { -2, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -64, .use = OldUse::Plain },
            { .type = 12, .name = "flat to down 25", .entry = { 0, 0 }, .exit = { -1, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -8, .use = OldUse::Plain },
            { .type = 13, .name = "down 25 to down 60", .entry = { -1, 0 }, .exit = { -2, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -32, .use = OldUse::Plain },
            { .type = 14, .name = "down 60 to down 25", .entry = { -2, 0 }, .exit = { -1, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -32, .use = OldUse::Plain },
            { .type = 15, .name = "down 25 to flat", .entry = { -1, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -8, .use = OldUse::Plain },
            { .type = 16, .name = "left quarter turn 5 tiles", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = -2, .ahead = 5, .right = -5, .rise = 0, .use = OldUse::Plain },
            { .type = 17, .name = "right quarter turn 5 tiles", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 2, .ahead = 5, .right = 5, .rise = 0, .use = OldUse::Plain },
            { .type = 18, .name = "flat to left bank", .entry = { 0, 0 }, .exit = { 0, 1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 0, .use = OldUse::Plain },
            { .type = 19, .name = "flat to right bank", .entry = { 0, 0 }, .exit = { 0, -1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 0, .use = OldUse::Plain },
            { .type = 20, .name = "left bank to flat", .entry = { 0, 1 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 0, .use = OldUse::Plain },
            { .type = 21, .name = "right bank to flat", .entry = { 0, -1 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 0, .use = OldUse::Plain },
            { .type = 22, .name = "banked left quarter turn 5 tiles", .entry = { 0, 1 }, .exit = { 0, 1 }, .heading_in = 0, .turn = -2, .ahead = 5, .right = -5, .rise = 0, .use = OldUse::Plain },
            { .type = 23, .name = "banked right quarter turn 5 tiles", .entry = { 0, -1 }, .exit = { 0, -1 }, .heading_in = 0, .turn = 2, .ahead = 5, .right = 5, .rise = 0, .use = OldUse::Plain },
            { .type = 24, .name = "left bank to up 25", .entry = { 0, 1 }, .exit = { 1, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 8, .use = OldUse::Plain },
            { .type = 25, .name = "right bank to up 25", .entry = { 0, -1 }, .exit = { 1, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 8, .use = OldUse::Plain },
            { .type = 26, .name = "up 25 to left bank", .entry = { 1, 0 }, .exit = { 0, 1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 8, .use = OldUse::Plain },
            { .type = 27, .name = "up 25 to right bank", .entry = { 1, 0 }, .exit = { 0, -1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 8, .use = OldUse::Plain },
            { .type = 28, .name = "left bank to down 25", .entry = { 0, 1 }, .exit = { -1, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -8, .use = OldUse::Plain },
            { .type = 29, .name = "right bank to down 25", .entry = { 0, -1 }, .exit = { -1, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -8, .use = OldUse::Plain },
            { .type = 30, .name = "down 25 to left bank", .entry = { -1, 0 }, .exit = { 0, 1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -8, .use = OldUse::Plain },
            { .type = 31, .name = "down 25 to right bank", .entry = { -1, 0 }, .exit = { 0, -1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -8, .use = OldUse::Plain },
            { .type = 32, .name = "left bank", .entry = { 0, 1 }, .exit = { 0, 1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 0, .use = OldUse::Plain },
            { .type = 33, .name = "right bank", .entry = { 0, -1 }, .exit = { 0, -1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 0, .use = OldUse::Plain },
            { .type = 34, .name = "left quarter turn 5 tiles up 25", .entry = { 1, 0 }, .exit = { 1, 0 }, .heading_in = 0, .turn = -2, .ahead = 5, .right = -5, .rise = 64, .use = OldUse::Plain },
            { .type = 35, .name = "right quarter turn 5 tiles up 25", .entry = { 1, 0 }, .exit = { 1, 0 }, .heading_in = 0, .turn = 2, .ahead = 5, .right = 5, .rise = 64, .use = OldUse::Plain },
            { .type = 36, .name = "left quarter turn 5 tiles down 25", .entry = { -1, 0 }, .exit = { -1, 0 }, .heading_in = 0, .turn = -2, .ahead = 5, .right = -5, .rise = -64, .use = OldUse::Plain },
            { .type = 37, .name = "right quarter turn 5 tiles down 25", .entry = { -1, 0 }, .exit = { -1, 0 }, .heading_in = 0, .turn = 2, .ahead = 5, .right = 5, .rise = -64, .use = OldUse::Plain },
            { .type = 38, .name = "sbend left", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 6, .right = -2, .rise = 0, .use = OldUse::Plain },
            { .type = 39, .name = "sbend right", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 6, .right = 2, .rise = 0, .use = OldUse::Plain },
            { .type = 40, .name = "left vertical loop", .entry = { 1, 0 }, .exit = { -1, 0 }, .heading_in = 0, .turn = 0, .ahead = 4, .right = -2, .rise = 0, .use = OldUse::Plain },
            { .type = 41, .name = "right vertical loop", .entry = { 1, 0 }, .exit = { -1, 0 }, .heading_in = 0, .turn = 0, .ahead = 4, .right = 2, .rise = 0, .use = OldUse::Plain },
            { .type = 42, .name = "left quarter turn 3 tiles", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = -2, .ahead = 3, .right = -3, .rise = 0, .use = OldUse::Plain },
            { .type = 43, .name = "right quarter turn 3 tiles", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 2, .ahead = 3, .right = 3, .rise = 0, .use = OldUse::Plain },
            { .type = 44, .name = "left banked quarter turn 3 tiles", .entry = { 0, 1 }, .exit = { 0, 1 }, .heading_in = 0, .turn = -2, .ahead = 3, .right = -3, .rise = 0, .use = OldUse::Plain },
            { .type = 45, .name = "right banked quarter turn 3 tiles", .entry = { 0, -1 }, .exit = { 0, -1 }, .heading_in = 0, .turn = 2, .ahead = 3, .right = 3, .rise = 0, .use = OldUse::Plain },
            { .type = 46, .name = "left quarter turn 3 tiles up 25", .entry = { 1, 0 }, .exit = { 1, 0 }, .heading_in = 0, .turn = -2, .ahead = 3, .right = -3, .rise = 32, .use = OldUse::Plain },
            { .type = 47, .name = "right quarter turn 3 tiles up 25", .entry = { 1, 0 }, .exit = { 1, 0 }, .heading_in = 0, .turn = 2, .ahead = 3, .right = 3, .rise = 32, .use = OldUse::Plain },
            { .type = 48, .name = "left quarter turn 3 tiles down 25", .entry = { -1, 0 }, .exit = { -1, 0 }, .heading_in = 0, .turn = -2, .ahead = 3, .right = -3, .rise = -32, .use = OldUse::Plain },
            { .type = 49, .name = "right quarter turn 3 tiles down 25", .entry = { -1, 0 }, .exit = { -1, 0 }, .heading_in = 0, .turn = 2, .ahead = 3, .right = 3, .rise = -32, .use = OldUse::Plain },
            { .type = 50, .name = "left quarter turn 1 tile", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = -2, .ahead = 1, .right = -1, .rise = 0, .use = OldUse::Plain },
            { .type = 51, .name = "right quarter turn 1 tile", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 2, .ahead = 1, .right = 1, .rise = 0, .use = OldUse::Plain },
            { .type = 52, .name = "left twist down to up", .entry = { 0, 0 }, .exit = { 0, 4 }, .heading_in = 0, .turn = 0, .ahead = 6, .right = 0, .rise = 16, .use = OldUse::Plain },
            { .type = 53, .name = "right twist down to up", .entry = { 0, 0 }, .exit = { 0, 4 }, .heading_in = 0, .turn = 0, .ahead = 6, .right = 0, .rise = 16, .use = OldUse::Plain },
            { .type = 54, .name = "left twist up to down", .entry = { 0, 4 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 6, .right = 0, .rise = -16, .use = OldUse::Plain },
            { .type = 55, .name = "right twist up to down", .entry = { 0, 4 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 6, .right = 0, .rise = -16, .use = OldUse::Plain },
            { .type = 56, .name = "half loop up", .entry = { 1, 0 }, .exit = { 0, 4 }, .heading_in = 0, .turn = 4, .ahead = 2, .right = 0, .rise = 152, .use = OldUse::Plain },
            { .type = 57, .name = "half loop down", .entry = { 0, 4 }, .exit = { -1, 0 }, .heading_in = 0, .turn = 4, .ahead = -2, .right = 0, .rise = -152, .use = OldUse::Plain },
            { .type = 58, .name = "left corkscrew up", .entry = { 0, 0 }, .exit = { 0, 4 }, .heading_in = 0, .turn = -2, .ahead = 3, .right = -3, .rise = 80, .use = OldUse::Plain },
            { .type = 59, .name = "right corkscrew up", .entry = { 0, 0 }, .exit = { 0, 4 }, .heading_in = 0, .turn = 2, .ahead = 3, .right = 3, .rise = 80, .use = OldUse::Plain },
            { .type = 60, .name = "left corkscrew down", .entry = { 0, 4 }, .exit = { 0, 0 }, .heading_in = 0, .turn = -2, .ahead = 3, .right = -3, .rise = -80, .use = OldUse::Plain },
            { .type = 61, .name = "right corkscrew down", .entry = { 0, 4 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 2, .ahead = 3, .right = 3, .rise = -80, .use = OldUse::Plain },
            { .type = 62, .name = "flat to up 60", .entry = { 0, 0 }, .exit = { 2, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 24, .use = OldUse::Plain },
            { .type = 63, .name = "up 60 to flat", .entry = { 2, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 24, .use = OldUse::Plain },
            { .type = 64, .name = "flat to down 60", .entry = { 0, 0 }, .exit = { -2, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -24, .use = OldUse::Plain },
            { .type = 65, .name = "down 60 to flat", .entry = { -2, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -24, .use = OldUse::Plain },
            { .type = 66, .name = "tower base", .known = OldShapeKnown::NoShape },
            { .type = 67, .name = "tower section", .known = OldShapeKnown::NoShape },
            { .type = 68, .name = "flat covered", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 0, .use = OldUse::Enclosed },
            { .type = 69, .name = "up 25 covered", .entry = { 1, 0 }, .exit = { 1, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 16, .use = OldUse::Enclosed },
            { .type = 70, .name = "up 60 covered", .entry = { 2, 0 }, .exit = { 2, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 64, .use = OldUse::Enclosed },
            { .type = 71, .name = "flat to up 25 covered", .entry = { 0, 0 }, .exit = { 1, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 8, .use = OldUse::Enclosed },
            { .type = 72, .name = "up 25 to up 60 covered", .entry = { 1, 0 }, .exit = { 2, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 32, .use = OldUse::Enclosed },
            { .type = 73, .name = "up 60 to up 25 covered", .entry = { 2, 0 }, .exit = { 1, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 32, .use = OldUse::Enclosed },
            { .type = 74, .name = "up 25 to flat covered", .entry = { 1, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 8, .use = OldUse::Enclosed },
            { .type = 75, .name = "down 25 covered", .entry = { -1, 0 }, .exit = { -1, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -16, .use = OldUse::Enclosed },
            { .type = 76, .name = "down 60 covered", .entry = { -2, 0 }, .exit = { -2, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -64, .use = OldUse::Enclosed },
            { .type = 77, .name = "flat to down 25 covered", .entry = { 0, 0 }, .exit = { -1, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -8, .use = OldUse::Enclosed },
            { .type = 78, .name = "down 25 to down 60 covered", .entry = { -1, 0 }, .exit = { -2, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -32, .use = OldUse::Enclosed },
            { .type = 79, .name = "down 60 to down 25 covered", .entry = { -2, 0 }, .exit = { -1, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -32, .use = OldUse::Enclosed },
            { .type = 80, .name = "down 25 to flat covered", .entry = { -1, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -8, .use = OldUse::Enclosed },
            { .type = 81, .name = "left quarter turn 5 tiles covered", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = -2, .ahead = 5, .right = -5, .rise = 0, .use = OldUse::Enclosed },
            { .type = 82, .name = "right quarter turn 5 tiles covered", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 2, .ahead = 5, .right = 5, .rise = 0, .use = OldUse::Enclosed },
            { .type = 83, .name = "sbend left covered", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 6, .right = -2, .rise = 0, .use = OldUse::Enclosed },
            { .type = 84, .name = "sbend right covered", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 6, .right = 2, .rise = 0, .use = OldUse::Enclosed },
            { .type = 85, .name = "left quarter turn 3 tiles covered", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = -2, .ahead = 3, .right = -3, .rise = 0, .use = OldUse::Enclosed },
            { .type = 86, .name = "right quarter turn 3 tiles covered", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 2, .ahead = 3, .right = 3, .rise = 0, .use = OldUse::Enclosed },
            { .type = 87, .name = "left half banked helix up small", .entry = { 0, 1 }, .exit = { 0, 1 }, .heading_in = 0, .turn = 4, .ahead = 0, .right = -6, .rise = 16, .use = OldUse::Plain },
            { .type = 88, .name = "right half banked helix up small", .entry = { 0, -1 }, .exit = { 0, -1 }, .heading_in = 0, .turn = 4, .ahead = 0, .right = 6, .rise = 16, .use = OldUse::Plain },
            { .type = 89, .name = "left half banked helix down small", .entry = { 0, 1 }, .exit = { 0, 1 }, .heading_in = 0, .turn = 4, .ahead = 0, .right = -6, .rise = -16, .use = OldUse::Plain },
            { .type = 90, .name = "right half banked helix down small", .entry = { 0, -1 }, .exit = { 0, -1 }, .heading_in = 0, .turn = 4, .ahead = 0, .right = 6, .rise = -16, .use = OldUse::Plain },
            { .type = 91, .name = "left half banked helix up large", .entry = { 0, 1 }, .exit = { 0, 1 }, .heading_in = 0, .turn = 4, .ahead = 0, .right = -10, .rise = 16, .use = OldUse::Plain },
            { .type = 92, .name = "right half banked helix up large", .entry = { 0, -1 }, .exit = { 0, -1 }, .heading_in = 0, .turn = 4, .ahead = 0, .right = 10, .rise = 16, .use = OldUse::Plain },
            { .type = 93, .name = "left half banked helix down large", .entry = { 0, 1 }, .exit = { 0, 1 }, .heading_in = 0, .turn = 4, .ahead = 0, .right = -10, .rise = -16, .use = OldUse::Plain },
            { .type = 94, .name = "right half banked helix down large", .entry = { 0, -1 }, .exit = { 0, -1 }, .heading_in = 0, .turn = 4, .ahead = 0, .right = 10, .rise = -16, .use = OldUse::Plain },
            { .type = 95, .name = "left quarter turn 1 tile up 60", .entry = { 2, 0 }, .exit = { 2, 0 }, .heading_in = 0, .turn = -2, .ahead = 1, .right = -1, .rise = 64, .use = OldUse::Plain },
            { .type = 96, .name = "right quarter turn 1 tile up 60", .entry = { 2, 0 }, .exit = { 2, 0 }, .heading_in = 0, .turn = 2, .ahead = 1, .right = 1, .rise = 64, .use = OldUse::Plain },
            { .type = 97, .name = "left quarter turn 1 tile down 60", .entry = { -2, 0 }, .exit = { -2, 0 }, .heading_in = 0, .turn = -2, .ahead = 1, .right = -1, .rise = -64, .use = OldUse::Plain },
            { .type = 98, .name = "right quarter turn 1 tile down 60", .entry = { -2, 0 }, .exit = { -2, 0 }, .heading_in = 0, .turn = 2, .ahead = 1, .right = 1, .rise = -64, .use = OldUse::Plain },
            { .type = 99, .name = "brakes", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 0, .use = OldUse::Brakes },
            { .type = 100, .name = "booster", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 0, .use = OldUse::Booster },
            { .type = 101, .name = "multi dim inverted up 90 to flat quarter loop", .entry = { 3, 0 }, .exit = { 0, 4 }, .heading_in = 0, .turn = 4, .ahead = -5, .right = 0, .rise = 128, .use = OldUse::Plain },
            { .type = 102, .name = "left quarter banked helix large up", .entry = { 0, 1 }, .exit = { 0, 1 }, .heading_in = 0, .turn = -2, .ahead = 5, .right = -5, .rise = 16, .use = OldUse::Plain },
            { .type = 103, .name = "right quarter banked helix large up", .entry = { 0, -1 }, .exit = { 0, -1 }, .heading_in = 0, .turn = 2, .ahead = 5, .right = 5, .rise = 16, .use = OldUse::Plain },
            { .type = 104, .name = "left quarter banked helix large down", .entry = { 0, 1 }, .exit = { 0, 1 }, .heading_in = 0, .turn = -2, .ahead = 5, .right = -5, .rise = -16, .use = OldUse::Plain },
            { .type = 105, .name = "right quarter banked helix large down", .entry = { 0, -1 }, .exit = { 0, -1 }, .heading_in = 0, .turn = 2, .ahead = 5, .right = 5, .rise = -16, .use = OldUse::Plain },
            { .type = 106, .name = "left quarter helix large up", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = -2, .ahead = 5, .right = -5, .rise = 16, .use = OldUse::Plain },
            { .type = 107, .name = "right quarter helix large up", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 2, .ahead = 5, .right = 5, .rise = 16, .use = OldUse::Plain },
            { .type = 108, .name = "left quarter helix large down", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = -2, .ahead = 5, .right = -5, .rise = -16, .use = OldUse::Plain },
            { .type = 109, .name = "right quarter helix large down", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 2, .ahead = 5, .right = 5, .rise = -16, .use = OldUse::Plain },
            { .type = 110, .name = "up 25 left banked", .entry = { 1, 1 }, .exit = { 1, 1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 16, .use = OldUse::Plain },
            { .type = 111, .name = "up 25 right banked", .entry = { 1, -1 }, .exit = { 1, -1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 16, .use = OldUse::Plain },
            { .type = 112, .name = "waterfall", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 0, .use = OldUse::Feature },
            { .type = 113, .name = "rapids", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 0, .use = OldUse::Feature },
            { .type = 114, .name = "on ride photo", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 0, .use = OldUse::Photo },
            { .type = 115, .name = "down 25 left banked", .entry = { -1, 1 }, .exit = { -1, 1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -16, .use = OldUse::Plain },
            { .type = 116, .name = "down 25 right banked", .entry = { -1, -1 }, .exit = { -1, -1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -16, .use = OldUse::Plain },
            { .type = 117, .name = "water splash", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 10, .right = 0, .rise = 0, .use = OldUse::Feature },
            { .type = 118, .name = "flat to up 60 long base", .entry = { 0, 0 }, .exit = { 2, 0 }, .heading_in = 0, .turn = 0, .ahead = 8, .right = 0, .rise = 88, .use = OldUse::Plain },
            { .type = 119, .name = "up 60 to flat long base", .entry = { 2, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 8, .right = 0, .rise = 88, .use = OldUse::Plain },
            { .type = 120, .name = "whirlpool", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 0, .use = OldUse::Feature },
            { .type = 121, .name = "down 60 to flat long base", .entry = { -2, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 8, .right = 0, .rise = -88, .use = OldUse::Plain },
            { .type = 122, .name = "flat to down 60 long base", .entry = { 0, 0 }, .exit = { -2, 0 }, .heading_in = 0, .turn = 0, .ahead = 8, .right = 0, .rise = -88, .use = OldUse::Plain },
            { .type = 123, .name = "cable lift hill", .entry = { 1, 0 }, .exit = { -2, 0 }, .heading_in = 0, .turn = 0, .ahead = 8, .right = 0, .rise = -96, .use = OldUse::Lift },
            { .type = 124, .name = "reverse freefall slope", .entry = { 0, 0 }, .exit = { 3, 0 }, .heading_in = 0, .turn = 0, .ahead = 12, .right = 0, .rise = 240, .use = OldUse::Plain },
            { .type = 125, .name = "reverse freefall vertical", .entry = { 3, 0 }, .exit = { 3, 0 }, .heading_in = 0, .turn = 0, .ahead = 0, .right = 0, .rise = 80, .use = OldUse::Plain },
            { .type = 126, .name = "up 90", .entry = { 3, 0 }, .exit = { 3, 0 }, .heading_in = 0, .turn = 0, .ahead = 0, .right = 0, .rise = 32, .use = OldUse::Plain },
            { .type = 127, .name = "down 90", .entry = { -3, 0 }, .exit = { -3, 0 }, .heading_in = 0, .turn = 0, .ahead = 0, .right = 0, .rise = -32, .use = OldUse::Plain },
            { .type = 128, .name = "up 60 to up 90", .entry = { 2, 0 }, .exit = { 3, 0 }, .heading_in = 0, .turn = 0, .ahead = 1, .right = 0, .rise = 56, .use = OldUse::Plain },
            { .type = 129, .name = "down 90 to down 60", .entry = { -3, 0 }, .exit = { -2, 0 }, .heading_in = 0, .turn = 0, .ahead = 1, .right = 0, .rise = -56, .use = OldUse::Plain },
            { .type = 130, .name = "up 90 to up 60", .entry = { 3, 0 }, .exit = { 2, 0 }, .heading_in = 0, .turn = 0, .ahead = 1, .right = 0, .rise = 56, .use = OldUse::Plain },
            { .type = 131, .name = "down 60 to down 90", .entry = { -2, 0 }, .exit = { -3, 0 }, .heading_in = 0, .turn = 0, .ahead = 1, .right = 0, .rise = -56, .use = OldUse::Plain },
            { .type = 132, .name = "brake for drop", .entry = { 0, 0 }, .exit = { -2, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -24, .use = OldUse::Feature },
            { .type = 133, .name = "left eighth to diag", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = -1, .ahead = 5, .right = -2, .rise = 0, .use = OldUse::Plain },
            { .type = 134, .name = "right eighth to diag", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 1, .ahead = 5, .right = 2, .rise = 0, .use = OldUse::Plain },
            { .type = 135, .name = "left eighth to orthogonal", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 1, .turn = -1, .ahead = 5, .right = 2, .rise = 0, .use = OldUse::Plain },
            { .type = 136, .name = "right eighth to orthogonal", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 1, .turn = 1, .ahead = 2, .right = 5, .rise = 0, .use = OldUse::Plain },
            { .type = 137, .name = "left eighth bank to diag", .entry = { 0, 1 }, .exit = { 0, 1 }, .heading_in = 0, .turn = -1, .ahead = 5, .right = -2, .rise = 0, .use = OldUse::Plain },
            { .type = 138, .name = "right eighth bank to diag", .entry = { 0, -1 }, .exit = { 0, -1 }, .heading_in = 0, .turn = 1, .ahead = 5, .right = 2, .rise = 0, .use = OldUse::Plain },
            { .type = 139, .name = "left eighth bank to orthogonal", .entry = { 0, 1 }, .exit = { 0, 1 }, .heading_in = 1, .turn = -1, .ahead = 5, .right = 2, .rise = 0, .use = OldUse::Plain },
            { .type = 140, .name = "right eighth bank to orthogonal", .entry = { 0, -1 }, .exit = { 0, -1 }, .heading_in = 1, .turn = 1, .ahead = 2, .right = 5, .rise = 0, .use = OldUse::Plain },
            { .type = 141, .name = "diag flat", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = 0, .use = OldUse::Plain },
            { .type = 142, .name = "diag up 25", .entry = { 1, 0 }, .exit = { 1, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = 16, .use = OldUse::Plain },
            { .type = 143, .name = "diag up 60", .entry = { 2, 0 }, .exit = { 2, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = 64, .use = OldUse::Plain },
            { .type = 144, .name = "diag flat to up 25", .entry = { 0, 0 }, .exit = { 1, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = 8, .use = OldUse::Plain },
            { .type = 145, .name = "diag up 25 to up 60", .entry = { 1, 0 }, .exit = { 2, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = 32, .use = OldUse::Plain },
            { .type = 146, .name = "diag up 60 to up 25", .entry = { 2, 0 }, .exit = { 1, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = 32, .use = OldUse::Plain },
            { .type = 147, .name = "diag up 25 to flat", .entry = { 1, 0 }, .exit = { 0, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = 8, .use = OldUse::Plain },
            { .type = 148, .name = "diag down 25", .entry = { -1, 0 }, .exit = { -1, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = -16, .use = OldUse::Plain },
            { .type = 149, .name = "diag down 60", .entry = { -2, 0 }, .exit = { -2, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = -64, .use = OldUse::Plain },
            { .type = 150, .name = "diag flat to down 25", .entry = { 0, 0 }, .exit = { -1, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = -8, .use = OldUse::Plain },
            { .type = 151, .name = "diag down 25 to down 60", .entry = { -1, 0 }, .exit = { -2, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = -32, .use = OldUse::Plain },
            { .type = 152, .name = "diag down 60 to down 25", .entry = { -2, 0 }, .exit = { -1, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = -32, .use = OldUse::Plain },
            { .type = 153, .name = "diag down 25 to flat", .entry = { -1, 0 }, .exit = { 0, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = -8, .use = OldUse::Plain },
            { .type = 154, .name = "diag flat to up 60", .entry = { 0, 0 }, .exit = { 2, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = 24, .use = OldUse::Plain },
            { .type = 155, .name = "diag up 60 to flat", .entry = { 2, 0 }, .exit = { 0, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = 24, .use = OldUse::Plain },
            { .type = 156, .name = "diag flat to down 60", .entry = { 0, 0 }, .exit = { -2, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = -24, .use = OldUse::Plain },
            { .type = 157, .name = "diag down 60 to flat", .entry = { -2, 0 }, .exit = { 0, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = -24, .use = OldUse::Plain },
            { .type = 158, .name = "diag flat to left bank", .entry = { 0, 0 }, .exit = { 0, 1 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = 0, .use = OldUse::Plain },
            { .type = 159, .name = "diag flat to right bank", .entry = { 0, 0 }, .exit = { 0, -1 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = 0, .use = OldUse::Plain },
            { .type = 160, .name = "diag left bank to flat", .entry = { 0, 1 }, .exit = { 0, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = 0, .use = OldUse::Plain },
            { .type = 161, .name = "diag right bank to flat", .entry = { 0, -1 }, .exit = { 0, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = 0, .use = OldUse::Plain },
            { .type = 162, .name = "diag left bank to up 25", .entry = { 0, 1 }, .exit = { 1, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = 8, .use = OldUse::Plain },
            { .type = 163, .name = "diag right bank to up 25", .entry = { 0, -1 }, .exit = { 1, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = 8, .use = OldUse::Plain },
            { .type = 164, .name = "diag up 25 to left bank", .entry = { 1, 0 }, .exit = { 0, 1 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = 8, .use = OldUse::Plain },
            { .type = 165, .name = "diag up 25 to right bank", .entry = { 1, 0 }, .exit = { 0, -1 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = 8, .use = OldUse::Plain },
            { .type = 166, .name = "diag left bank to down 25", .entry = { 0, 1 }, .exit = { -1, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = -8, .use = OldUse::Plain },
            { .type = 167, .name = "diag right bank to down 25", .entry = { 0, -1 }, .exit = { -1, 0 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = -8, .use = OldUse::Plain },
            { .type = 168, .name = "diag down 25 to left bank", .entry = { -1, 0 }, .exit = { 0, 1 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = -8, .use = OldUse::Plain },
            { .type = 169, .name = "diag down 25 to right bank", .entry = { -1, 0 }, .exit = { 0, -1 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = -8, .use = OldUse::Plain },
            { .type = 170, .name = "diag left bank", .entry = { 0, 1 }, .exit = { 0, 1 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = 0, .use = OldUse::Plain },
            { .type = 171, .name = "diag right bank", .entry = { 0, -1 }, .exit = { 0, -1 }, .heading_in = 1, .turn = 0, .ahead = 2, .right = 2, .rise = 0, .use = OldUse::Plain },
            { .type = 172, .name = "log flume reverser", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 0, .use = OldUse::Feature },
            { .type = 173, .name = "spinning tunnel", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 0, .use = OldUse::Feature },
            { .type = 174, .name = "left barrel roll up to down", .entry = { 0, 0 }, .exit = { 0, 4 }, .heading_in = 0, .turn = 0, .ahead = 6, .right = 0, .rise = 32, .use = OldUse::Plain },
            { .type = 175, .name = "right barrel roll up to down", .entry = { 0, 0 }, .exit = { 0, 4 }, .heading_in = 0, .turn = 0, .ahead = 6, .right = 0, .rise = 32, .use = OldUse::Plain },
            { .type = 176, .name = "left barrel roll down to up", .entry = { 0, 4 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 6, .right = 0, .rise = -32, .use = OldUse::Plain },
            { .type = 177, .name = "right barrel roll down to up", .entry = { 0, 4 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 6, .right = 0, .rise = -32, .use = OldUse::Plain },
            { .type = 178, .name = "left bank to left quarter turn 3 tiles up 25", .entry = { 0, 1 }, .exit = { 1, 0 }, .heading_in = 0, .turn = -2, .ahead = 3, .right = -3, .rise = 24, .use = OldUse::Plain },
            { .type = 179, .name = "right bank to right quarter turn 3 tiles up 25", .entry = { 0, -1 }, .exit = { 1, 0 }, .heading_in = 0, .turn = 2, .ahead = 3, .right = 3, .rise = 24, .use = OldUse::Plain },
            { .type = 180, .name = "left quarter turn 3 tiles down 25 to left bank", .entry = { -1, 0 }, .exit = { 0, 1 }, .heading_in = 0, .turn = -2, .ahead = 3, .right = -3, .rise = -24, .use = OldUse::Plain },
            { .type = 181, .name = "right quarter turn 3 tiles down 25 to right bank", .entry = { -1, 0 }, .exit = { 0, -1 }, .heading_in = 0, .turn = 2, .ahead = 3, .right = 3, .rise = -24, .use = OldUse::Plain },
            { .type = 182, .name = "powered lift", .entry = { 1, 0 }, .exit = { 1, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 16, .use = OldUse::Lift },
            { .type = 183, .name = "left large half loop up", .entry = { 1, 0 }, .exit = { 0, 4 }, .heading_in = 0, .turn = 4, .ahead = 4, .right = -2, .rise = 280, .use = OldUse::Plain },
            { .type = 184, .name = "right large half loop up", .entry = { 1, 0 }, .exit = { 0, 4 }, .heading_in = 0, .turn = 4, .ahead = 4, .right = 2, .rise = 280, .use = OldUse::Plain },
            { .type = 185, .name = "left large half loop down", .entry = { 0, 4 }, .exit = { -1, 0 }, .heading_in = 0, .turn = 4, .ahead = -4, .right = -2, .rise = -280, .use = OldUse::Plain },
            { .type = 186, .name = "right large half loop down", .entry = { 0, 4 }, .exit = { -1, 0 }, .heading_in = 0, .turn = 4, .ahead = -4, .right = 2, .rise = -280, .use = OldUse::Plain },
            { .type = 187, .name = "left flyer twist up", .entry = { 0, 0 }, .exit = { 0, 4 }, .heading_in = 0, .turn = 0, .ahead = 6, .right = 0, .rise = -16, .use = OldUse::Plain },
            { .type = 188, .name = "right flyer twist up", .entry = { 0, 0 }, .exit = { 0, 4 }, .heading_in = 0, .turn = 0, .ahead = 6, .right = 0, .rise = -16, .use = OldUse::Plain },
            { .type = 189, .name = "left flyer twist down", .entry = { 0, 0 }, .exit = { 0, 4 }, .heading_in = 0, .turn = 0, .ahead = 6, .right = 0, .rise = 16, .use = OldUse::Plain },
            { .type = 190, .name = "right flyer twist down", .entry = { 0, 0 }, .exit = { 0, 4 }, .heading_in = 0, .turn = 0, .ahead = 6, .right = 0, .rise = 16, .use = OldUse::Plain },
            { .type = 191, .name = "flyer half loop uninverted up", .entry = { 1, 0 }, .exit = { 0, 4 }, .heading_in = 0, .turn = 4, .ahead = 2, .right = 0, .rise = 120, .use = OldUse::Plain },
            { .type = 192, .name = "flyer half loop inverted down", .entry = { 0, 0 }, .exit = { -1, 4 }, .heading_in = 0, .turn = 4, .ahead = -2, .right = 0, .rise = -120, .use = OldUse::Plain },
            { .type = 193, .name = "left flyer corkscrew up", .entry = { 0, 0 }, .exit = { 0, 4 }, .heading_in = 0, .turn = -2, .ahead = 3, .right = -3, .rise = 48, .use = OldUse::Plain },
            { .type = 194, .name = "right flyer corkscrew up", .entry = { 0, 0 }, .exit = { 0, 4 }, .heading_in = 0, .turn = 2, .ahead = 3, .right = 3, .rise = 48, .use = OldUse::Plain },
            { .type = 195, .name = "left flyer corkscrew down", .entry = { 0, 0 }, .exit = { 0, 4 }, .heading_in = 0, .turn = -2, .ahead = 3, .right = -3, .rise = -48, .use = OldUse::Plain },
            { .type = 196, .name = "right flyer corkscrew down", .entry = { 0, 0 }, .exit = { 0, 4 }, .heading_in = 0, .turn = 2, .ahead = 3, .right = 3, .rise = -48, .use = OldUse::Plain },
            { .type = 197, .name = "heart line transfer up", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 4, .ahead = 0, .right = 0, .rise = 32, .use = OldUse::Feature },
            { .type = 198, .name = "heart line transfer down", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 4, .ahead = 0, .right = 0, .rise = -32, .use = OldUse::Feature },
            { .type = 199, .name = "left heart line roll", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 12, .right = 0, .rise = 0, .use = OldUse::Feature },
            { .type = 200, .name = "right heart line roll", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 12, .right = 0, .rise = 0, .use = OldUse::Feature },
            { .type = 201, .name = "minigolf hole a", .known = OldShapeKnown::NoShape },
            { .type = 202, .name = "minigolf hole b", .known = OldShapeKnown::NoShape },
            { .type = 203, .name = "minigolf hole c", .known = OldShapeKnown::NoShape },
            { .type = 204, .name = "minigolf hole d", .known = OldShapeKnown::NoShape },
            { .type = 205, .name = "minigolf hole e", .known = OldShapeKnown::NoShape },
            { .type = 206, .name = "multi dim inverted flat to down 90 quarter loop", .entry = { 0, 0 }, .exit = { -3, 4 }, .heading_in = 0, .turn = 4, .ahead = 5, .right = 0, .rise = -96, .use = OldUse::Plain },
            { .type = 207, .name = "up 90 to inverted flat quarter loop", .entry = { 3, 0 }, .exit = { 0, 4 }, .heading_in = 0, .turn = 4, .ahead = -5, .right = 0, .rise = 128, .use = OldUse::Plain },
            { .type = 208, .name = "inverted flat to down 90 quarter loop", .entry = { 0, 4 }, .exit = { -3, 0 }, .heading_in = 0, .turn = 4, .ahead = 5, .right = 0, .rise = -128, .use = OldUse::Plain },
            { .type = 209, .name = "left curved lift hill", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = -2, .ahead = 3, .right = -3, .rise = 16, .use = OldUse::Lift },
            { .type = 210, .name = "right curved lift hill", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 2, .ahead = 3, .right = 3, .rise = 16, .use = OldUse::Lift },
            { .type = 211, .name = "left reverser", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 6, .right = 0, .rise = 0, .use = OldUse::Feature },
            { .type = 212, .name = "right reverser", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 6, .right = 0, .rise = 0, .use = OldUse::Feature },
            { .type = 213, .name = "air thrust top cap", .entry = { 3, 0 }, .exit = { -3, 0 }, .heading_in = 0, .turn = 0, .ahead = 4, .right = 0, .rise = 0, .use = OldUse::Plain },
            { .type = 214, .name = "air thrust vertical down", .entry = { -3, 0 }, .exit = { -3, 0 }, .heading_in = 0, .turn = 0, .ahead = 0, .right = 0, .rise = -80, .use = OldUse::Plain },
            { .type = 215, .name = "air thrust vertical down to level", .entry = { -3, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 12, .right = 0, .rise = -240, .use = OldUse::Plain },
            { .type = 216, .name = "block brakes", .entry = { 0, 0 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 0, .use = OldUse::BlockBrake },
            { .type = 217, .name = "left banked quarter turn 3 tile up 25", .entry = { 1, 1 }, .exit = { 1, 1 }, .heading_in = 0, .turn = -2, .ahead = 3, .right = -3, .rise = 32, .use = OldUse::Plain },
            { .type = 218, .name = "right banked quarter turn 3 tile up 25", .entry = { 1, -1 }, .exit = { 1, -1 }, .heading_in = 0, .turn = 2, .ahead = 3, .right = 3, .rise = 32, .use = OldUse::Plain },
            { .type = 219, .name = "left banked quarter turn 3 tile down 25", .entry = { -1, 1 }, .exit = { -1, 1 }, .heading_in = 0, .turn = -2, .ahead = 3, .right = -3, .rise = -32, .use = OldUse::Plain },
            { .type = 220, .name = "right banked quarter turn 3 tile down 25", .entry = { -1, -1 }, .exit = { -1, -1 }, .heading_in = 0, .turn = 2, .ahead = 3, .right = 3, .rise = -32, .use = OldUse::Plain },
            { .type = 221, .name = "left banked quarter turn 5 tile up 25", .entry = { 1, 1 }, .exit = { 1, 1 }, .heading_in = 0, .turn = -2, .ahead = 5, .right = -5, .rise = 64, .use = OldUse::Plain },
            { .type = 222, .name = "right banked quarter turn 5 tile up 25", .entry = { 1, -1 }, .exit = { 1, -1 }, .heading_in = 0, .turn = 2, .ahead = 5, .right = 5, .rise = 64, .use = OldUse::Plain },
            { .type = 223, .name = "left banked quarter turn 5 tile down 25", .entry = { -1, 1 }, .exit = { -1, 1 }, .heading_in = 0, .turn = -2, .ahead = 5, .right = -5, .rise = -64, .use = OldUse::Plain },
            { .type = 224, .name = "right banked quarter turn 5 tile down 25", .entry = { -1, -1 }, .exit = { -1, -1 }, .heading_in = 0, .turn = 2, .ahead = 5, .right = 5, .rise = -64, .use = OldUse::Plain },
            { .type = 225, .name = "up 25 to left banked up 25", .entry = { 1, 0 }, .exit = { 1, 1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 16, .use = OldUse::Plain },
            { .type = 226, .name = "up 25 to right banked up 25", .entry = { 1, 0 }, .exit = { 1, -1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 16, .use = OldUse::Plain },
            { .type = 227, .name = "left banked up 25 to up 25", .entry = { 1, 1 }, .exit = { 1, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 16, .use = OldUse::Plain },
            { .type = 228, .name = "right banked up 25 to up 25", .entry = { 1, -1 }, .exit = { 1, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 16, .use = OldUse::Plain },
            { .type = 229, .name = "down 25 to left banked down 25", .entry = { -1, 0 }, .exit = { -1, 1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -16, .use = OldUse::Plain },
            { .type = 230, .name = "down 25 to right banked down 25", .entry = { -1, 0 }, .exit = { -1, -1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -16, .use = OldUse::Plain },
            { .type = 231, .name = "left banked down 25 to down 25", .entry = { -1, 1 }, .exit = { -1, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -16, .use = OldUse::Plain },
            { .type = 232, .name = "right banked down 25 to down 25", .entry = { -1, -1 }, .exit = { -1, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -16, .use = OldUse::Plain },
            { .type = 233, .name = "left banked flat to left banked up 25", .entry = { 0, 1 }, .exit = { 1, 1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 8, .use = OldUse::Plain },
            { .type = 234, .name = "right banked flat to right banked up 25", .entry = { 0, -1 }, .exit = { 1, -1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 8, .use = OldUse::Plain },
            { .type = 235, .name = "left banked up 25 to left banked flat", .entry = { 1, 1 }, .exit = { 0, 1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 8, .use = OldUse::Plain },
            { .type = 236, .name = "right banked up 25 to right banked flat", .entry = { 1, -1 }, .exit = { 0, -1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 8, .use = OldUse::Plain },
            { .type = 237, .name = "left banked flat to left banked down 25", .entry = { 0, 1 }, .exit = { -1, 1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -8, .use = OldUse::Plain },
            { .type = 238, .name = "right banked flat to right banked down 25", .entry = { 0, -1 }, .exit = { -1, -1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -8, .use = OldUse::Plain },
            { .type = 239, .name = "left banked down 25 to left banked flat", .entry = { -1, 1 }, .exit = { 0, 1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -8, .use = OldUse::Plain },
            { .type = 240, .name = "right banked down 25 to right banked flat", .entry = { -1, -1 }, .exit = { 0, -1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -8, .use = OldUse::Plain },
            { .type = 241, .name = "flat to left banked up 25", .entry = { 0, 0 }, .exit = { 1, 1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 8, .use = OldUse::Plain },
            { .type = 242, .name = "flat to right banked up 25", .entry = { 0, 0 }, .exit = { 1, -1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 8, .use = OldUse::Plain },
            { .type = 243, .name = "left banked up 25 to flat", .entry = { 1, 1 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 8, .use = OldUse::Plain },
            { .type = 244, .name = "right banked up 25 to flat", .entry = { 1, -1 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = 8, .use = OldUse::Plain },
            { .type = 245, .name = "flat to left banked down 25", .entry = { 0, 0 }, .exit = { -1, 1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -8, .use = OldUse::Plain },
            { .type = 246, .name = "flat to right banked down 25", .entry = { 0, 0 }, .exit = { -1, -1 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -8, .use = OldUse::Plain },
            { .type = 247, .name = "left banked down 25 to flat", .entry = { -1, 1 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -8, .use = OldUse::Plain },
            { .type = 248, .name = "right banked down 25 to flat", .entry = { -1, -1 }, .exit = { 0, 0 }, .heading_in = 0, .turn = 0, .ahead = 2, .right = 0, .rise = -8, .use = OldUse::Plain },
            { .type = 249, .name = "left quarter turn 1 tile up 90", .entry = { 3, 0 }, .exit = { 3, 0 }, .heading_in = 0, .turn = -2, .ahead = 0, .right = 0, .rise = 96, .use = OldUse::Plain },
            { .type = 250, .name = "right quarter turn 1 tile up 90", .entry = { 3, 0 }, .exit = { 3, 0 }, .heading_in = 0, .turn = 2, .ahead = 0, .right = 0, .rise = 96, .use = OldUse::Plain },
            { .type = 251, .name = "left quarter turn 1 tile down 90", .entry = { -3, 0 }, .exit = { -3, 0 }, .heading_in = 0, .turn = -2, .ahead = 0, .right = 0, .rise = -96, .use = OldUse::Plain },
            { .type = 252, .name = "right quarter turn 1 tile down 90", .entry = { -3, 0 }, .exit = { -3, 0 }, .heading_in = 0, .turn = 2, .ahead = 0, .right = 0, .rise = -96, .use = OldUse::Plain },
            { .type = 253, .name = "multi dim up 90 to inverted flat quarter loop", .entry = { 3, 0 }, .exit = { 0, 4 }, .heading_in = 0, .turn = 4, .ahead = -5, .right = 0, .rise = 96, .use = OldUse::Plain },
            { .type = 254, .name = "multi dim flat to down 90 quarter loop", .entry = { 0, 0 }, .exit = { -3, 4 }, .heading_in = 0, .turn = 4, .ahead = 5, .right = 0, .rise = -128, .use = OldUse::Plain },
            { .type = 255, .name = "multi dim inverted up 90 to flat quarter loop", .entry = { 3, 0 }, .exit = { 0, 4 }, .heading_in = 0, .turn = 4, .ahead = -5, .right = 0, .rise = 128, .use = OldUse::Plain },
        } };

        constexpr f32 kOldUnitsPerTile = 32;
        /// How far, in tiles, a piece of ours may leave off from where an old piece does and still stand in for it.
        /// Chosen to tell curves of neighbouring sizes apart, which leave off a whole tile apart or more.
        constexpr f32 kMargin = 0.3f;
        /// Closer than this, in tiles, a track's end meets its start.
        constexpr f32 kMeets = 0.05f;

        /// Higher or lower than this, in tiles, and a piece of ours may still stand in: the earlier games built their
        /// loops and corkscrews taller for their width than this game does, while slopes rise alike. A track
        /// that climbs one and comes down another of them closes all the same.
        constexpr f32 kHeightMargin = 0.75f;
        /// Rising or falling less than this, in tiles, a piece runs level.
        constexpr f32 kLevel = 0.05f;
        /// How much a difference in height counts against a piece, beside one across the ground.
        constexpr f32 kHeightWeight = 0.25f;

        /// A bank in -3..4 eighths.
        i32 wrapped_bank(i32 bank)
        {
            return ((bank + 3) % 8 + 8) % 8 - 3;
        }

        /// How far `laid`'s heading is turned from the way its track runs, when it ends as `old` does: 0, or at
        /// a vertical end 4, where a piece's line may point back the other way, upside down, as it climbs.
        std::optional<i32> end_offset(PieceEnd laid, PieceEnd old)
        {
            if (laid.slope != old.slope)
                return std::nullopt;
            if (laid.bank == old.bank)
                return 0;
            constexpr i32 kVertical = 3;
            if (std::abs(old.slope) == kVertical && wrapped_bank(laid.bank + kUpsideDown) == old.bank)
                return 4;
            return std::nullopt;
        }

        /// The way along the park's ground a heading along the grid points, one unit long.
        glm::vec3 ahead_of(Heading8 heading)
        {
            const auto [col, row] = heading.side().value_or(Side::kNextCol).step();
            return { static_cast<f32>(col), 0, static_cast<f32>(row) };
        }

        /// How badly `shape` does `use`'s job and the rest of what an old piece asks, lower better; none when it may not
        /// stand in at all.
        std::optional<i32> unlikeness(const PieceShape* shape, OldUse use, bool chain)
        {
            const PieceRecord& r = shape->record;
            if ((use == OldUse::Station) != (shape->use == PieceUse::Station) || (r.flags & kPieceLift) != 0)
                return std::nullopt;
            const bool brakes = r.role == kRoleBrakes, block = r.role == kRoleBlockBrake, photo = r.role == kRolePhoto;
            const bool booster = (shape->toggles & toggle_bit(PieceToggle::Booster)) != 0;
            i32 score = 0;
            // The job first: a piece of another job is a poor stand-in, and one with a job a poor plain piece.
            const bool job_kept = use == OldUse::Brakes ? brakes : use == OldUse::BlockBrake ? block : use == OldUse::Photo ? photo : use == OldUse::Booster ? booster : !(brakes || block || photo || booster);
            score += job_kept ? 0 : 8;
            const bool chained = (shape->toggles & toggle_bit(PieceToggle::Chain)) != 0;
            score += chained == (chain || use == OldUse::Lift) ? 0 : 4;
            const bool enclosed = (shape->toggles & toggle_bit(PieceToggle::Enclosed)) != 0;
            score += enclosed == (use == OldUse::Enclosed) ? 0 : 2;
            score += shape->use == PieceUse::Special && use != OldUse::Station ? 1 : 0;
            return score;
        }

    } // namespace

    const OldShape& old_shape(u8 type) noexcept
    {
        return kShapes[type];
    }

    const char* to_string(OldMiss miss) noexcept
    {
        switch (miss)
        {
            case OldMiss::NoShape:
                return "not a coaster's piece";
            case OldMiss::NoPiece:
                return "no piece of the ride starts and ends that way";
            case OldMiss::Misfit:
                return "no piece of the ride is that size";
            case OldMiss::AfterUnknown:
                return "follows a piece left out whose end is not known";
        }
        return "unknown";
    }

    ImportedTrack import_old_track(std::span<const save::OldPiece> old, const PieceCatalogue* catalogue, const TrackRules* rules, const save::model::TerrainGrid* grid)
    {
        ImportedTrack out;
        const f32 tile = grid->tile_size_x;
        if (tile <= 0)
            return out;
        // The open end, and the way the track runs there: at a vertical end a piece's own heading may point back
        // the other way, upside down (end_offset), so the way the old track runs is kept apart.
        TrackTip tip;
        Heading8 travel;
        std::optional<TrackTip> start;
        std::optional<LaidPiece> last;
        bool laying = true;
        bool lost = false; ///< Past a piece whose end is not known: nothing after it can be placed
        for (usize i = 0; i < old.size(); ++i)
        {
            // 1. The old piece's shape; one upside down has its banks turned over.
            const OldShape& shape = old_shape(old[i].type);
            if (lost || shape.known != OldShapeKnown::Yes)
            {
                out.missed.push_back({ .index = i, .type = old[i].type, .why = lost ? OldMiss::AfterUnknown : OldMiss::NoShape });
                lost = true;
                continue;
            }
            constexpr u8 kUpsideDownBit = 0x40; ///< Of an old piece's qualifier (save/old_design.hpp)
            const bool flipped = (old[i].qualifier & kUpsideDownBit) != 0;
            const auto ours = [&](OldEnd end) { return PieceEnd { .slope = end.slope, .bank = flipped ? wrapped_bank(end.bank + kUpsideDown) : end.bank, .heading = { } }; };
            const PieceEnd entry = ours(shape.entry), exit = ours(shape.exit);
            // Where it leaves off, in tiles ahead, to the right and up in its own frame.
            const glm::vec3 wanted { 0.5f * static_cast<f32>(shape.ahead), 0.5f * static_cast<f32>(shape.right), static_cast<f32>(shape.rise) / kOldUnitsPerTile };
            const Heading8 travel_out = travel.turned(shape.turn);
            // The piece's own frame: along the grid, a diagonal start an eighth to its right.
            const Heading8 frame = travel.turned(-shape.heading_in);

            // 2. The ride's pieces that carry on from the open end, laid there; for the first piece, any that starts as
            // it does, set down on tile 0, 0 turned so that the track runs along the park's +X.
            struct Candidate
            {
                LaidPiece laid { };
                save::model::PlacedObject object { };
                TrackTip from { };
                TrackTip next { };
            };
            std::vector<Candidate> candidates;
            if (i > 0)
            {
                for (const LaidPiece& laid : pieces_after(catalogue->pieces, tip.end, last))
                    if (const auto placed = place_after(&tip, &catalogue->pieces[laid.index], laid.reversed, grid))
                        candidates.push_back({ .laid = laid, .object = placed->object, .from = tip, .next = placed->next });
            }
            else
            {
                for (usize k = 0; k < catalogue->pieces.size(); ++k)
                    for (const bool reversed : { false, true })
                    {
                        const PieceShape& p = catalogue->pieces[k];
                        const PieceEnd e = laid_entry(&p, reversed);
                        const auto offset = end_offset(e, entry);
                        const auto turn = offset ? Heading8::from(shape.heading_in + *offset - e.heading.value).quarter_turns() : std::nullopt;
                        if (!turn || p.record.positioning != object::Positioning::Tile)
                            continue;
                        const save::model::PlacedObject o { .symbol = p.record.item, .col = 0, .row = 0, .base_height = 0, .rotation = turn->value, .force_absolute_height = true };
                        candidates.push_back({ .laid = { .index = k, .reversed = reversed }, .object = o, .from = start_of(&o, &p, reversed, grid), .next = tip_of(&o, &p, reversed, grid) });
                    }
            }

            // 3. The likeliest of those that end as it does and leave off where it does.
            const Candidate* best = nullptr;
            i32 best_score = std::numeric_limits<i32>::max();
            f32 best_error = 0;
            bool same_ends = false;
            for (const Candidate& c : candidates)
            {
                const PieceShape& p = catalogue->pieces[c.laid.index];
                const auto offset = end_offset(laid_exit(&p, c.laid.reversed), exit);
                if (!lists_piece(rules, p.record.name) || !offset || c.next.end.heading != travel_out.turned(*offset))
                    continue;
                const auto score = unlikeness(&p, shape.use, old[i].chain());
                if (!score)
                    continue;
                same_ends = true;
                const glm::vec3 d = (c.next.position - c.from.position) / tile;
                const glm::vec3 reach { glm::dot(d, ahead_of(frame)), glm::dot(d, ahead_of(frame.turned(2))), d.y };
                const f32 across = std::max(std::abs(reach.x - wanted.x), std::abs(reach.y - wanted.y));
                const f32 up = std::abs(reach.z - wanted.z);
                // Taller or lower, but climbing where the old piece climbs and falling where it falls.
                const auto way = [](f32 rise) { return rise > kLevel ? 1 : rise < -kLevel ? -1 : 0; };
                if (across > kMargin || up > kHeightMargin || (way(wanted.z) != 0 && way(reach.z) != way(wanted.z)))
                    continue;
                const f32 error = across + up * kHeightWeight;
                if (*score < best_score || (*score == best_score && error < best_error))
                {
                    best = &c;
                    best_score = *score;
                    best_error = error;
                }
            }

            // 4. Laid while every piece before it was, else only matched; past a piece not matched, the next starts
            // where the old one would have left off.
            if (best == nullptr)
            {
                out.missed.push_back({ .index = i, .type = old[i].type, .why = same_ends ? OldMiss::Misfit : OldMiss::NoPiece });
                laying = false;
                if (i == 0)
                    tip = TrackTip { .position = { }, .end = entry };
                if (!start)
                    start = tip;
                tip.position += (wanted.x * ahead_of(frame) + wanted.y * ahead_of(frame.turned(2)) + glm::vec3 { 0, wanted.z, 0 }) * tile;
                tip.end = { .slope = exit.slope, .bank = exit.bank, .heading = travel_out };
                travel = travel_out;
                last.reset();
                continue;
            }
            ++out.matched;
            out.stand_ins += shape.use == OldUse::Feature ? 1 : 0;
            out.lost_chains += (old[i].chain() || shape.use == OldUse::Lift) && (catalogue->pieces[best->laid.index].toggles & toggle_bit(PieceToggle::Chain)) == 0 ? 1 : 0;
            if (!start)
                start = best->from;
            // A brake keeps the speed it was set to. The earlier games keep it in steps of 4.5 mph (OpenRCT2:
            // src/openrct2/rct12/TD46.cpp convertFromTD46Flags doubles it, and
            // src/openrct2-ui/windows/RideConstruction.cpp shows that times 9/4 as a velocity in mph).
            // shortcut: a booster's speed is left at the ride's, its scale differing by ride type in the earlier games; carry it once checked.
            constexpr f32 kBrakeStep = 4.5f * 0.44704f; ///< Metres a second in one step
            const std::optional<i32> brake_speed = shape.use == OldUse::Brakes && old[i].low_bits() > 0 ? std::optional(static_cast<i32>(std::lround(kBrakeStep * old[i].low_bits()))) : std::nullopt;
            if (laying)
                out.pieces.push_back({ .symbol = catalogue->pieces[best->laid.index].record.name, .tile_x = best->object.col, .tile_z = best->object.row, .height = best->object.base_height.value_or(0), .direction = static_cast<u8>(best->object.rotation), .reversed = best->laid.reversed, .brake_speed = brake_speed });
            tip = best->next;
            travel = travel_out;
            last = best->laid;
        }
        out.closed = laying && start && glm::length(tip.position - start->position) < kMeets * tile && end_offset(tip.end, start->end) && travel == Heading8 { };
        return out;
    }

    std::optional<std::string_view> old_ride_kind(const save::OldDesign* design) noexcept
    {
        // Kinds chosen by what each coaster is. Both earlier games number their coasters alike (OpenRCT2:
        // src/openrct2/ride/Ride.h RIDE_TYPE_*, and src/openrct2/rct1/Tables.cpp GetRideType for the first game's),
        // but for type 0 and 62; a few kinds are told apart by their vehicle (src/openrct2/rct1/RCT1.h VehicleType for
        // the first game's numbers).
        constexpr u8 kFirstWoodenMineCars = 21, kFirstNonLoopingTwister = 71, kFirstHyperTrain = 79;
        const bool first = design->game != save::OldGame::Second;
        const std::string_view vehicle = design->vehicle;
        switch (design->ride_type)
        {
            case 0:
                return first ? "WoodenRC" : "SpiralCoaster";
            case 1:
                return "StandupCoaster";
            case 2:
                return "SuspendedSwinging";
            case 3:
                return "InvertedRollerCoaster";
            case 4:
                return "JuniorCoaster";
            case 7:
                return "MiniSuspended";
            case 9:
                // The first game's wooden mine cars ran on the same track as its mouse.
                return (first && design->vehicle_number == kFirstWoodenMineCars) || vehicle == "WMMINE" ? "WoodenWildMine" : "WoodenWildMouse";
            case 13:
                return vehicle == "INTBOB" ? "Flyturn" : "Bobsleigh";
            case 15:
                return "LoopingRC";
            case 17:
                return "MineTrain";
            case 19:
                return (first && design->vehicle_number == kFirstHyperTrain) || vehicle == "ARRT2" ? "HyperCoaster" : "Corkscrew";
            case 44:
                return "VerticalDrop";
            case 51:
                return vehicle == "BMFL" ? "Floorless" : vehicle == "BMSU" ? "StandupTwister" : (first && design->vehicle_number == kFirstNonLoopingTwister) || vehicle == "BMRB" || vehicle == "GOLTR" ? "HyperTwist" : "Twister";
            case 52:
                return "WoodenRC";
            case 53:
                return "SideFriction";
            case 54:
                return "WildMouse";
            case 55:
                return "MultiDimensional";
            case 57:
                return "Flying";
            case 59:
                return "VirginiaReel";
            case 62:
                return first ? "Flying" : "LayDown";
            case 65:
                return "Reverser";
            case 66:
                return "Heartline";
            case 68:
                return "Giga";
            case 73:
                return vehicle == "VEKDV" ? "InvertedVerticalShuttle" : vehicle == "SLCFO" ? "InvertedShuttle" : "CompactInverted";
            case 74:
                return "WaterCoaster";
            case 75:
                return "AirPoweredRC";
            case 76:
                return "InvertedHairpin";
            case 86:
                return "InvertedImpulse";
            case 87:
                return "MiniCoaster";
            case 88:
                return "MineRide";
            case 90:
                return "LIMLaunched";
            default:
                return std::nullopt;
        }
    }

    bool old_design_file(const std::filesystem::path* file)
    {
        const std::string extension = file->extension().string();
        return strings::equals_ignoring_case(extension, ".td4") || strings::equals_ignoring_case(extension, ".td6");
    }

    save::model::DesignSummary old_design_summary(const save::OldDesign* design, std::string_view kind)
    {
        // Its ratings are left out: the earlier games rate on scales of their own.
        return { .ride_symbol = std::string(kind), .width = design->width, .length = design->length };
    }

} // namespace rct3::park::track
