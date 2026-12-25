// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/path/route.hpp"

#include "core/types.hpp"

#include <algorithm>
#include <cstdint>
#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::park;
using namespace rct3::park::path;
using rct3::units::Money;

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

    save::model::TerrainCell& cell(save::model::TerrainGrid* g, i32 col, i32 row)
    {
        return g->cells[static_cast<usize>(row * g->width + col)];
    }

    /// A ridge across every row at column `col`, `height` high on its flat top.
    void ridge(save::model::TerrainGrid* g, i32 col, f32 height)
    {
        for (i32 row = 0; row < g->height; ++row)
            cell(g, col, row).corners = { height, height, height, height };
    }

    FootpathBuilder started_at(save::model::Tile spot, bool cut = false)
    {
        FootpathBuilder b;
        start_at(&b, spot);
        b.cut_into_ground = cut;
        return b;
    }

    bool joined(std::vector<RouteStep> route)
    {
        for (usize i = 1; i < route.size(); ++i)
        {
            const save::model::Tile a = route[i - 1].piece.spot;
            const save::model::Tile b = route[i].piece.spot;
            if (std::abs(a.col - b.col) + std::abs(a.row - b.row) != 1 || route[i - 1].piece.end != route[i].piece.start)
                return false;
        }
        return true;
    }

    /// No two pieces of `route` on one tile come within kPathHeadroom of each other.
    bool keeps_room(std::vector<RouteStep> route)
    {
        for (usize i = 0; i < route.size(); ++i)
        {
            for (usize j = i + 1; j < route.size(); ++j)
            {
                const NextPiece& a = route[i].piece;
                const NextPiece& b = route[j].piece;
                if (a.spot == b.spot && std::min(a.start, a.end) < std::max(b.start, b.end) + kPathHeadroom && std::min(b.start, b.end) < std::max(a.start, a.end) + kPathHeadroom)
                    return false;
            }
        }
        return true;
    }
} // namespace

TEST_CASE("a route over flat ground lies on the ground, short and with one turn")
{
    const save::model::TerrainGrid g = owned_grid(10, 10);
    const auto footpath_builder = started_at({ 1, 1 });
    const auto route = find_route(&footpath_builder, { 6, 4 }, &g, { }, Money { 1000 });
    REQUIRE(route);
    CHECK(route->size() == 9); // The start tile and eight more
    CHECK(route->front().piece.spot == save::model::Tile { 1, 1 });
    CHECK(route->back().piece.spot == save::model::Tile { 6, 4 });
    CHECK(joined(*route));
    CHECK(std::ranges::all_of(*route, [](const RouteStep& s) { return s.piece.ground; }));
    usize turns = 0;
    for (usize i = 2; i < route->size(); ++i)
        turns += (*route)[i].heading != (*route)[i - 1].heading;
    CHECK(turns == 1);
    const auto start = started_at({ 1, 1 });
    CHECK(route_price(*route, &start, &g, { }, Money { 1000 }) == Money { 9000 });
}

TEST_CASE("a route goes round land the park does not own")
{
    save::model::TerrainGrid g = owned_grid(8, 6);
    for (i32 row = 0; row < 5; ++row)
        cell(&g, 4, row).flags = 0;
    const auto footpath_builder = started_at({ 1, 0 });
    const auto route = find_route(&footpath_builder, { 7, 0 }, &g, { }, Money { 1000 });
    REQUIRE(route);
    CHECK(joined(*route));
    CHECK(std::ranges::any_of(*route, [](const RouteStep& s) { return s.piece.spot == save::model::Tile { 4, 5 }; }));
}

TEST_CASE("across a ridge a route climbs over it, or cuts through when cutting is on")
{
    save::model::TerrainGrid g = owned_grid(12, 3);
    ridge(&g, 5, 2);
    ridge(&g, 6, 2);

    const auto footpath_builder = started_at({ 1, 1 });
    const auto over = find_route(&footpath_builder, { 10, 1 }, &g, { }, Money { 1000 });
    REQUIRE(over);
    CHECK(joined(*over));
    CHECK(std::ranges::any_of(*over, [](const RouteStep& s) { return s.slope != PathSlope::Flat; }));
    CHECK(std::ranges::none_of(*over, [](const RouteStep& s) { return s.piece.cut; }));
    CHECK(over->back().piece.ground);

    const auto start = started_at({ 1, 1 }, true);
    const auto through = find_route(&start, { 10, 1 }, &g, { }, Money { 1000 });
    REQUIRE(through);
    CHECK(joined(*through));
    CHECK(std::ranges::any_of(*through, [](const RouteStep& s) { return s.piece.cut; }));
    const auto sloping = [](const std::vector<RouteStep>& route) { return std::ranges::count_if(route, [](const RouteStep& s) { return s.slope != PathSlope::Flat; }); };
    CHECK(sloping(*through) < sloping(*over));
}

TEST_CASE("under a mountain a route tunnels rather than climb over or cut a trench")
{
    save::model::TerrainGrid g = owned_grid(14, 3);
    for (i32 col = 4; col <= 9; ++col)
        ridge(&g, col, 12);
    for (const bool cut : { false, true })
    {
        const auto footpath_builder = started_at({ 1, 1 }, cut);
        const auto route = find_route(&footpath_builder, { 12, 1 }, &g, { }, Money { 1000 });
        REQUIRE(route);
        CHECK(joined(*route));
        CHECK(std::ranges::count_if(*route, [](const RouteStep& s) { return s.piece.tunnel; }) == 6);
        CHECK(std::ranges::none_of(*route, [](const RouteStep& s) { return s.piece.cut; }));
    }
}

TEST_CASE("a route to a raised path ends on it, not on the ground under it")
{
    const save::model::TerrainGrid g = owned_grid(10, 3);
    save::model::PathTile raised = ground_path({ 7, 1 }, "Old", 9);
    raised.kind = save::model::PathKind::Flying;
    raised.elevation = save::model::PathElevation { };
    raised.elevation->quantised_height = 4;
    const std::vector<save::model::PathTile> paths { raised };
    const auto footpath_builder = started_at({ 1, 1 });
    const auto route = find_route(&footpath_builder, { 7, 1 }, &g, paths, Money { 1000 }, 4);
    REQUIRE(route);
    CHECK(joined(*route));
    CHECK(route->back().piece.spot == save::model::Tile { 7, 1 });
    CHECK(route->back().piece.end == 4);
    CHECK_FALSE(route->back().piece.ground);
    CHECK(std::ranges::any_of(*route, [](const RouteStep& s) { return s.slope != PathSlope::Flat; }));
    // Without the height, the ground under it will do.
    const auto start = started_at({ 1, 1 });
    const auto ground = find_route(&start, { 7, 1 }, &g, paths, Money { 1000 });
    REQUIRE(ground);
    CHECK(ground->back().piece.end == 0);
}

TEST_CASE("a route goes on from the trail's end and walks over paths already there")
{
    const save::model::TerrainGrid g = owned_grid(8, 3);
    FootpathBuilder b = started_at({ 0, 1 });
    b.heading = Side::kNextCol;
    b.trail.push_back({ { 0, 1 }, 7, 0 });
    const std::vector<save::model::PathTile> paths { ground_path({ 0, 1 }, "Old", 7), ground_path({ 3, 1 }, "Old", 8) };
    const auto route = find_route(&b, { 5, 1 }, &g, paths, Money { 1000 });
    REQUIRE(route);
    CHECK(route->size() == 5);
    CHECK(route->front().piece.spot == save::model::Tile { 1, 1 });
    CHECK(route_price(*route, &b, &g, paths, Money { 1000 }) == Money { 4000 }); // The path at column 3 is walked over
    CHECK(find_route(&b, { 0, 1 }, &g, paths, Money { 1000 })->empty());
    const FootpathBuilder footpath_builder;
    CHECK_FALSE(find_route(&footpath_builder, { 5, 1 }, &g, paths, Money { 1000 }));
    CHECK_FALSE(find_route(&b, { 9, 1 }, &g, paths, Money { 1000 })); // Off the map
}

TEST_CASE("a route climbing round to a path over its own start keeps room over its own pieces")
{
    const save::model::TerrainGrid g = owned_grid(5, 3);
    for (const i32 height : { 1, 2, 3, 4 })
    {
        save::model::PathTile raised = ground_path({ 2, 1 }, "Old", 9);
        raised.kind = save::model::PathKind::Flying;
        raised.elevation = save::model::PathElevation { };
        raised.elevation->quantised_height = height;
        const std::vector<save::model::PathTile> paths { raised };
        const auto footpath_builder = started_at({ 1, 1 });
        const auto route = find_route(&footpath_builder, { 2, 1 }, &g, paths, Money { 1000 }, height);
        if (!route)
            continue;
        CHECK(joined(*route));
        CHECK(keeps_room(*route));
    }
}

TEST_CASE("a queue route bridging a path leaves room to walk under it")
{
    const save::model::TerrainGrid g = owned_grid(11, 3);
    std::vector<save::model::PathTile> paths;
    for (i32 row = 0; row < 3; ++row)
        paths.push_back(ground_path({ 5, row }, "Old", static_cast<u64>(row + 1)));
    FootpathBuilder queue = started_at({ 1, 1 });
    queue.queue = true;
    const auto route = find_route(&queue, { 9, 1 }, &g, paths, Money { 1000 });
    REQUIRE(route);
    CHECK(joined(*route));
    const auto over = std::ranges::find_if(*route, [](const RouteStep& s) { return s.piece.spot.col == 5; });
    REQUIRE(over != route->end());
    CHECK(std::min(over->piece.start, over->piece.end) >= 3); // Higher than one steep ramp climbs
}

TEST_CASE("a straight route steps along the line to its goal, where the default turns once")
{
    const save::model::TerrainGrid g = owned_grid(10, 10);
    const auto off_diagonal = [](const RouteStep& s) { return std::abs(s.piece.spot.col - s.piece.spot.row); };
    const auto footpath_builder = started_at({ 1, 1 });
    const auto straight = find_route(&footpath_builder, { 7, 7 }, &g, { }, Money { 1000 }, std::nullopt, std::nullopt, true);
    REQUIRE(straight);
    CHECK(joined(*straight));
    CHECK(straight->size() == 13);
    CHECK(straight->back().piece.spot == save::model::Tile { 7, 7 });
    CHECK(std::ranges::all_of(*straight, [&](const RouteStep& s) { return off_diagonal(s) <= 1; }));
    const auto start = started_at({ 1, 1 });
    const auto corner = find_route(&start, { 7, 7 }, &g, { }, Money { 1000 });
    REQUIRE(corner);
    CHECK(corner->size() == 13);
    CHECK(std::ranges::any_of(*corner, [&](const RouteStep& s) { return off_diagonal(s) >= 3; }));
}

TEST_CASE("across a dip a route bridges it level rather than ramp down into it")
{
    save::model::TerrainGrid g = owned_grid(12, 3);
    for (i32 col = 4; col <= 7; ++col)
        ridge(&g, col, -3);
    const auto footpath_builder = started_at({ 1, 1 });
    const auto route = find_route(&footpath_builder, { 10, 1 }, &g, { }, Money { 1000 });
    REQUIRE(route);
    CHECK(joined(*route));
    CHECK(route->size() == 10);
    CHECK(std::ranges::all_of(*route, [](const RouteStep& s) { return s.piece.start == 0 && s.piece.end == 0; }));
    CHECK(std::ranges::count_if(*route, [](const RouteStep& s) { return !s.piece.ground; }) == 4);
}

TEST_CASE("below height 0 a route is found as it is higher up")
{
    // Each case again with all the ground 10 units lower: the same tiles, ways and slopes, 10 units down.
    const auto same_lower = [](save::model::TerrainGrid g, save::model::Tile from, save::model::Tile goal) {
        const auto high_start = started_at(from);
        const auto high = find_route(&high_start, goal, &g, { }, Money { 1000 });
        for (save::model::TerrainCell& c : g.cells)
            for (f32& corner : c.corners)
                corner -= 10;
        const auto low_start = started_at(from);
        const auto low = find_route(&low_start, goal, &g, { }, Money { 1000 });
        REQUIRE(high);
        REQUIRE(low);
        REQUIRE(low->size() == high->size());
        for (usize i = 0; i < low->size(); ++i)
        {
            const RouteStep& a = (*high)[i];
            const RouteStep& b = (*low)[i];
            CHECK(a.piece.spot == b.piece.spot);
            CHECK(a.heading == b.heading);
            CHECK(a.slope == b.slope);
            CHECK(a.piece.start - 10 == b.piece.start);
            CHECK(a.piece.end - 10 == b.piece.end);
        }
    };
    same_lower(owned_grid(10, 10), { 1, 1 }, { 6, 4 });
    save::model::TerrainGrid ridged = owned_grid(12, 3);
    ridge(&ridged, 5, 2);
    ridge(&ridged, 6, 2);
    same_lower(ridged, { 1, 1 }, { 10, 1 });
    save::model::TerrainGrid mountain = owned_grid(14, 3);
    for (i32 col = 4; col <= 9; ++col)
        ridge(&mountain, col, 12);
    same_lower(mountain, { 1, 1 }, { 12, 1 });
}
