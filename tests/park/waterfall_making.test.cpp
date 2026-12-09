// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/waterfall_making.hpp"

#include "core/types.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <doctest/doctest.h>
#include <vector>

using namespace rct3;
using namespace rct3::park;

namespace
{

    // Eight by four tiles of 4 units, all owned: a lake at height 10 over columns 0 and 1 of rows 0 to 2, and
    // one at height 2 over columns 4 and 5 of rows 0 to 3.
    save::model::TerrainGrid owned_grid()
    {
        save::model::TerrainGrid g;
        g.width = 8;
        g.height = 4;
        g.tile_size_x = 4;
        g.tile_size_z = 4;
        g.cells.resize(32);
        for (save::model::TerrainCell& c : g.cells)
            c.flags = static_cast<u8>(save::model::TileFlag::Owned);
        return g;
    }

    save::model::WaterBody lake(f32 level, i32 col0, i32 col1, i32 row0, i32 row1)
    {
        save::model::WaterBody b { .level = level };
        for (i32 r = row0; r <= row1; ++r)
            for (i32 c = col0; c <= col1; ++c)
                b.tris.push_back({ .col = static_cast<u8>(c), .row = static_cast<u8>(r) });
        return b;
    }

    const std::vector<save::model::WaterBody> kLakes { lake(10, 0, 1, 0, 2), lake(2, 4, 5, 0, 3) };

} // namespace

TEST_CASE("make_waterfall: pours over the higher lake's edge toward the lower one, between the edge's end tiles")
{
    const auto terrain_grid = owned_grid();
    const auto fall = make_waterfall(&terrain_grid, kLakes, 1, 0, { 4, 1 }, { 1, 1 }); // Picked in either order
    REQUIRE(fall);
    CHECK(fall->flow.x == 1.0f);
    CHECK(fall->flow.z == 0.0f);
    CHECK(fall->lip_left.x == 12.0f); // The far side of column 2, the spillway beyond the edge
    CHECK(fall->lip_left.y == 10.0f);
    CHECK(std::abs(fall->lip_right.z - fall->lip_left.z) == 4.0f); // Row 1, of the edge's rows 0 to 2
    CHECK(fall->lip_left.z + fall->lip_right.z == 12.0f);
    CHECK(fall->bottom.y == 2.0f);
    CHECK(fall->bottom.x == 18.0f); // The middle of column 4
}

TEST_CASE("make_waterfall: refuses one lake, too little drop, too far apart, a narrow edge and land not owned")
{
    const save::model::TerrainGrid grid = owned_grid();
    CHECK(make_waterfall(&grid, kLakes, 0, 0, { }, { }).error() == kWaterfallSameWater);
    std::vector<save::model::WaterBody> level = kLakes;
    level[1].level = 2.5f;
    CHECK(make_waterfall(&grid, level, 0, 1, { }, { }).error() == kWaterfallTooLittleDrop);
    const std::vector<save::model::WaterBody> far { kLakes[0], lake(2, 7, 7, 3, 3) }; // Off to the side, not straight out
    CHECK(make_waterfall(&grid, far, 0, 1, { 1, 1 }, { 7, 3 }).error() == kWaterfallTooFarApart);
    const std::vector<save::model::WaterBody> narrow { lake(10, 0, 1, 1, 1), kLakes[1] }; // One row of edge
    CHECK(make_waterfall(&grid, narrow, 0, 1, { 1, 1 }, { 4, 1 }).error() == kWaterfallEdgeTooNarrow);
    save::model::TerrainGrid sold = grid;
    sold.at(3, 1).flags = 0;
    sold.at(3, 0).flags = 0;
    sold.at(3, 2).flags = 0;
    CHECK(make_waterfall(&sold, kLakes, 0, 1, { 1, 1 }, { 4, 1 }).error() == kWaterfallNotOwned);
}

TEST_CASE("waterfall_at: finds the fall over the ground picked, and none beside it")
{
    const auto terrain_grid = owned_grid();
    const auto fall = make_waterfall(&terrain_grid, kLakes, 0, 1, { 1, 1 }, { 4, 1 });
    REQUIRE(fall);
    const std::vector<save::model::Waterfall> falls { *fall };
    CHECK(waterfall_at(falls, 12.0f, 6.0f) == 0u);
    CHECK_FALSE(waterfall_at(falls, 12.0f, 30.0f));
    CHECK_FALSE(waterfall_at(falls, -10.0f, 6.0f));
}

TEST_CASE("make_waterfall: keeps the ground of the spillway, cut_spillway cuts it and restore_spillway puts it back")
{
    // A bank at 12 from column 2 on, the higher lake's floor at 8.
    save::model::TerrainGrid grid = owned_grid();
    for (i32 r = 0; r < grid.height; ++r)
        for (i32 c = 0; c < grid.width; ++c)
            grid.at(c, r).corners.fill(c < 2 ? 8.0f : c < 4 ? 12.0f : 0.0f);
    const auto fall = make_waterfall(&grid, kLakes, 0, 1, { 1, 1 }, { 4, 1 });
    REQUIRE(fall);
    CHECK(fall->carved.size() == 9); // Columns 1 to 3 of rows 0 to 2
    save::model::TerrainGrid cut = grid;
    cut_spillway(&cut, &*fall);
    constexpr f32 kFloor = 10 - kSpillwayDepth;
    constexpr f32 kRim = 10 + kSpillwayRim;
    CHECK(cut.at(1, 1).corners == std::array { 8.0f, kFloor, 8.0f, kFloor });     // The old edge sinks
    CHECK(cut.at(2, 1).corners == std::array { kFloor, kRim, kFloor, kRim });     // The spillway
    CHECK(cut.at(3, 1).corners == std::array { kFloor, kFloor, kFloor, kFloor }); // On the way down
    CHECK(cut.at(2, 0).corners == std::array { 12.0f, 12.0f, kFloor, kRim });     // An end tile slopes up to its bank
    CHECK(cut.at(1, 2).corners == std::array { 8.0f, kFloor, 8.0f, 8.0f });
    CHECK(cut.at(3, 0).corners == grid.at(3, 0).corners); // No water falls beside the middle
    CHECK(cut.at(2, 3).corners == grid.at(2, 3).corners); // Beside the edge
    CHECK(cut.at(0, 1).corners == grid.at(0, 1).corners);
    restore_spillway(&cut, &*fall);
    for (usize i = 0; i < grid.cells.size(); ++i)
        CHECK(cut.cells[i].corners == grid.cells[i].corners);
}

TEST_CASE("make_waterfall: cuts nothing when the lower lake lies against the edge")
{
    const std::vector<save::model::WaterBody> close { lake(10, 0, 1, 0, 2), lake(2, 2, 3, 0, 3) };
    const auto terrain_grid = owned_grid();
    const auto fall = make_waterfall(&terrain_grid, close, 0, 1, { 1, 1 }, { 2, 1 });
    REQUIRE(fall);
    CHECK(fall->carved.empty());
    CHECK(fall->lip_left.x == 8.0f);
}

TEST_CASE("make_waterfall: an edge of two tiles pours over its middle, between two sloped banks")
{
    save::model::TerrainGrid grid = owned_grid();
    for (i32 r = 0; r < grid.height; ++r)
        for (i32 c = 0; c < grid.width; ++c)
            grid.at(c, r).corners.fill(c < 2 ? 8.0f : c < 4 ? 12.0f : 0.0f);
    const std::vector<save::model::WaterBody> lakes { lake(10, 0, 1, 0, 1), kLakes[1] };
    const auto fall = make_waterfall(&grid, lakes, 0, 1, { 1, 0 }, { 4, 1 });
    REQUIRE(fall);
    CHECK(std::abs(fall->lip_right.z - fall->lip_left.z) == 4.0f); // One tile wide
    CHECK(fall->lip_left.z + fall->lip_right.z == 8.0f);           // Over the line between rows 0 and 1
    CHECK(fall->flow.x == 1.0f);
    cut_spillway(&grid, &*fall);
    constexpr f32 kFloor = 10 - kSpillwayDepth;
    constexpr f32 kRim = 10 + kSpillwayRim;
    CHECK(grid.at(2, 0).corners == std::array { 12.0f, 12.0f, kFloor, kRim });
    CHECK(grid.at(2, 1).corners == std::array { kFloor, kRim, 12.0f, 12.0f });
    CHECK(grid.at(3, 0).corners == std::array { 12.0f, 12.0f, kFloor, kFloor }); // On the way down
}

TEST_CASE("make_waterfall: the edge is the one the lower lake was picked in front of")
{
    // The higher lake over columns and rows 0 to 2; the lower one round its east and south.
    save::model::WaterBody round = lake(2, 4, 5, 0, 3);
    for (i32 c = 0; c < 4; ++c)
        round.tris.push_back({ .col = static_cast<u8>(c), .row = 3 });
    const std::vector<save::model::WaterBody> lakes { lake(10, 0, 2, 0, 2), round };
    const save::model::TerrainGrid grid = owned_grid();
    const auto east = make_waterfall(&grid, lakes, 0, 1, { 1, 1 }, { 5, 1 });
    REQUIRE(east);
    CHECK(east->flow.x == 1.0f);
    const auto south = make_waterfall(&grid, lakes, 0, 1, { 1, 1 }, { 1, 3 });
    REQUIRE(south);
    CHECK(south->flow.z == 1.0f);
    // Off the corner, in front of neither: the east edge, whose side of the corner's halving line it lies on.
    const auto corner = make_waterfall(&grid, lakes, 0, 1, { 1, 1 }, { 5, 3 });
    REQUIRE(corner);
    CHECK(corner->flow.x == 1.0f);
    // No run faces a pick inside the higher lake itself.
    CHECK(make_waterfall(&grid, lakes, 0, 1, { 1, 1 }, { 1, 1 }).error() == kWaterfallLandUnsuitable);
}
