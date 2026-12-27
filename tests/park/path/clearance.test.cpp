// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/path/clearance.hpp"

#include "core/types.hpp"
#include "park/item_category.hpp"
#include "park/object/placement.hpp"
#include "park/path/drag.hpp"
#include "park/path/route.hpp"

#include <algorithm>
#include <cstdint>
#include <doctest/doctest.h>
#include <utility>

using namespace rct3;
using namespace rct3::park;
using namespace rct3::park::path;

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

    /// One item of `category` standing on tile (2, 1), filling levels 0 to 3 of its one square, so up to 4.
    std::pair<std::vector<save::model::PlacedObject>, object::ObjectModels> one_item(ItemCategory category)
    {
        object::ObjectModel model;
        model.category = std::to_underlying(category);
        model.ground_height = false;
        model.solid = { std::array<i32, 2> { 0, 4 } };
        model.levels = { { 100, { }, { } } };
        save::model::PlacedObject o;
        o.id = 1;
        o.symbol = "Thing";
        o.col = 2;
        o.row = 1;
        o.base_height = 0;
        object::ObjectModels models;
        models.emplace(object::model_key(&o), model);
        return { { o }, models };
    }
} // namespace

TEST_CASE("a stall blocks paths through it but not over it; a bench never does")
{
    const save::model::TerrainGrid g = owned_grid(5, 3);
    const auto [objects, models] = one_item(ItemCategory::Stall);
    const SolidTiles solids = solid_tiles(objects, &models, &g);
    CHECK(blocked(&solids, { 2, 1 }, 0, 0));
    CHECK(blocked(&solids, { 2, 1 }, 3, 3));
    CHECK_FALSE(blocked(&solids, { 2, 1 }, 4, 4)); // On its top
    CHECK_FALSE(blocked(&solids, { 1, 1 }, 0, 0));

    FootpathBuilder b;
    start_at(&b, { 2, 1 });
    CHECK(lay_problem(&b, &g, { }, solids) == LayProblem::Blocked);
    CHECK(lay_problem(&b, &g, { }) == LayProblem::None);
    CHECK(plan_drag(std::vector<save::model::Tile> { { 1, 1 }, { 2, 1 }, { 3, 1 } }, &g, { }, solids).refused == 1);

    const auto [bench, bench_models] = one_item(ItemCategory::Bench);
    CHECK(solid_tiles(bench, &bench_models, &g).tiles.empty());
    // Nor does a lamp, of the lights' category, for standing against a path's side.
    auto [lamp, lamp_models] = one_item(ItemCategory::Stall);
    lamp_models.begin()->second.positioning = std::to_underlying(object::Positioning::PathSide);
    CHECK(solid_tiles(lamp, &lamp_models, &g).tiles.empty());
}

TEST_CASE("track keeps paths and scenery out of its riders' room, over it or under it for hanging cars, but not other track")
{
    const save::model::TerrainGrid g = owned_grid(5, 3);
    auto [objects, models] = one_item(ItemCategory::TrackPiece);
    SolidTiles solids = solid_tiles(objects, &models, &g);
    CHECK(blocked(&solids, { 2, 1 }, 4 + kRiderRoom - 0.25f, 4 + kRiderRoom - 0.25f)); // Over the old limit, under the new
    CHECK_FALSE(blocked(&solids, { 2, 1 }, 4 + kRiderRoom, 4 + kRiderRoom));
    CHECK_FALSE(blocked(&solids, { 2, 1 }, -kPathHeadroom, -kPathHeadroom)); // Under it, as before

    auto [prop, prop_models] = one_item(ItemCategory::SmallScenery);
    const auto prop_solids = solid_tiles(prop, &prop_models, &g);
    prop[0].base_height = 4; // On its top, in the riders' room
    CHECK(clash(&prop_solids, &solids, { }, &g) == Clash::Solid);
    auto [above, above_models] = one_item(ItemCategory::TrackPiece);
    above[0].base_height = 4;
    const auto above_solids = solid_tiles(above, &above_models, &g);
    CHECK(clash(&above_solids, &solids, { }, &g) == Clash::None);

    support::SupportFootprint f;
    f.points.emplace_back().hanging = true;
    models.begin()->second.supports = f;
    solids = solid_tiles(objects, &models, &g);
    CHECK_FALSE(blocked(&solids, { 2, 1 }, 4, 4)); // Nothing rides over it
    CHECK(blocked(&solids, { 2, 1 }, -kPathHeadroom, -kPathHeadroom));
    CHECK_FALSE(blocked(&solids, { 2, 1 }, -kPathHeadroom - kRiderRoom, -kPathHeadroom - kRiderRoom));
}

TEST_CASE("a route goes round a stall in its way")
{
    const save::model::TerrainGrid g = owned_grid(5, 3);
    const auto [objects, models] = one_item(ItemCategory::Stall);
    const SolidTiles solids = solid_tiles(objects, &models, &g);
    FootpathBuilder b;
    start_at(&b, { 0, 1 });
    b.heading = Side::kNextCol;
    const auto route = find_route(&b, { 4, 1 }, &g, { }, rct3::units::Money { 1000 }, std::nullopt, solids);
    REQUIRE(route);
    CHECK(route->back().piece.spot == save::model::Tile { 4, 1 });
    CHECK(std::ranges::none_of(*route, [](const RouteStep& s) { return s.piece.spot == save::model::Tile { 2, 1 } && s.piece.end < 4; }));
}

TEST_CASE("items in different quarters or along different edges of a tile take different room of it")
{
    const save::model::TerrainGrid g = owned_grid(5, 3);
    auto [objects, models] = one_item(ItemCategory::Stall);
    models.begin()->second.positioning = std::to_underlying(object::Positioning::Quarter);
    objects.push_back(objects[0]);
    objects[1].quadrant = 3;
    const SolidTiles solids = solid_tiles(objects, &models, &g);
    const auto& spans = solids.tiles.at(1 << 16 | 2);
    REQUIRE(spans.size() == 2);
    CHECK(spans[0].room == quarter_room(0));
    CHECK((spans[0].room & spans[1].room) == 0);
    CHECK(blocked(&solids, { 2, 1 }, 0, 0)); // A path still needs the whole tile

    CHECK((edge_room(ModelTurn { 0 }) & edge_room(ModelTurn { 1 })) == 0);
    CHECK((half_room(ModelTurn { 0 }) & half_room(ModelTurn { 2 })) == 0); // Turned apart, two halves share a tile
    CHECK((half_room(ModelTurn { 1 }) & half_room(ModelTurn { 3 })) == 0);
    CHECK(half_room(ModelTurn { 0 }) == (quarter_room(0) | quarter_room(2))); // Quarters on the -X side
    CHECK((edge_room(ModelTurn { 2 }) & kWholeTile) == 0);
}

TEST_CASE("an item clashes with one in the same room of a tile, not with one beside or on top of it")
{
    const save::model::TerrainGrid g = owned_grid(5, 3);
    const auto [objects, models] = one_item(ItemCategory::TrackPiece);
    const SolidTiles standing = solid_tiles(objects, &models, &g);
    CHECK(clash(&standing, &standing, { }, &g) == Clash::Solid);

    auto [beside, beside_models] = one_item(ItemCategory::TrackPiece);
    beside[0].col = 3;
    const auto beside_solids = solid_tiles(beside, &beside_models, &g);
    CHECK(clash(&beside_solids, &standing, { }, &g) == Clash::None);

    auto [above, above_models] = one_item(ItemCategory::TrackPiece);
    above[0].base_height = 4;
    const auto above_solids = solid_tiles(above, &above_models, &g);
    CHECK(clash(&above_solids, &standing, { }, &g) == Clash::None);
}

TEST_CASE("pieces of track filling other thirds of a tile pass each other, turned as they stand")
{
    const save::model::TerrainGrid g = owned_grid(5, 3);
    const auto piece = [&](u32 cells, i32 rotation) {
        auto [objects, models] = one_item(ItemCategory::TrackPiece);
        support::SupportFootprint f;
        f.x_squares = 1;
        f.z_squares = 1;
        f.track = true;
        f.squares = { support::SupportSquare { .low = 0, .high = 4, .cells = cells } };
        models.begin()->second.supports = f;
        objects[0].rotation = rotation;
        return solid_tiles(objects, &models, &g);
    };
    const SolidTiles corner = piece(0b011'000'000, 0); // Two thirds along one side
    const u32 round = 0b111'011'001;                   // Takes the same two, unless turned half round
    const SolidTiles half_turned = piece(round, 2);
    CHECK(clash(&half_turned, &corner, { }, &g) == Clash::None);
    const SolidTiles unturned = piece(round, 0);
    CHECK(clash(&unturned, &corner, { }, &g) == Clash::Solid);
}

TEST_CASE("a group of items is refused whole by its first item in the way, and placed whole when none is")
{
    const save::model::TerrainGrid g = owned_grid(6, 3);
    const auto [standing, models] = one_item(ItemCategory::Stall); // On tile (2, 1)
    const SolidTiles solids = solid_tiles(standing, &models, &g);
    std::vector<save::model::PlacedObject> group(3, standing.front());
    for (usize i = 0; i < group.size(); ++i)
        group[i].col = static_cast<i32>(i);
    const auto refused = first_refused(group, &models, &solids, { }, &g);
    REQUIRE(refused.has_value());
    CHECK(refused->item == 2);
    CHECK_FALSE(refused->unowned);
    group[2].col = 4;
    CHECK_FALSE(first_refused(group, &models, &solids, { }, &g).has_value());
    group[2].base_height = 4; // On the stall's top
    group[2].col = 2;
    CHECK_FALSE(first_refused(group, &models, &solids, { }, &g).has_value());
}

TEST_CASE("a group of items is refused whole by one off land the park owns; bought rights do for one above the ground")
{
    save::model::TerrainGrid g = owned_grid(6, 3);
    const auto [one, models] = one_item(ItemCategory::Stall);
    std::vector<save::model::PlacedObject> group(2, one.front());
    group[0].col = 0;
    group[1].col = 4;
    g.at(4, 1).flags = 0;
    const SolidTiles solid_tiles;
    const auto refused = first_refused(group, &models, &solid_tiles, { }, &g);
    REQUIRE(refused.has_value());
    CHECK(refused->item == 1);
    CHECK(refused->unowned);
    group[1].col = 9; // Off the map
    CHECK(first_refused(group, &models, &solid_tiles, { }, &g)->unowned);
    group[1].col = 4;
    g.at(4, 1).flags = static_cast<u8>(save::model::TileFlag::Owned) | static_cast<u8>(save::model::TileFlag::RightsOnly);
    CHECK(first_refused(group, &models, &solid_tiles, { }, &g).has_value()); // On the ground
    group[1].base_height = 2;
    group[1].force_absolute_height = true;
    CHECK_FALSE(first_refused(group, &models, &solid_tiles, { }, &g).has_value());
}

TEST_CASE("fences, enclosure fences included, never stand in anything's way")
{
    CHECK_FALSE(blocks_paths(std::to_underlying(ItemCategory::Fence)));
    CHECK_FALSE(blocks_paths(std::to_underlying(ItemCategory::EnclosureFence)));
    CHECK_FALSE(blocks_paths(std::to_underlying(ItemCategory::EnclosureView)));
    CHECK(blocks_paths(std::to_underlying(ItemCategory::Stall)));
}

TEST_CASE("an enclosure keeps paths off its ground and raised ones low over it")
{
    save::model::TerrainGrid g = owned_grid(5, 3);
    g.cells[static_cast<usize>(1 * 5 + 2)].corners = { 0, 1, 1, 0 }; // A slope, its highest corner at 1
    save::model::EnclosureMap pen { .cols = 5, .rows = 3, .tiles = std::vector<std::optional<i32>>(15), .fences = { "Wood" }, .wear = { } };
    pen.tiles[static_cast<usize>(1 * 5 + 2)] = 0;
    SolidTiles solids;
    add_enclosures(&solids, &pen, &g);
    CHECK(blocked(&solids, { 2, 1 }, 0, 1));                                   // On its ground
    CHECK(blocked(&solids, { 2, 1 }, kEnclosureHeadroom, kEnclosureHeadroom)); // Raised, but not past its fences
    CHECK_FALSE(blocked(&solids, { 2, 1 }, kEnclosureHeadroom + 1, kEnclosureHeadroom + 1));
    CHECK_FALSE(blocked(&solids, { 1, 1 }, 0, 0)); // Outside it

    FootpathBuilder b;
    start_at(&b, { 2, 1 });
    CHECK(lay_problem(&b, &g, { }, solids) == LayProblem::Blocked);
    CHECK(plan_drag(std::vector<save::model::Tile> { { 1, 1 }, { 2, 1 }, { 3, 1 } }, &g, { }, solids).refused == 1);
}

TEST_CASE("solid tiles come in row then column order, whatever order the map keeps them in")
{
    SolidTiles solids;
    for (const u32 key : { 3u << 16 | 1u, 0u << 16 | 7u, 3u << 16 | 0u, 1u << 16 | 2u, 0u << 16 | 2u })
        solids.tiles[key] = { };
    const auto ordered = solids.in_order();
    REQUIRE(ordered.size() == 5);
    CHECK(std::ranges::is_sorted(ordered, { }, [](const auto* entry) { return entry->first; }));
    CHECK(ordered.front()->first == (0u << 16 | 2u));
    CHECK(ordered.back()->first == (3u << 16 | 1u));
}
