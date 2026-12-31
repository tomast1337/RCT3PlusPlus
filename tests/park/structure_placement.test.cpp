// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/structure_placement.hpp"

#include "core/types.hpp"
#include "park/item_category.hpp"

#include <algorithm>
#include <cstdint>
#include <doctest/doctest.h>
#include <utility>

using namespace rct3;
using namespace rct3::park;

namespace
{
    save::model::TerrainGrid owned_grid(i32 width, i32 height)
    {
        save::model::TerrainGrid g;
        g.width = width;
        g.height = height;
        g.tile_size_x = 4;
        g.tile_size_z = 4;
        g.cells.resize(static_cast<usize>(width * height));
        for (save::model::TerrainCell& c : g.cells)
            c.flags = static_cast<u8>(save::model::TileFlag::Owned);
        return g;
    }

    save::model::PlacedObject item(const char* symbol, i32 col, i32 row, i32 height)
    {
        save::model::PlacedObject o;
        o.symbol = symbol;
        o.overlay = "Scenery/Invented";
        o.col = col;
        o.row = row;
        o.base_height = height;
        o.force_absolute_height = true;
        return o;
    }

    /// Models for the invented items: a solid tree, a bench, and a wall two tiles long.
    object::ObjectModels models()
    {
        object::ObjectModels m;
        object::ObjectModel tree;
        tree.category = std::to_underlying(ItemCategory::Tree);
        tree.ground_height = false;
        tree.solid = { std::array<i32, 2> { 0, 4 } };
        tree.levels = { { 100, { }, { } } };
        const auto placed_object = item("tree", 0, 0, 0);
        m.emplace(object::model_key(&placed_object), tree);
        object::ObjectModel bench;
        bench.category = std::to_underlying(ItemCategory::Bench);
        const auto bench_item = item("bench", 0, 0, 0);
        m.emplace(object::model_key(&bench_item), bench);
        object::ObjectModel wall;
        wall.category = std::to_underlying(ItemCategory::Wall);
        wall.squares = { 2, 1 };
        const auto wall_item = item("wall", 0, 0, 0);
        m.emplace(object::model_key(&wall_item), wall);
        return m;
    }
} // namespace

TEST_CASE("a structure turns about its middle tile, and four turns bring every tile back")
{
    const save::model::Structure s { .cols = 3, .rows = 2, .tiles = std::vector<u8>(6, 1) };
    for (const ModelTurn turn : { ModelTurn { 0 }, ModelTurn { 1 }, ModelTurn { 2 }, ModelTurn { 3 } })
        CHECK(structure_tile(&s, { 10, 10 }, turn, 1, 1) == save::model::Tile { 10, 10 });
    CHECK(structure_tile(&s, { 10, 10 }, ModelTurn { 0 }, 0, 0) == save::model::Tile { 9, 9 });
    // A quarter turn lays its columns along the park's rows, the first column last.
    CHECK(structure_tile(&s, { 10, 10 }, ModelTurn { 1 }, 0, 0) == save::model::Tile { 9, 11 });
    CHECK(structure_tile(&s, { 10, 10 }, ModelTurn { 1 }, 2, 0) == save::model::Tile { 9, 9 });
    CHECK(structure_tile(&s, { 10, 10 }, ModelTurn { 2 }, 0, 0) == save::model::Tile { 11, 11 });
}

TEST_CASE("picking takes the scenery on the marked tiles, its box round them, its heights from the lowest")
{
    const save::model::TerrainGrid g = owned_grid(8, 8);
    const object::ObjectModels m = models();
    std::vector<save::model::PlacedObject> objects { item("tree", 2, 2, 5), item("bench", 2, 2, 5), item("tree", 3, 3, 7), item("tree", 6, 6, 0) };
    objects[0].rotation = 2;
    objects[0].quadrant = 3;
    objects[0].colours = { 1, 2, 3 };
    const std::vector<save::model::Tile> marked { { 2, 2 }, { 3, 3 } };
    for (usize i = 0; i < objects.size(); ++i)
        objects[i].id = objects[i].owner_ref = 10 + i;
    std::vector<u64> ids;
    const save::model::Structure s = pick_structure(marked, objects, &m, &g, &ids);
    CHECK(ids == std::vector<u64> { 10, 12 });
    CHECK(s.cols == 2);
    CHECK(s.rows == 2);
    CHECK(s.tiles == std::vector<u8> { 1, 0, 0, 1 });
    REQUIRE(s.pieces.size() == 2); // The bench stays with the path it would stand on
    CHECK(s.pieces[0].height == 0);
    CHECK(s.pieces[0].rotation == 2);
    CHECK(s.pieces[0].quadrant == 3);
    CHECK(s.pieces[0].colours == std::array<i32, 3> { 1, 2, 3 });
    CHECK(s.pieces[1].col == 1);
    CHECK(s.pieces[1].row == 1);
    CHECK(s.pieces[1].height == 2);
    CHECK(pick_structure({ }, objects, &m, &g).tiles.empty());
}

TEST_CASE("built turned, each item keeps its tiles, quarter and facing in the box, above the ground given")
{
    const object::ObjectModels m = models();
    const save::model::Structure s {
        .cols = 2,
        .rows = 1,
        .tiles = { 1, 1 },
        .pieces = { { .symbol = "wall", .overlay = "Scenery/Invented", .col = 0, .row = 0, .height = 0, .rotation = 0 }, { .symbol = "tree", .overlay = "Scenery/Invented", .col = 1, .row = 0, .height = 3, .rotation = 1, .quadrant = 1 } },
    };
    const std::vector<save::model::PlacedObject> placed = structure_objects(&s, { 5, 5 }, ModelTurn { 1 }, 10, &m);
    REQUIRE(placed.size() == 2);
    // The wall, two tiles along the box, now runs along the park's rows over the box's turned tiles.
    const save::model::Tile first = structure_tile(&s, { 5, 5 }, ModelTurn { 1 }, 0, 0);
    const save::model::Tile second = structure_tile(&s, { 5, 5 }, ModelTurn { 1 }, 1, 0);
    CHECK(placed[0].col == std::min(first.col, second.col));
    CHECK(placed[0].row == std::min(first.row, second.row));
    CHECK(first.col == second.col);
    CHECK(placed[0].rotation == 1);
    CHECK(placed[0].base_height == 10);
    CHECK(placed[1].col == second.col);
    CHECK(placed[1].row == second.row);
    CHECK(placed[1].rotation == 2);
    CHECK(placed[1].base_height == 13);
    CHECK(placed[1].quadrant == 0); // The +X quarter of the tile turns to its -Z quarter
    // Turned all the way round, the same items come back.
    const auto again = structure_objects(&s, { 5, 5 }, ModelTurn::from(4), 10, &m);
    const auto plain = structure_objects(&s, { 5, 5 }, ModelTurn { 0 }, 10, &m);
    for (usize i = 0; i < plain.size(); ++i)
    {
        CHECK(again[i].col == plain[i].col);
        CHECK(again[i].row == plain[i].row);
        CHECK(again[i].quadrant == plain[i].quadrant);
    }
}

TEST_CASE("a structure fits on the park's own land, clear of solid items and paths")
{
    save::model::TerrainGrid g = owned_grid(8, 8);
    const object::ObjectModels m = models();
    const save::model::Structure s { .cols = 1, .rows = 1, .tiles = { 1 }, .pieces = { { .symbol = "tree", .overlay = "Scenery/Invented" } } };
    const auto at = [&](save::model::Tile t) { return structure_objects(&s, t, ModelTurn { 0 }, 0, &m); };
    const path::SolidTiles no_solid;
    CHECK(structure_problem(&s, { 3, 3 }, { }, at({ 3, 3 }), &m, &no_solid, { }, &g) == StructureProblem::None);
    CHECK(structure_problem(&s, { 9, 3 }, { }, at({ 9, 3 }), &m, &no_solid, { }, &g) == StructureProblem::NotOwned);
    g.cells[3 * 8 + 4].flags = 0;
    CHECK(structure_problem(&s, { 4, 3 }, { }, at({ 4, 3 }), &m, &no_solid, { }, &g) == StructureProblem::NotOwned);
    const std::vector<save::model::PlacedObject> standing { item("tree", 3, 3, 0) };
    const auto solids = path::solid_tiles(standing, &m, &g);
    CHECK(structure_problem(&s, { 3, 3 }, { }, at({ 3, 3 }), &m, &solids, { }, &g) == StructureProblem::Blocked);
    CHECK(structure_problem(&s, { 3, 3 }, { }, structure_objects(&s, { 3, 3 }, ModelTurn { 0 }, 8, &m), &m, &solids, { }, &g) == StructureProblem::None);
}
