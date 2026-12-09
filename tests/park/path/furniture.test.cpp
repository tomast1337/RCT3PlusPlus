// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/path/furniture.hpp"

#include "core/types.hpp"

#include <cstdint>
#include <doctest/doctest.h>
#include <vector>

using namespace rct3;
using namespace rct3::park;
using namespace rct3::park::path;

namespace
{
    save::model::TerrainGrid flat_grid(i32 width, i32 height)
    {
        save::model::TerrainGrid g;
        g.width = width;
        g.height = height;
        g.tile_size_x = 4;
        g.tile_size_z = 4;
        g.cells.resize(static_cast<usize>(width * height));
        return g;
    }

    save::model::PathTile ground(i32 col, i32 row)
    {
        save::model::PathTile p;
        p.kind = save::model::PathKind::Ground;
        p.col = static_cast<u8>(col);
        p.row = static_cast<u8>(row);
        return p;
    }

    /// A queue on the ground at `col`, `row`, its line running along the columns.
    save::model::PathTile queue(i32 col, i32 row)
    {
        save::model::PathTile p = ground(col, row);
        p.kind = save::model::PathKind::Queue;
        p.queue = save::model::PathQueueInfo { .start_direction = 0, .end_direction = 1 };
        p.elevation = save::model::PathElevation { };
        p.elevation->slope = save::model::kSlopeOnGround;
        return p;
    }

    /// The world point at column and row with fractions, `y` high.
    glm::vec3 at(f32 col, f32 row, f32 y = 0)
    {
        return { col * 4, y, row * 4 };
    }

    /// A path along row 1 from column 1 to 3.
    const std::vector<save::model::PathTile> kLine { ground(1, 1), ground(2, 1), ground(3, 1) };
} // namespace

TEST_CASE("a bench goes against the free side of a path nearest the pointer")
{
    const save::model::TerrainGrid grid = flat_grid(8, 8);
    // Nearest the joined side towards column 3, it takes the nearer of the free sides.
    const auto spot = furniture_spot(kLine, &grid, at(2.9f, 1.6f), object::Positioning::PathSide, ModelTurn { 0 });
    REQUIRE(spot);
    CHECK(spot->tile == save::model::Tile { 2, 1 });
    CHECK(object::faced_side(spot->turn) == Side { 0 }); // Towards higher rows
    CHECK_FALSE(spot->raised);
    const auto other = furniture_spot(kLine, &grid, at(2.5f, 1.1f), object::Positioning::PathSide, ModelTurn { 0 });
    REQUIRE(other);
    CHECK(object::faced_side(other->turn) == Side { 2 });
    // At the line's end the end itself is free.
    CHECK(object::faced_side(furniture_spot(kLine, &grid, at(3.95f, 1.5f), object::Positioning::PathSide, ModelTurn { 0 })->turn) == Side { 1 });
}

TEST_CASE("a sign where paths join takes a joined side, and the middle keeps the player's turn")
{
    const save::model::TerrainGrid grid = flat_grid(8, 8);
    CHECK(object::faced_side(furniture_spot(kLine, &grid, at(2.9f, 1.6f), object::Positioning::PathSideJoin, ModelTurn { 0 })->turn) == Side { 1 });
    CHECK(object::faced_side(furniture_spot(kLine, &grid, at(2.1f, 1.6f), object::Positioning::PathSideJoin, ModelTurn { 0 })->turn) == Side { 3 });
    CHECK(furniture_spot(kLine, &grid, at(2.9f, 1.6f), object::Positioning::PathCentre, ModelTurn { 3 })->turn == ModelTurn { 3 });
}

TEST_CASE("off the paths nothing goes, in a plaza only an edge tile's free side, on a deck its height")
{
    const save::model::TerrainGrid grid = flat_grid(8, 8);
    CHECK_FALSE(furniture_spot(kLine, &grid, at(5.5f, 5.5f), object::Positioning::PathSide, ModelTurn { 0 }));
    CHECK_FALSE(furniture_spot(kLine, &grid, at(-1, 1.5f), object::Positioning::PathSide, ModelTurn { 0 }));

    std::vector<save::model::PathTile> plaza;
    for (i32 col = 1; col <= 3; ++col)
        for (i32 row = 1; row <= 3; ++row)
            plaza.push_back(ground(col, row));
    // Every side of the middle tile is joined: refused. An edge tile keeps its outer side.
    CHECK(furniture_spot(plaza, &grid, at(2.9f, 2.5f), object::Positioning::PathSide, ModelTurn { 0 })->refused);
    const auto edge = furniture_spot(plaza, &grid, at(3.9f, 2.5f), object::Positioning::PathSide, ModelTurn { 0 });
    CHECK_FALSE(edge->refused);
    CHECK(object::faced_side(edge->turn) == Side { 1 });

    // A deck over the ground path on the same tile, taken when the pointer is up at it.
    std::vector<save::model::PathTile> stacked = kLine;
    save::model::PathTile deck = ground(2, 1);
    deck.kind = save::model::PathKind::Flying;
    deck.elevation = save::model::PathElevation { };
    deck.elevation->quantised_height = 6;
    stacked.push_back(deck);
    const auto up = furniture_spot(stacked, &grid, at(2.5f, 1.9f, 5.5f), object::Positioning::PathSide, ModelTurn { 0 });
    REQUIRE(up);
    CHECK(up->raised);
    CHECK(up->height == 6);
    CHECK_FALSE(furniture_spot(stacked, &grid, at(2.5f, 1.9f, 0.2f), object::Positioning::PathSide, ModelTurn { 0 })->raised);
}

TEST_CASE("one item stands against each side of a tile, and one in its middle")
{
    object::ObjectModels models;
    models["Style|Bench"].positioning = std::to_underlying(object::Positioning::PathSide);
    models["Style|Fountain"].positioning = std::to_underlying(object::Positioning::PathCentre);
    models["Style|Tree"].positioning = std::to_underlying(object::Positioning::Tile);
    const auto placed = [](std::string symbol, i32 rotation, i32 height = 0) {
        save::model::PlacedObject o;
        o.overlay = "Style";
        o.symbol = std::move(symbol);
        o.col = 2;
        o.row = 1;
        o.rotation = rotation;
        o.base_height = height;
        return o;
    };
    std::vector<save::model::PlacedObject> objects { placed("Bench", 1), placed("Fountain", 0), placed("Tree", 2) };
    const auto placed_object = placed("Bench", 1);
    CHECK(furniture_taken(objects, &models, &placed_object, object::Positioning::PathSide));
    const auto placed_object_2 = placed("Bench", 3);
    CHECK_FALSE(furniture_taken(objects, &models, &placed_object_2, object::Positioning::PathSide));
    // The tree is no path item, and the fountain takes only the middle.
    const auto placed_object_3 = placed("Bench", 2);
    CHECK_FALSE(furniture_taken(objects, &models, &placed_object_3, object::Positioning::PathSide));
    const auto placed_object_4 = placed("Fountain", 2);
    CHECK(furniture_taken(objects, &models, &placed_object_4, object::Positioning::PathCentre));
    // On a deck far above, the side is free; once taken away, free again.
    const auto placed_object_5 = placed("Bench", 1, 8);
    CHECK_FALSE(furniture_taken(objects, &models, &placed_object_5, object::Positioning::PathSide));
    objects[0].hidden = true;
    const auto placed_object_6 = placed("Bench", 1);
    CHECK_FALSE(furniture_taken(objects, &models, &placed_object_6, object::Positioning::PathSide));
}

TEST_CASE("on a sloped deck a level-only item keeps to the slope's ends, and nothing stands in its middle")
{
    const save::model::TerrainGrid grid = flat_grid(8, 8);
    // A lone deck rising along the columns.
    save::model::PathTile slope = ground(2, 1);
    slope.kind = save::model::PathKind::Flying;
    slope.direction = 1;
    slope.elevation = save::model::PathElevation { };
    slope.elevation->slope = 4;
    slope.elevation->quantised_height = 2;
    const std::vector<save::model::PathTile> paths { slope };
    const glm::vec3 long_side = at(2.5f, 1.9f, 2.5f);

    const auto bin = furniture_spot(paths, &grid, long_side, object::Positioning::PathSide, ModelTurn { 0 });
    REQUIRE(bin);
    CHECK_FALSE(bin->refused);
    CHECK(object::faced_side(bin->turn) == Side { 0 }); // The long side pointed at

    const auto bench = furniture_spot(paths, &grid, long_side, object::Positioning::PathSide, ModelTurn { 0 }, { .level_only = true });
    REQUIRE(bench);
    CHECK_FALSE(bench->refused);
    CHECK(object::faced_side(bench->turn).on_columns()); // An end, along the columns

    // A sign wants a joined side, and no path joins this slope's ends.
    CHECK(furniture_spot(paths, &grid, long_side, object::Positioning::PathSideJoin, ModelTurn { 0 }, { .level_only = true })->refused);
    CHECK(furniture_spot(paths, &grid, long_side, object::Positioning::PathCentre, ModelTurn { 0 })->refused);

    // Level, the same deck takes them all as before.
    std::vector<save::model::PathTile> level = paths;
    level[0].elevation->slope = 0;
    CHECK(object::faced_side(furniture_spot(level, &grid, long_side, object::Positioning::PathSide, ModelTurn { 0 }, { .level_only = true })->turn) == Side { 0 });
    CHECK_FALSE(furniture_spot(level, &grid, long_side, object::Positioning::PathCentre, ModelTurn { 0 })->refused);
}

TEST_CASE("an item's data may keep it off queues, or on queues only")
{
    const save::model::TerrainGrid grid = flat_grid(8, 8);
    const std::vector<save::model::PathTile> paths { queue(2, 1), ground(5, 1) };
    for (const object::Positioning positioning : { object::Positioning::PathSide, object::Positioning::PathCentre })
    {
        CHECK_FALSE(furniture_spot(paths, &grid, at(2.5f, 1.9f), positioning, ModelTurn { 0 })->refused);
        CHECK(furniture_spot(paths, &grid, at(2.5f, 1.9f), positioning, ModelTurn { 0 }, { .off_queues = true })->refused);
        CHECK_FALSE(furniture_spot(paths, &grid, at(2.5f, 1.9f), positioning, ModelTurn { 0 }, { .queues_only = true })->refused);
        CHECK(furniture_spot(paths, &grid, at(5.5f, 1.9f), positioning, ModelTurn { 0 }, { .queues_only = true })->refused);
        CHECK_FALSE(furniture_spot(paths, &grid, at(5.5f, 1.9f), positioning, ModelTurn { 0 }, { .off_queues = true })->refused);
    }
}

TEST_CASE("between a road and the next lane of a queue a bench finds no side")
{
    const save::model::TerrainGrid grid = flat_grid(8, 8);
    // A road along row 0, and two queue lanes along rows 1 and 2.
    std::vector<save::model::PathTile> paths;
    for (i32 col = 1; col <= 3; ++col)
        paths.insert(paths.end(), { ground(col, 0), queue(col, 1), queue(col, 2) });
    CHECK(furniture_spot(paths, &grid, at(2.5f, 1.9f), object::Positioning::PathSide, ModelTurn { 0 })->refused);
    const auto outer = furniture_spot(paths, &grid, at(2.5f, 2.1f), object::Positioning::PathSide, ModelTurn { 0 });
    CHECK_FALSE(outer->refused);
    CHECK(object::faced_side(outer->turn) == Side { 0 }); // Its outer side
}

TEST_CASE("an item's turn and the side its front faces convert both ways")
{
    CHECK(object::faced_side(ModelTurn { 0 }) == Side::kColBefore);
    CHECK(object::faced_side(ModelTurn { 1 }) == Side::kNextRow);
    for (const Side side : kSides)
        CHECK(object::faced_side(object::turn_facing(side)) == side);
}
