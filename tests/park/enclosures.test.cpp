// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/enclosures.hpp"

#include "core/types.hpp"

#include <algorithm>
#include <cstdint>
#include <doctest/doctest.h>
#include <format>
#include <map>
#include <vector>

using namespace rct3;
using namespace rct3::park;

namespace
{

    save::model::TerrainGrid flat(i32 width, i32 height)
    {
        save::model::TerrainGrid g;
        g.width = width;
        g.height = height;
        g.tile_size_x = 4;
        g.tile_size_z = 4;
        g.cells.resize(static_cast<usize>(width * height));
        return g;
    }

    bool any(save::model::Tile)
    {
        return true;
    }

    /// How many pieces of each kind `fence` has, by the end of their names.
    std::map<std::string, i32> kinds(const BoundaryFence* fence, std::string_view kind_of)
    {
        std::map<std::string, i32> out;
        for (const save::model::PlacedObject& o : fence->pieces)
            ++out[o.symbol.substr(kind_of.size())];
        return out;
    }

    FencePrice wood(std::string_view)
    {
        return { .build = units::Money { 500 }, .refund = units::Money { -400 } };
    }

} // namespace

TEST_CASE("enclosures: a fenced rectangle takes corner pieces at its corners and panels between")
{
    const save::model::TerrainGrid g = flat(6, 6);
    save::model::EnclosureMap map;
    const auto text = std::string("Wood");
    CHECK(enclose(&map, &g, { 1, 1 }, { 3, 4 }, &text, any) == 0);
    CHECK(map.cols == 6);
    CHECK(enclosure_size(&map, 0) == 12);
    const BoundaryFence fence = enclosure_fences(&map, &g, { }, 100);
    CHECK(fence.pieces.front().id == 101);
    CHECK(fence.pieces.front().overlay == "Enclosures/Fences/Wood/Wood_Stub");
    // Three by four: four corners, then 1 + 1 + 2 + 2 panels between.
    CHECK(kinds(&fence, "Wood") == std::map<std::string, i32> { { "Corner", 4 }, { "Edge", 6 } });
    CHECK(std::ranges::all_of(fence.pieces, [](const save::model::PlacedObject& o) { return o.fixture && o.col >= 1 && o.col <= 3 && o.row >= 1 && o.row <= 4; }));
    // Each corner piece is turned to a different corner.
    std::vector<i32> turns;
    for (const save::model::PlacedObject& o : fence.pieces)
        if (o.symbol == "WoodCorner")
            turns.push_back(o.rotation);
    std::ranges::sort(turns);
    CHECK(turns == std::vector<i32> { 0, 1, 2, 3 });
}

TEST_CASE("enclosures: one-tile pens, strips and L shapes take full, end, panel pairs and inner posts")
{
    const save::model::TerrainGrid g = flat(8, 8);
    SUBCASE("one tile")
    {
        save::model::EnclosureMap map;
        const auto text = std::string("Chain");
        (void)enclose(&map, &g, { 2, 2 }, { 2, 2 }, &text, any);
        const auto boundary_fence = enclosure_fences(&map, &g, { }, 0);
        CHECK(kinds(&boundary_fence, "Chain") == std::map<std::string, i32> { { "Full", 1 } });
    }
    SUBCASE("a strip one tile wide")
    {
        save::model::EnclosureMap map;
        const auto text_2 = std::string("Chain");
        (void)enclose(&map, &g, { 1, 2 }, { 4, 2 }, &text_2, any);
        const auto boundary_fence_2 = enclosure_fences(&map, &g, { }, 0);
        CHECK(kinds(&boundary_fence_2, "Chain") == std::map<std::string, i32> { { "End", 2 }, { "Edge", 4 } });
    }
    SUBCASE("an L")
    {
        save::model::EnclosureMap map;
        const auto text_3 = std::string("Chain");
        (void)enclose(&map, &g, { 0, 0 }, { 2, 2 }, &text_3, any);
        const auto text_4 = std::string("Chain");
        (void)enclose(&map, &g, { 3, 0 }, { 4, 0 }, &text_4, any);
        // The inside corner where the arm leaves the square gets a post.
        const auto boundary_fence_3 = enclosure_fences(&map, &g, { }, 0);
        CHECK(kinds(&boundary_fence_3, "Chain").at("CornerI") == 1);
    }
}

TEST_CASE("enclosures: a drag takes only free tiles the test allows")
{
    const save::model::TerrainGrid g = flat(6, 6);
    save::model::EnclosureMap map;
    const auto text = std::string("Electric");
    (void)enclose(&map, &g, { 0, 0 }, { 1, 1 }, &text, any);
    const auto no_middle = [](save::model::Tile t) { return !(t.col == 3 && t.row == 1); };
    const auto text_2 = std::string("Wood");
    CHECK(enclose(&map, &g, { 1, 0 }, { 4, 2 }, &text_2, no_middle) == 1);
    CHECK(map.at(1, 1) == 0); // Still the electric one's
    CHECK_FALSE(map.at(3, 1));
    CHECK(enclosure_size(&map, 0) == 4);
    CHECK(enclosure_size(&map, 1) == 9);
    const auto text_3 = std::string("Wood");
    CHECK_FALSE(enclose(&map, &g, { 5, 5 }, { 5, 5 }, &text_3, [](save::model::Tile) { return false; }));
    CHECK(map.fences == std::vector<std::string> { "Electric", "Wood", "" });
}

TEST_CASE("enclosures: touching areas join only when they have the same fence")
{
    const save::model::TerrainGrid g = flat(6, 6);
    save::model::EnclosureMap map;
    const auto text = std::string("Wood");
    (void)enclose(&map, &g, { 0, 0 }, { 1, 1 }, &text, any);
    const auto text_2 = std::string("Wood");
    CHECK(enclose(&map, &g, { 2, 0 }, { 3, 1 }, &text_2, any) == 0);
    CHECK(enclosure_size(&map, 0) == 8);
    const auto text_3 = std::string("Chain");
    CHECK(enclose(&map, &g, { 4, 0 }, { 4, 1 }, &text_3, any) == 1);
    CHECK(map.fences == std::vector<std::string> { "Wood", "Chain" });
    // A fence each along the side they share: 12 lengths round the wood one, 6 round the chain one.
    const save::model::EnclosureMap enclosure_map;
    CHECK(fence_cost(&enclosure_map, &map, [](std::string_view) { return FencePrice { .build = units::Money { 1 } }; }).value == 18);
    // Corner to corner is apart.
    const auto text_4 = std::string("Chain");
    CHECK(enclose(&map, &g, { 5, 2 }, { 5, 2 }, &text_4, any) == 2);
}

TEST_CASE("enclosures: cutting an enclosure in two makes two; the larger part keeps its place")
{
    const save::model::TerrainGrid g = flat(8, 4);
    save::model::EnclosureMap map;
    const auto text = std::string("Chain");
    (void)enclose(&map, &g, { 0, 0 }, { 0, 0 }, &text, any);
    const auto text_2 = std::string("Wood");
    (void)enclose(&map, &g, { 0, 2 }, { 7, 3 }, &text_2, any);
    REQUIRE(map.at(0, 2) == 1);
    unenclose(&map, { 2, 0 }, { 2, 3 }, any);
    CHECK(map.at(3, 2) == 1); // Five columns wide
    CHECK(map.at(0, 2) == 2); // Two wide, a new place
    CHECK(map.fences[2] == "Wood");
    unenclose(&map, { 0, 0 }, { 0, 0 }, any);
    const auto text_3 = std::string("Electric");
    CHECK(map.fences[0].empty()); // Ended, its place free again
    CHECK(enclose(&map, &g, { 7, 0 }, { 7, 0 }, &text_3, any) == 0);
}

TEST_CASE("enclosures: tiles the test refuses stay in their enclosure")
{
    const save::model::TerrainGrid g = flat(5, 5);
    save::model::EnclosureMap map;
    const auto text = std::string("Wood");
    (void)enclose(&map, &g, { 0, 0 }, { 2, 2 }, &text, any);
    unenclose(&map, { 0, 0 }, { 2, 2 }, [](save::model::Tile t) { return t.col != 1 || t.row != 1; });
    CHECK(map.at(1, 1) == 0);
    CHECK(enclosure_size(&map, 0) == 1);
}

TEST_CASE("enclosures: fence put up is paid for, fence taken down paid back")
{
    const save::model::TerrainGrid g = flat(6, 6);
    save::model::EnclosureMap none;
    save::model::EnclosureMap map;
    const auto text = std::string("Wood");
    (void)enclose(&map, &g, { 0, 0 }, { 1, 1 }, &text, any);
    CHECK(fence_cost(&none, &map, wood).value == 8 * 500);
    // Joining: four lengths more, the two lengths between come down.
    save::model::EnclosureMap bigger = map;
    const auto text_2 = std::string("Wood");
    (void)enclose(&bigger, &g, { 2, 0 }, { 2, 1 }, &text_2, any);
    CHECK(fence_cost(&map, &bigger, wood).value == 4 * 500 - 2 * 400);
    // Taking out a corner tile: its two lengths come down, two go up round the gap.
    save::model::EnclosureMap smaller = map;
    unenclose(&smaller, { 0, 0 }, { 0, 0 }, any);
    CHECK(fence_cost(&map, &smaller, wood).value == 2 * 500 - 2 * 400);
}

TEST_CASE("enclosures: an animal house fits only wholly inside one enclosure")
{
    const save::model::TerrainGrid g = flat(8, 8);
    save::model::EnclosureMap map;
    const auto text = std::string("Wood");
    (void)enclose(&map, &g, { 0, 0 }, { 3, 3 }, &text, any);
    const auto text_2 = std::string("Chain");
    (void)enclose(&map, &g, { 5, 0 }, { 7, 3 }, &text_2, any);
    CHECK(enclosure_under(&map, { 1, 1 }, { 3, 3 }) == 0);
    CHECK_FALSE(enclosure_under(&map, { 2, 2 }, { 3, 3 })); // Over the edge
    CHECK(enclosure_under(&map, { 5, 1 }, { 3, 2 }) == 1);
    CHECK_FALSE(enclosure_under(&map, { 3, 0 }, { 3, 1 })); // Across the gap into the other
    CHECK_FALSE(enclosure_under(&map, { 0, 5 }, { 1, 1 }));
}

TEST_CASE("enclosures: pieces round more than one side lean with both sides of their corner")
{
    save::model::TerrainGrid g = flat(3, 3);
    g.at(1, 1).corners = { 0, 2, 0, 2 }; // Rising along x
    save::model::PlacedObject corner;
    corner.symbol = "WoodCorner";
    corner.col = 1;
    corner.row = 1;
    for (corner.rotation = 0; corner.rotation < 4; ++corner.rotation)
        CHECK(fence_piece_lean(&g, &corner) == glm::vec2(0.5f, 0.0f));
}

TEST_CASE("enclosures: a fence's panels look as worn as their tile; its end pieces never do")
{
    const save::model::TerrainGrid g = flat(5, 3);
    save::model::EnclosureMap map;
    const auto text = std::string("Chain");
    REQUIRE(enclose(&map, &g, { 1, 1 }, { 3, 1 }, &text, any) == 0);
    map.wear = std::vector<save::model::FenceWear>(map.tiles.size());
    map.wear[static_cast<usize>(1 * 5 + 1)] = save::model::FenceWear::Damaged; // Under an end piece
    map.wear[static_cast<usize>(1 * 5 + 2)] = save::model::FenceWear::Broken;
    for (const save::model::PlacedObject& piece : enclosure_fences(&map, &g, { }, 0).pieces)
        CHECK(piece_wear(&map, &piece) == (piece.col == 2 ? save::model::FenceWear::Broken : save::model::FenceWear::Sound));
}

TEST_CASE("enclosures: a piece over a step in the ground takes its taller look")
{
    save::model::TerrainGrid g = flat(5, 3);
    save::model::EnclosureMap map;
    const auto text = std::string("Chain");
    REQUIRE(enclose(&map, &g, { 1, 1 }, { 3, 1 }, &text, any) == 0);
    // The pieces stepped, by the tile each stands on and its kind.
    const auto stepped = [&] {
        const BoundaryFence fence = enclosure_fences(&map, &g, { }, 0);
        std::vector<std::string> out;
        for (const save::model::PlacedObject& o : fence.pieces)
            if (fence.stepped.contains(o.id))
                out.push_back(std::format("{} {}", o.col, o.symbol));
        return out;
    };
    CHECK(stepped().empty());
    SUBCASE("ground across a panel raised past the step")
    {
        g.at(2, 0).corners[2] = 0.2f; // Touches the middle tile's corner 0
        CHECK(stepped() == std::vector<std::string> { "2 ChainEdge" });
    }
    SUBCASE("raised less than the step")
    {
        g.at(2, 0).corners[2] = 0.05f;
        CHECK(stepped().empty());
    }
    SUBCASE("an end piece stepped by the tile across its corner")
    {
        g.at(0, 0).corners[3] = 0.5f; // Only the tile diagonal to (1, 1) moves
        CHECK(stepped() == std::vector<std::string> { "1 ChainEnd" });
    }
}

TEST_CASE("enclosures: an inside corner's post over a step is left out")
{
    save::model::TerrainGrid g = flat(8, 8);
    save::model::EnclosureMap map;
    const auto text = std::string("Chain");
    (void)enclose(&map, &g, { 0, 0 }, { 2, 2 }, &text, any);
    const auto text_2 = std::string("Chain");
    (void)enclose(&map, &g, { 3, 0 }, { 4, 0 }, &text_2, any);
    const auto boundary_fence = enclosure_fences(&map, &g, { }, 0);
    REQUIRE(kinds(&boundary_fence, "Chain").at("CornerI") == 1);
    g.at(3, 1).corners[0] = -1; // The tile across the inside corner, outside the enclosure
    const auto boundary_fence_2 = enclosure_fences(&map, &g, { }, 0);
    CHECK_FALSE(kinds(&boundary_fence_2, "Chain").contains("CornerI"));
}

TEST_CASE("enclosures: a safari track crossing the fence near the ground takes a gate there")
{
    const save::model::TerrainGrid g = flat(6, 6);
    save::model::EnclosureMap map;
    const auto text = std::string("Chain");
    REQUIRE(enclose(&map, &g, { 1, 1 }, { 3, 3 }, &text, any) == 0);
    const auto through_at = [](f32 height) {
        std::vector<glm::vec3> points;
        for (f32 x = 2; x <= 22; x += 1)
            points.push_back({ x, height, 10 });
        return points;
    };
    const auto boundary_fence = enclosure_fences(&map, &g, { }, 0);
    const std::map<std::string, i32> plain = kinds(&boundary_fence, "Chain");
    SUBCASE("low across the pen: a gate where it goes in and where it comes out, in place of panels")
    {
        std::vector<u8> crossed;
        mark_crossings(&crossed, &map, &g, through_at(0.5f));
        const auto boundary_fence_2 = enclosure_fences(&map, &g, crossed, 0);
        const std::map<std::string, i32> gated = kinds(&boundary_fence_2, "Chain");
        CHECK(gated.at("Gate") == 2);
        CHECK(gated.at("Edge") == plain.at("Edge") - 2);
    }
    SUBCASE("high over it: no gate")
    {
        std::vector<u8> crossed;
        mark_crossings(&crossed, &map, &g, through_at(5));
        const auto boundary_fence_3 = enclosure_fences(&map, &g, crossed, 0);
        CHECK_FALSE(kinds(&boundary_fence_3, "Chain").contains("Gate"));
    }
}
