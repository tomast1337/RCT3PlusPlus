// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/track/old_designs.hpp"

#include "core/types.hpp"
#include "park/track/rules.hpp"
#include "save/old_design.hpp"

#include <doctest/doctest.h>
#include <filesystem>
#include <format>
#include <vector>

using namespace rct3;
using namespace rct3::park;
using namespace rct3::park::track;

namespace
{
    constexpr f32 kTile = 4;
    constexpr u8 kOldFlat = 0, kRightTurn = 51, kTowerBase = 66, kUp25 = 4;

    PieceShape piece(std::string name, glm::vec3 end, glm::vec3 end_direction)
    {
        PieceRecord r;
        r.name = name;
        r.item = std::format("{}Item", name);
        r.join_a = end_direction.x == 0 ? 3 : 0; // A tight curve pair, for the turning one
        PieceLine l;
        l.start = { kTile / 2, 0, 0 };
        l.end = end;
        l.end_direction = end_direction;
        return shape_piece(r, &l);
    }

    // A flat straight one tile long, and a tight right turn on one tile.
    PieceCatalogue flat_catalogue()
    {
        return PieceCatalogue { .pieces = { piece("Straight", { -kTile / 2, 0, 0 }, { -1, 0, 0 }), piece("Turn", { 0, 0, kTile / 2 }, { 0, 0, 1 }) } };
    }

    const save::model::TerrainGrid kGrid { .tile_size_x = kTile, .tile_size_z = kTile };
} // namespace

TEST_CASE("an old track is built from the ride's pieces of its shape, and closes where it started")
{
    const PieceCatalogue catalogue = flat_catalogue();
    const TrackRules rules;
    const std::vector<save::OldPiece> old { { .type = kOldFlat }, { .type = kRightTurn }, { .type = kRightTurn }, { .type = kOldFlat }, { .type = kRightTurn }, { .type = kRightTurn } };
    const ImportedTrack track = import_old_track(old, &catalogue, &rules, &kGrid);
    CHECK(track.matched == old.size());
    CHECK(track.missed.empty());
    REQUIRE(track.pieces.size() == old.size());
    CHECK(track.pieces[0].symbol == "Straight");
    CHECK(track.pieces[1].symbol == "Turn");
    CHECK(track.closed);

    SUBCASE("a track that does not come round is laid open")
    {
        const ImportedTrack open = import_old_track(std::span(old).first(3), &catalogue, &rules, &kGrid);
        CHECK(open.pieces.size() == 3);
        CHECK_FALSE(open.closed);
    }
}

TEST_CASE("an old piece with nothing like it stops the laying, and is told with every piece after it")
{
    const PieceCatalogue catalogue = flat_catalogue();
    const TrackRules rules;
    SUBCASE("a piece of a shape the ride lacks: the next are still matched")
    {
        const std::vector<save::OldPiece> old { { .type = kOldFlat }, { .type = kUp25 }, { .type = kOldFlat } };
        const ImportedTrack track = import_old_track(old, &catalogue, &rules, &kGrid);
        CHECK(track.pieces.size() == 1);
        REQUIRE(track.missed.size() == 2);
        CHECK(track.missed[0].index == 1);
        CHECK(track.missed[0].why == OldMiss::NoPiece);
        CHECK_FALSE(track.closed);
    }
    SUBCASE("a piece whose end is not known: nothing after it can be placed")
    {
        const std::vector<save::OldPiece> old { { .type = kOldFlat }, { .type = kTowerBase }, { .type = kOldFlat } };
        const ImportedTrack track = import_old_track(old, &catalogue, &rules, &kGrid);
        CHECK(track.pieces.size() == 1);
        REQUIRE(track.missed.size() == 2);
        CHECK(track.missed[0].why == OldMiss::NoShape);
        CHECK(track.missed[1].why == OldMiss::AfterUnknown);
    }
}

TEST_CASE("an old brake keeps the speed it was set to")
{
    PieceRecord brake;
    brake.name = "Brakes";
    brake.item = "BrakesItem";
    brake.role = kRoleBrakes;
    PieceLine line;
    line.start = { kTile / 2, 0, 0 };
    line.end = { -kTile / 2, 0, 0 };
    line.end_direction = { -1, 0, 0 };
    const PieceCatalogue catalogue { .pieces = { shape_piece(brake, &line) } };
    const TrackRules rules;
    constexpr u8 kBrakes = 99;
    const std::vector<save::OldPiece> old { { .type = kBrakes, .qualifier = 8 }, { .type = kBrakes, .qualifier = 0 } };
    const ImportedTrack track = import_old_track(old, &catalogue, &rules, &kGrid);
    REQUIRE(track.pieces.size() == 2);
    CHECK(track.pieces[0].brake_speed == 16); // 8 steps of 4.5 mph
    CHECK_FALSE(track.pieces[1].brake_speed);
}

TEST_CASE("old coasters are given the ride kind most like them")
{
    save::OldDesign design { .game = save::OldGame::Second, .ride_type = 51, .vehicle = "BMFL" };
    CHECK(old_ride_kind(&design) == "Floorless");
    design.vehicle = "";
    CHECK(old_ride_kind(&design) == "Twister");
    design.ride_type = 0;
    CHECK(old_ride_kind(&design) == "SpiralCoaster");
    design.game = save::OldGame::First;
    CHECK(old_ride_kind(&design) == "WoodenRC");
    design.ride_type = 19;
    design.vehicle_number = 79;
    CHECK(old_ride_kind(&design) == "HyperCoaster");
    design.ride_type = 20; // Not a coaster
    CHECK_FALSE(old_ride_kind(&design));
}

TEST_CASE("old design files are known by their extension, in any case")
{
    const std::filesystem::path names[] { "a.td6", "b.TD6", "c.Td4", "d.trk", "e.td6.bak" };
    CHECK(old_design_file(&names[0]));
    CHECK(old_design_file(&names[1]));
    CHECK(old_design_file(&names[2]));
    CHECK_FALSE(old_design_file(&names[3]));
    CHECK_FALSE(old_design_file(&names[4]));
}
