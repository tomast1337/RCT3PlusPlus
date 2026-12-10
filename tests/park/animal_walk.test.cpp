// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/animal_walk.hpp"

#include "core/types.hpp"
#include "park/enclosures.hpp"

#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::park;

namespace
{

    /// A flat park of `width` by 3 tiles the park owns, its middle row an enclosure.
    struct Pen
    {
        save::model::TerrainGrid grid;
        save::model::EnclosureMap map;
        path::SolidTiles solids;
        path::SolidTiles safari;
        std::vector<save::model::PathTile> paths;
        std::vector<save::model::WaterBody> water;

        explicit Pen(i32 width)
        {
            grid.width = width;
            grid.height = 3;
            grid.tile_size_x = 4;
            grid.tile_size_z = 4;
            grid.cells.resize(static_cast<usize>(width * 3));
            for (save::model::TerrainCell& c : grid.cells)
                c.flags = static_cast<u8>(save::model::TileFlag::Owned);
            const auto text = std::string("Wood");
            (void)enclose(&map, &grid, { 0, 1 }, { width - 1, 1 }, &text, [](save::model::Tile) { return true; });
        }

        bool walkable(i32 col, i32 row)
        {
            std::vector<bool> out;
            animal_walkable(&out, &map, &grid, &solids, &safari, paths, water);
            return out.at(static_cast<usize>(row * map.cols + col));
        }

        void stand(path::SolidTiles* in, i32 col, f32 low, f32 high)
        {
            in->tiles[1u << 16 | static_cast<u32>(col)].push_back({ .low = low, .high = high });
        }
    };

} // namespace

TEST_CASE("animal walk: open flat ground in an enclosure is walkable, ground outside never")
{
    Pen pen(4);
    CHECK(pen.walkable(1, 1));
    CHECK_FALSE(pen.walkable(1, 0));
}

TEST_CASE("animal walk: steep, unowned, flooded or queued tiles are not")
{
    Pen pen(4);
    SUBCASE("corners 2 m apart")
    {
        pen.grid.at(1, 1).corners = { 0, 2, 0, 0 };
        CHECK_FALSE(pen.walkable(1, 1));
        pen.grid.at(1, 1).corners = { 0, 1, 0, 0 };
        CHECK(pen.walkable(1, 1));
    }
    SUBCASE("land the park does not own")
    {
        pen.grid.at(1, 1).flags = 0;
        CHECK_FALSE(pen.walkable(1, 1));
    }
    SUBCASE("under a lake")
    {
        pen.water.push_back({ .level = 1, .tris = { { .col = 1, .row = 1, .triangle = 0, .mask = 7 } } });
        CHECK_FALSE(pen.walkable(1, 1));
    }
    SUBCASE("a queue over it")
    {
        pen.paths.push_back({ .kind = save::model::PathKind::Queue, .col = 1, .row = 1 });
        CHECK_FALSE(pen.walkable(1, 1));
    }
}

TEST_CASE("animal walk: what stands on a tile blocks it; low safari track does not")
{
    Pen pen(4);
    pen.stand(&pen.solids, 1, 3, 4); // Raised track of another ride, under the headroom
    CHECK_FALSE(pen.walkable(1, 1));
    pen.stand(&pen.solids, 2, 10, 11); // Far overhead
    CHECK(pen.walkable(2, 1));
    pen.stand(&pen.safari, 3, 0, 1.5f);
    CHECK(pen.walkable(3, 1));
    pen.stand(&pen.safari, 0, 3, 4);
    CHECK_FALSE(pen.walkable(0, 1));
}
