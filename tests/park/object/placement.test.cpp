// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/object/placement.hpp"

#include "core/types.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::park;
using namespace rct3::park::object;

namespace
{
    save::model::TerrainGrid slope()
    {
        // Two by two tiles from (0, 0), rising one unit per tile along X.
        save::model::TerrainGrid g;
        g.width = 2;
        g.height = 2;
        g.tile_size_x = 4;
        g.tile_size_z = 4;
        for (i32 row = 0; row < 2; ++row)
        {
            for (i32 col = 0; col < 2; ++col)
            {
                save::model::TerrainCell cell;
                const auto c = static_cast<f32>(col);
                cell.corners = { c, c + 1, c, c + 1 };
                g.cells.push_back(cell);
            }
        }
        return g;
    }

    save::model::PlacedObject at(i32 col, i32 row, i32 turns, std::optional<i32> height = 3)
    {
        save::model::PlacedObject o;
        o.id = 1;
        o.owner_ref = 1;
        o.col = col;
        o.row = row;
        o.rotation = turns;
        o.base_height = height;
        return o;
    }

    glm::vec3 place(const glm::mat4* m, glm::vec3 p)
    {
        return glm::vec3(*m * glm::vec4(p, 1.0f));
    }
} // namespace

TEST_CASE("quarter turns go round clockwise from -X")
{
    CHECK(turned_x(ModelTurn { 0 }) == glm::vec2(-1, 0));
    CHECK(turned_x(ModelTurn { 1 }) == glm::vec2(0, 1));
    CHECK(turned_x(ModelTurn { 2 }) == glm::vec2(1, 0));
    CHECK(turned_x(ModelTurn { 3 }) == glm::vec2(0, -1));
    CHECK(turned_x(ModelTurn::from(4)) == turned_x(ModelTurn { 0 }));
    CHECK(turned_x(ModelTurn::from(-1)) == turned_x(ModelTurn { 3 }));
}

TEST_CASE("a tile item stands on the middle of its tile, on the ground")
{
    const save::model::TerrainGrid g = slope();
    const auto placed_object = at(1, 0, 0);
    const glm::mat4 m = object_transform(&placed_object, Positioning::Tile, &g);
    const glm::vec3 p = place(&m, { 0, 0, 0 });
    CHECK(p.x == doctest::Approx(6));
    CHECK(p.z == doctest::Approx(2));
    CHECK(p.y == doctest::Approx(1.5f)); // Ground height there, not the stored 3
    // Unturned, the model's +X points along -X; up stays up.
    const glm::vec3 q = place(&m, { 1, 1, 0 });
    CHECK(q.x == doctest::Approx(5));
    CHECK(q.y == doctest::Approx(2.5f));
}

TEST_CASE("a larger item covers the tiles from its own onwards, its model round their middle")
{
    const save::model::TerrainGrid g = slope();
    // Three tiles along its X, two along its Z: across the park unturned, along it a quarter turn on.
    const auto placed_object = at(1, 0, 0);
    CHECK(footprint_middle(&placed_object, { 3, 2 }) == glm::vec2(2.5f, 1));
    const auto placed_object_2 = at(1, 0, 1);
    CHECK(footprint_middle(&placed_object_2, { 3, 2 }) == glm::vec2(2, 1.5f));
    const auto placed_object_3 = at(1, 0, 2);
    CHECK(footprint_middle(&placed_object_3, { 3, 2 }) == glm::vec2(2.5f, 1));
    const auto placed_object_4 = at(1, 0, 1);
    const auto mat4 = object_transform(&placed_object_4, Positioning::Tile, &g, { 3, 2 });
    const glm::vec3 p = place(&mat4, { });
    CHECK(p.x == doctest::Approx(8));
    CHECK(p.z == doctest::Approx(6));
}

TEST_CASE("an item raised above the ground or pinned keeps its stored height")
{
    const save::model::TerrainGrid g = slope();
    save::model::PlacedObject raised = at(0, 0, 0);
    raised.height_offset = 2;
    const auto mat4 = object_transform(&raised, Positioning::Tile, &g);
    CHECK(place(&mat4, { }).y == doctest::Approx(3));
    save::model::PlacedObject pinned = at(0, 0, 0);
    pinned.force_absolute_height = true;
    const auto mat4_2 = object_transform(&pinned, Positioning::Tile, &g);
    CHECK(place(&mat4_2, { }).y == doctest::Approx(3));
}

TEST_CASE("turns keep a model's shape")
{
    const save::model::TerrainGrid g = slope();
    for (i32 turns = 0; turns < 4; ++turns)
    {
        const auto placed_object = at(0, 1, turns);
        const glm::mat4 m = object_transform(&placed_object, Positioning::Tile, &g);
        CHECK(glm::determinant(glm::mat3(m)) == doctest::Approx(1));
        const glm::vec3 x = place(&m, { 1, 0, 0 }) - place(&m, { 0, 0, 0 });
        CHECK(glm::vec2(x.x, x.z) == turned_x(ModelTurn { turns }));
    }
}

TEST_CASE("an edge item goes to the edge its turn faces")
{
    const save::model::TerrainGrid g = slope();
    const auto placed_object = at(0, 1, 0);
    const auto mat4 = object_transform(&placed_object, Positioning::Edge, &g);
    const glm::vec3 west = place(&mat4, { });
    CHECK(west.x == doctest::Approx(0));
    CHECK(west.z == doctest::Approx(6));
    const auto placed_object_2 = at(0, 1, 1);
    const auto mat4_2 = object_transform(&placed_object_2, Positioning::Edge, &g);
    const glm::vec3 south = place(&mat4_2, { });
    CHECK(south.x == doctest::Approx(2));
    CHECK(south.z == doctest::Approx(8));
}

TEST_CASE("a corner item's origin goes to the edge its turn faces, as an edge item's does")
{
    const save::model::TerrainGrid g = slope();
    const auto placed_object = at(0, 1, 0);
    const auto mat4 = object_transform(&placed_object, Positioning::Corner, &g);
    const glm::vec3 west = place(&mat4, { });
    CHECK(west.x == doctest::Approx(0));
    CHECK(west.z == doctest::Approx(6));
}

TEST_CASE("an edge item snaps to the tile edge nearest the pointer")
{
    CHECK(snapped_turn(Positioning::Edge, { 0.1f, 0.5f }) == ModelTurn { 0 });
    CHECK(snapped_turn(Positioning::Edge, { 0.5f, 0.9f }) == ModelTurn { 1 });
    CHECK(snapped_turn(Positioning::Edge, { 0.9f, 0.5f }) == ModelTurn { 2 });
    CHECK(snapped_turn(Positioning::Half, { 0.5f, 0.1f }) == ModelTurn { 3 });
    // The turn faces the edge the pointer is nearest.
    for (const glm::vec2 at : { glm::vec2 { 0.2f, 0.4f }, glm::vec2 { 0.3f, 0.8f }, glm::vec2 { 0.7f, 0.6f }, glm::vec2 { 0.6f, 0.15f } })
    {
        const std::array gaps { at.x, 1 - at.y, 1 - at.x, at.y }; // To each edge, in turn order
        CHECK(snapped_turn(Positioning::Edge, at)->value == std::ranges::min_element(gaps) - gaps.begin());
    }
}

TEST_CASE("an item against a side takes the side nearest the pointer of those it suits")
{
    const auto every = [](Side) { return true; };
    CHECK(nearest_side({ 0.5f, 0.9f }, every) == Side::kNextRow);
    CHECK(nearest_side({ 0.9f, 0.5f }, every) == Side::kNextCol);
    CHECK(nearest_side({ 0.5f, 0.1f }, every) == Side::kRowBefore);
    CHECK(nearest_side({ 0.1f, 0.5f }, every) == Side::kColBefore);
    // Only the sides that suit: the nearer of them.
    CHECK(nearest_side({ 0.9f, 0.6f }, [](Side side) { return !side.on_columns(); }) == Side::kNextRow);
    CHECK(nearest_side({ 0.9f, 0.4f }, [](Side side) { return !side.on_columns(); }) == Side::kRowBefore);
    CHECK(!nearest_side({ 0.5f, 0.5f }, [](Side) { return false; }));
}

TEST_CASE("a corner item turns to the pointer's quarter and other items keep the player's turns")
{
    CHECK(snapped_turn(Positioning::Corner, { 0.2f, 0.7f }) == ModelTurn { 0 });
    CHECK(snapped_turn(Positioning::Corner, { 0.7f, 0.7f }) == ModelTurn { 1 });
    CHECK(snapped_turn(Positioning::Corner, { 0.7f, 0.2f }) == ModelTurn { 2 });
    CHECK(snapped_turn(Positioning::Corner, { 0.2f, 0.2f }) == ModelTurn { 3 });
    CHECK(!snapped_turn(Positioning::Tile, { 0.2f, 0.2f }));
    CHECK(!snapped_turn(Positioning::Quarter, { 0.2f, 0.2f }));
}

TEST_CASE("a quarter-tile item goes to its quarter")
{
    const save::model::TerrainGrid g = slope();
    save::model::PlacedObject o = at(0, 0, 0);
    o.quadrant = 3;
    const auto mat4 = object_transform(&o, Positioning::Quarter, &g);
    const glm::vec3 p = place(&mat4, { });
    CHECK(p.x == doctest::Approx(3));
    CHECK(p.z == doctest::Approx(3));
}

TEST_CASE("a half-tile item goes to the half it faces")
{
    const save::model::TerrainGrid g = slope();
    const auto placed_object = at(0, 0, 0);
    const auto mat4 = object_transform(&placed_object, Positioning::Half, &g);
    const glm::vec3 west = place(&mat4, { });
    CHECK(west.x == doctest::Approx(1));
    CHECK(west.z == doctest::Approx(2));
    const auto placed_object_2 = at(0, 0, 2);
    const auto mat4_2 = object_transform(&placed_object_2, Positioning::Half, &g);
    const glm::vec3 east = place(&mat4_2, { });
    CHECK(east.x == doctest::Approx(3));
    CHECK(east.z == doctest::Approx(2));
}

TEST_CASE("an item is on the park's land when every tile it covers is owned")
{
    save::model::TerrainGrid g = slope();
    const auto own = [&](i32 col, i32 row, save::model::TileFlag f) { g.cells[static_cast<usize>(row * g.width + col)].flags = static_cast<u8>(f); };
    own(0, 0, save::model::TileFlag::Owned);
    own(1, 0, save::model::TileFlag::Owned);
    const auto placed_object = at(0, 0, 0);
    CHECK(on_owned_land(&placed_object, { 1, 1 }, &g));
    const auto placed_object_2 = at(0, 0, 0);
    CHECK(on_owned_land(&placed_object_2, { 2, 1 }, &g));
    // Turned a quarter, the same item lies along the rows, onto land not owned.
    const auto placed_object_3 = at(0, 0, 1);
    CHECK_FALSE(on_owned_land(&placed_object_3, { 2, 1 }, &g));
    // Off the map.
    const auto placed_object_4 = at(1, 1, 0);
    CHECK_FALSE(on_owned_land(&placed_object_4, { 2, 2 }, &g));

    // Land bought only to build over takes things above the ground but not on it.
    g.cells[2].flags = static_cast<u8>(save::model::TileFlag::Owned) | static_cast<u8>(save::model::TileFlag::RightsOnly);
    save::model::PlacedObject raised = at(0, 1, 0);
    CHECK_FALSE(on_owned_land(&raised, { 1, 1 }, &g));
    raised.height_offset = 4;
    CHECK(on_owned_land(&raised, { 1, 1 }, &g));
}

TEST_CASE("an item that does not stand at the ground's height keeps its stored height on the ground")
{
    const save::model::TerrainGrid g = slope();
    const save::model::PlacedObject wall = at(1, 0, 0);
    CHECK(on_ground(&wall));
    const auto mat4 = object_transform(&wall, Positioning::Tile, &g, { 1, 1 }, false);
    CHECK(place(&mat4, { }).y == doctest::Approx(3));
}
