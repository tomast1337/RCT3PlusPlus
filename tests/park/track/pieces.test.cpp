// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/track/pieces.hpp"

#include "../../ovl/builder.hpp"
#include "../../ovl/record_file.hpp"
#include "core/types.hpp"
#include "ovl/spline.hpp"
#include "park/object/placement.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <doctest/doctest.h>
#include <filesystem>
#include <format>
#include <fstream>
#include <vector>

using namespace rct3;
using namespace rct3::park;
using namespace rct3::park::track;

namespace
{
    constexpr f32 kTile = 4;

    /// Ten by ten flat tiles from (0, 0).
    save::model::TerrainGrid flat()
    {
        save::model::TerrainGrid g;
        g.width = 10;
        g.height = 10;
        g.tile_size_x = kTile;
        g.tile_size_z = kTile;
        g.cells.resize(100);
        return g;
    }

    /// A level, unbanked line one tile long through the middle of its tile, along the model's -X.
    PieceLine straight_line()
    {
        PieceLine l;
        l.start = { kTile / 2, 0, 0 };
        l.end = { -kTile / 2, 0, 0 };
        return l;
    }

    PieceRecord record(std::string name, u32 flags = 0)
    {
        PieceRecord r;
        r.name = name;
        r.item = std::format("{}Item", name);
        r.flags = flags;
        return r;
    }

    /// A piece with the given ends and curve, as its line would measure.
    PieceShape shape(PieceEnd entry, PieceEnd exit, i32 curve = 0, PieceUse use = PieceUse::Plain)
    {
        PieceShape s;
        s.entry = entry;
        s.exit = exit;
        s.curve = curve;
        s.use = use;
        return s;
    }

    save::model::PlacedObject placed(i32 col, i32 row, i32 turns, i32 height)
    {
        save::model::PlacedObject o;
        o.col = col;
        o.row = row;
        o.rotation = turns;
        o.base_height = height;
        o.force_absolute_height = true;
        return o;
    }

    bool has(const std::vector<LaidPiece>& fit, usize index, bool reversed)
    {
        return std::ranges::contains(fit, LaidPiece { index, reversed });
    }
} // namespace

TEST_CASE("slopes are counted in steps from level, up positive")
{
    const glm::vec3 side { 0, 0, 1 };
    CHECK(measure_end({ -1, 0, 0 }, side).slope == 0);
    CHECK(measure_end({ -2, 1, 0 }, side).slope == 1);
    CHECK(measure_end({ -1, 2, 0 }, side).slope == 2);
    CHECK(measure_end({ 0, 1, 0 }, side).slope == 3);
    CHECK(measure_end({ -2, -1, 0 }, side).slope == -1);
    CHECK(measure_end({ 0, -1, 0 }, side).slope == -3);
}

TEST_CASE("banks lean left when the right rail is higher, upside down at four steps")
{
    const glm::vec3 forward { -1, 0, 0 };
    CHECK(measure_end(forward, { 0, 0, 1 }).bank == 0);
    CHECK(measure_end(forward, glm::normalize(glm::vec3 { 0, 1, 1 })).bank == 1);
    CHECK(measure_end(forward, { 0, 1, 0 }).bank == 2);
    CHECK(measure_end(forward, glm::normalize(glm::vec3 { 0, -1, 1 })).bank == -1);
    CHECK(measure_end(forward, { 0, 0, -1 }).bank == kUpsideDown);
    CHECK(bank_degrees(forward, glm::normalize(glm::vec3 { 0, 1, 1 })) == doctest::Approx(45));
}

TEST_CASE("headings count eighths of a turn from -X, turning right positive")
{
    const glm::vec3 side { 0, 0, 1 };
    CHECK(measure_end({ -1, 0, 0 }, side).heading == Heading8 { 0 });
    CHECK(measure_end({ -1, 0, 1 }, side).heading == Heading8 { 1 });
    CHECK(measure_end({ 0, 0, 1 }, side).heading == Heading8 { 2 });
    CHECK(measure_end({ 1, 0, 0 }, side).heading == Heading8 { 4 });
    CHECK(measure_end({ 0, 0, -1 }, side).heading == Heading8 { 6 });
    // Straight up, the way the rails' level line faces stands in for the direction.
    CHECK(measure_end({ 0, 1, 0 }, { 0, 0, 1 }).heading == Heading8 { 0 });
}

TEST_CASE("a piece laid backwards swaps its ends, turning them round and negating slope and bank")
{
    const PieceShape s = shape({ 0, 0, 0 }, { 1, 1, 2 }, 2);
    CHECK(laid_entry(&s, false) == PieceEnd { 0, 0, 0 });
    CHECK(laid_exit(&s, false) == PieceEnd { 1, 1, 2 });
    CHECK(laid_entry(&s, true) == PieceEnd { -1, -1, 6 });
    CHECK(laid_exit(&s, true) == PieceEnd { 0, 0, 4 });
    CHECK(laid_curve(&s, true) == -2);
}

TEST_CASE("curves take their size from the curve pair and their side from the turn")
{
    PieceLine right = straight_line();
    right.end_direction = { 0, 0, 1 };
    PieceRecord tight = record("Tight");
    tight.join_a = 3;
    CHECK(shape_piece(tight, &right).curve == 3);
    PieceLine left = straight_line();
    left.end_direction = { 0, 0, -1 };
    PieceRecord loose = record("Loose");
    loose.join_a = 4;
    CHECK(shape_piece(loose, &left).curve == -1);
    // A turning piece without a curve pair is picked by name.
    CHECK(shape_piece(record("Helix"), &right).use == PieceUse::Special);
    const auto piece_line = straight_line();
    CHECK(shape_piece(record("Station", kPieceStation), &piece_line).use == PieceUse::Station);
    const auto piece_line_2 = straight_line();
    CHECK(shape_piece(record("Lift", kPieceChain), &piece_line_2).toggles == toggle_bit(PieceToggle::Chain));
    const auto piece_line_3 = straight_line();
    CHECK(shape_piece(record("Tube", kPieceEnclosed | kPieceBooster), &piece_line_3).toggles == (toggle_bit(PieceToggle::Enclosed) | toggle_bit(PieceToggle::Booster)));
    const auto piece_line_4 = straight_line();
    CHECK(shape_piece(record("Splash", kPieceWater), &piece_line_4).toggles == toggle_bit(PieceToggle::Water));
    PieceRecord widening = record("Widening");
    widening.joins[1].width = 1;
    const auto piece_line_5 = straight_line();
    CHECK(shape_piece(widening, &piece_line_5).toggles == toggle_bit(PieceToggle::Wide));
}

TEST_CASE("each shape keeps one plain piece, the one with the fewest flags")
{
    const std::vector<PieceRecord> records { record("StraightFancy", 0x10 | kPieceCommon), record("Straight", kPieceCommon), record("StraightLift", kPieceChain) };
    const std::vector<PieceLine> lines(records.size(), straight_line());
    const std::vector<PieceShape> pieces = shape_pieces(records, lines);
    REQUIRE(pieces.size() == 3);
    CHECK(pieces[0].use == PieceUse::Special);
    CHECK(pieces[1].use == PieceUse::Plain);
    // A lift chain makes a shape of its own.
    CHECK(pieces[2].use == PieceUse::Plain);
}

TEST_CASE("a ride's banks count from the station it lists, and its plain pieces are the plainest it lists")
{
    // A set shared by a hanging coaster, whose pieces are drawn upside down, and an upright one, which has a twin
    // of the straight that only a third kind lists.
    PieceLine hanging = straight_line();
    hanging.start_side = hanging.end_side = { 0, 0, -1 };
    PieceLine tilting = straight_line();
    tilting.end_side = { 0, 1, 0 };
    const std::vector<PieceRecord> records { record("InvStation", kPieceStation), record("InvStraight"), record("Station", kPieceStation), record("StraightTwin"), record("Straight", kPieceStarts), record("StraightToTilt") };
    const std::vector<PieceLine> lines { hanging, hanging, straight_line(), straight_line(), straight_line(), tilting };
    const auto banks = [](const std::vector<PieceShape>& pieces) {
        std::vector<std::pair<i32, i32>> out;
        for (const PieceShape& p : pieces)
            out.emplace_back(p.entry.bank, p.exit.bank);
        return out;
    };
    const auto listing = [](std::vector<std::string_view> names) { return [names](const PieceRecord& r) { return std::ranges::contains(names, std::string_view(r.name)); }; };

    const std::vector<PieceShape> upright = shape_pieces(records, lines, listing({ "Station", "Straight", "StraightToTilt" }));
    CHECK(banks(upright) == std::vector<std::pair<i32, i32>> { { 4, 4 }, { 4, 4 }, { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 2 } });
    CHECK(upright[4].use == PieceUse::Plain);

    const std::vector<PieceShape> under = shape_pieces(records, lines, listing({ "InvStation", "InvStraight" }));
    CHECK(banks(under) == std::vector<std::pair<i32, i32>> { { 0, 0 }, { 0, 0 }, { 4, 4 }, { 4, 4 }, { 4, 4 }, { 4, -2 } });
    CHECK(under[1].use == PieceUse::Plain);

    // Listing everything, the plainer twin keeps the shape.
    const std::vector<PieceShape> all = shape_pieces(records, lines);
    CHECK(all[3].use == PieceUse::Plain);
    CHECK(all[4].use == PieceUse::Special);
}

TEST_CASE("a piece fits after a tip with the same slope and bank on the same kind of line")
{
    CHECK(fits_after({ 1, 0, 0 }, { 1, 0, 2 }));
    CHECK_FALSE(fits_after({ 1, 0, 0 }, { 0, 0, 0 }));
    CHECK_FALSE(fits_after({ 0, 1, 0 }, { 0, 0, 0 }));
    CHECK_FALSE(fits_after({ 0, 0, 0 }, { 0, 0, 1 }));
    CHECK(fits_after({ 0, 0, 1 }, { 0, 0, 3 }));
}

TEST_CASE("pieces that fit either way come twice, the others once or not at all")
{
    const std::vector<PieceShape> pieces {
        shape({ 0, 0, 0 }, { 0, 0, 2 }, 2), // Level curve
        shape({ 0, 0, 0 }, { 1, 0, 0 }),    // Climb
        shape({ 1, 0, 0 }, { 1, 0, 0 }),    // Steady climb
    };
    const std::vector<LaidPiece> level = pieces_after(pieces, { 0, 0, 0 });
    CHECK(has(level, 0, false));
    CHECK(has(level, 0, true));
    CHECK(has(level, 1, false));
    CHECK_FALSE(has(level, 1, true));
    CHECK_FALSE(has(level, 2, false));
    const std::vector<LaidPiece> climbing = pieces_after(pieces, { 1, 0, 0 });
    CHECK(has(climbing, 2, false));
    CHECK_FALSE(has(climbing, 0, false));
}

TEST_CASE("the tip of a placed piece is its line's end in the park, turned with it")
{
    const save::model::TerrainGrid g = flat();
    const auto piece_line = straight_line();
    const PieceShape s = shape_piece(record("Straight"), &piece_line);
    const auto placed_object = placed(5, 5, 0, 3);
    const TrackTip tip = tip_of(&placed_object, &s, false, &g);
    // Unturned, the model's -X points along the park's +X.
    CHECK(tip.position.x == doctest::Approx(6 * kTile));
    CHECK(tip.position.y == doctest::Approx(3));
    CHECK(tip.position.z == doctest::Approx(5.5f * kTile));
    CHECK(tip.end == PieceEnd { 0, 0, 0 });
    const auto placed_object_2 = placed(5, 5, 1, 3);
    CHECK(tip_of(&placed_object_2, &s, false, &g).end.heading == Heading8 { 2 });
    const auto placed_object_3 = placed(5, 5, 0, 3);
    CHECK(tip_of(&placed_object_3, &s, true, &g).end.heading == Heading8 { 4 });
    // Its start, as the end of a piece before it.
    const auto placed_object_4 = placed(5, 5, 0, 3);
    const TrackTip start = start_of(&placed_object_4, &s, false, &g);
    CHECK(start.position.x == doctest::Approx(5 * kTile));
    CHECK(start.end == PieceEnd { 0, 0, 0 });
    CHECK(place_after(&start, &s, false, &g)->object.col == 5);
}

TEST_CASE("the next piece goes on the tile its start meets, turned to the tip")
{
    const save::model::TerrainGrid g = flat();
    const auto piece_line = straight_line();
    const PieceShape s = shape_piece(record("Straight"), &piece_line);
    const auto placed_object = placed(5, 5, 0, 3);
    const TrackTip tip = tip_of(&placed_object, &s, false, &g);

    const auto ahead = place_after(&tip, &s, false, &g);
    REQUIRE(ahead);
    CHECK(ahead->object.col == 6);
    CHECK(ahead->object.row == 5);
    CHECK(ahead->object.rotation == 0);
    CHECK(ahead->object.base_height == 3);
    CHECK(ahead->object.symbol == "StraightItem");
    CHECK(ahead->next.position.x == doctest::Approx(7 * kTile));

    // Laid backwards it is turned half round on the same tile.
    const auto back = place_after(&tip, &s, true, &g);
    REQUIRE(back);
    CHECK(back->object.col == 6);
    CHECK(back->object.rotation == 2);
    CHECK(back->next.end.heading == Heading8 { 0 });
}

TEST_CASE("a saved layout moved and turned keeps each piece where the one before it ends")
{
    const save::model::TerrainGrid g = flat();
    const auto piece_line = straight_line();
    const PieceShape s = shape_piece(record("Straight"), &piece_line);
    PieceRecord r = record("Long");
    r.squares = { 2, 1 };
    PieceLine l;
    l.start = { kTile, 0, 0 };
    l.end = { -kTile, 0, 0 };
    const PieceShape longer = shape_piece(r, &l);
    const save::model::PlacedObject first = placed(1, 1, 0, 3);
    const auto track_tip = tip_of(&first, &s, false, &g);
    const auto second = place_after(&track_tip, &longer, false, &g);
    REQUIRE(second);
    const auto third = place_after(&second->next, &s, false, &g);
    REQUIRE(third);
    for (i32 turns = 0; turns < 4; ++turns)
    {
        CAPTURE(turns);
        const save::model::PlacedObject to = placed(5, 4, turns, 7);
        const save::model::PlacedObject moved = object::moved_with(second->object, r.squares, &first, { 1, 1 }, &to);
        const auto track_tip_2 = tip_of(&to, &s, false, &g);
        const auto laid = place_after(&track_tip_2, &longer, false, &g);
        REQUIRE(laid);
        CHECK(moved.col == laid->object.col);
        CHECK(moved.row == laid->object.row);
        CHECK(moved.rotation == laid->object.rotation);
        CHECK(moved.base_height == laid->object.base_height);
        // The piece after it, measured from the moved one rather than the first.
        const save::model::PlacedObject next = object::moved_with(third->object, { 1, 1 }, &second->object, r.squares, &moved);
        const auto after = place_after(&laid->next, &s, false, &g);
        REQUIRE(after);
        CHECK(next.col == after->object.col);
        CHECK(next.row == after->object.row);
    }
}

TEST_CASE("a piece whose start cannot meet the tip at a whole tile and height is not placed")
{
    const save::model::TerrainGrid g = flat();
    const auto piece_line = straight_line();
    const PieceShape s = shape_piece(record("Straight"), &piece_line);
    const auto placed_object = placed(5, 5, 0, 3);
    TrackTip tip = tip_of(&placed_object, &s, false, &g);
    tip.position.y += 0.5f;
    CHECK_FALSE(place_after(&tip, &s, false, &g));
    tip.position.y -= 0.5f;
    tip.position.x += 1;
    CHECK_FALSE(place_after(&tip, &s, false, &g));
    // Nor one that does not fit the tip at all.
    tip.position.x -= 1;
    CHECK(place_after(&tip, &s, false, &g));
    const TrackTip track_tip { tip.position, { 1, 0, 0 } };
    CHECK_FALSE(place_after(&track_tip, &s, false, &g));
}

TEST_CASE("ends meet by name, width and the tags each side needs and forbids")
{
    const auto end = [](std::string name, std::vector<std::string> offers = { }, std::vector<std::string> needs = { }, std::vector<std::string> forbids = { }, u32 width = 0) { return PieceJoin { std::move(name), std::move(offers), std::move(needs), std::move(forbids), width }; };
    const auto piece_join_2 = end("");
    const auto piece_join = end("");
    CHECK(ends_meet(&piece_join, &piece_join_2));
    const auto piece_join_4 = end("rope");
    const auto piece_join_3 = end("Rope");
    CHECK(ends_meet(&piece_join_3, &piece_join_4));
    const auto piece_join_6 = end("");
    const auto piece_join_5 = end("Rope");
    CHECK_FALSE(ends_meet(&piece_join_5, &piece_join_6));
    const auto piece_join_8 = end("cap");
    const auto piece_join_7 = end("");
    CHECK_FALSE(ends_meet(&piece_join_7, &piece_join_8));
    const auto piece_join_10 = end("");
    const auto piece_join_9 = end("", { }, { }, { }, 1);
    CHECK_FALSE(ends_meet(&piece_join_9, &piece_join_10));
    // Needs one of the other's offers, from either side.
    const auto piece_join_12 = end("", { }, { "Ledge", "Shelf" });
    const auto piece_join_11 = end("", { "Shelf" });
    CHECK(ends_meet(&piece_join_11, &piece_join_12));
    const auto piece_join_14 = end("", { }, { "Shelf" });
    const auto piece_join_13 = end("");
    CHECK_FALSE(ends_meet(&piece_join_13, &piece_join_14));
    const auto piece_join_16 = end("", { "Ledge" });
    const auto piece_join_15 = end("", { }, { "Shelf" });
    CHECK_FALSE(ends_meet(&piece_join_15, &piece_join_16));
    // Forbids none of them.
    const auto piece_join_18 = end("", { }, { }, { "shelf" });
    const auto piece_join_17 = end("", { "Shelf" });
    CHECK_FALSE(ends_meet(&piece_join_17, &piece_join_18));
    const auto piece_join_20 = end("", { }, { }, { "Shelf" });
    const auto piece_join_19 = end("", { "Ledge" });
    CHECK(ends_meet(&piece_join_19, &piece_join_20));
}

TEST_CASE("after a piece, only pieces whose start meets its end follow")
{
    // A climb whose top ends in a cap, a rope piece that runs from its foot, and a plain one.
    std::vector<PieceShape> pieces { shape({ 0, 0, 0 }, { 0, 0, 0 }), shape({ 0, 0, 0 }, { 0, 0, 0 }), shape({ 0, 0, 0 }, { 0, 0, 0 }) };
    pieces[0].record.joins[1].name = "cap";
    pieces[1].record.joins[0].name = "cap";
    const std::vector<LaidPiece> after_cap = pieces_after(pieces, { 0, 0, 0 }, LaidPiece { 0, false });
    CHECK(has(after_cap, 1, false));
    CHECK_FALSE(has(after_cap, 2, false));
    CHECK_FALSE(has(after_cap, 0, false));
    // Laid backwards, the cap is at the piece's start, so the plain piece follows.
    const std::vector<LaidPiece> after_back = pieces_after(pieces, { 0, 0, 0 }, LaidPiece { 0, true });
    CHECK(has(after_back, 2, false));
    CHECK(has(after_back, 1, true));
    CHECK_FALSE(has(after_back, 1, false));
    // Pieces of side by side tracks only follow their own side's.
    pieces[2].record.side = 1;
    CHECK_FALSE(has(pieces_after(pieces, { 0, 0, 0 }, LaidPiece { 1, false }), 2, false));
}

TEST_CASE("a track starts only with pieces marked to, backwards only when marked so")
{
    std::vector<PieceShape> pieces(3);
    pieces[0].record.flags = kPieceStarts;
    pieces[1].record.flags = kPieceStarts | kPieceStartsBackward;
    pieces[2].record.flags = kPieceStartsBackward;
    CHECK(starting_pieces(pieces) == std::vector<LaidPiece> { { 0, false }, { 1, false }, { 1, true } });
}

TEST_CASE("a ride's file names the track overlay its pieces come from")
{
    test::Pool pool;
    pool.add("../Pieces/Pieces");
    pool.add("../../Icons/Icons");
    pool.add("plain words");
    pool.add("Ride:trr");
    const ovl::Overlay ride = test::make_record_overlay(5, pool, "Ride:trr", std::vector<std::byte>(16));
    CHECK(named_overlays(&ride, "rides/Ride/Ride") == std::vector<std::string> { "rides/Pieces/Pieces", "Icons/Icons" });
}

TEST_CASE("a track set's pieces are also looked for in the files beside it whose loaders include sections")
{
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "rct3pp_piece_files_beside";
    fs::remove_all(dir);
    fs::create_directories(dir);
    // The header of a file whose one loader has the tag `tag`.
    const auto write = [&](const std::string& name, const std::string& tag) {
        test::Builder b;
        b.raw("FGRK", 4);
        b.put_u8(0x02), b.put_u8(0), b.put_u8(0), b.put_u8(0);
        b.put_u32(5), b.put_u32(0x10);
        b.put_u16(0), b.put_u16(0); // No stream block
        b.put_u32(0), b.put_u32(0); // No references
        b.put_u32(1);
        b.str("FGDK"), b.str("Loader"), b.put_u32(1), b.str(tag);
        b.put_u32(0), b.put_u32(1);
        std::ofstream(dir / name, std::ios::binary).write(reinterpret_cast<const char*>(b.bytes.data()), static_cast<std::streamsize>(b.bytes.size()));
    };
    write("Set.common.ovl", "tks");
    write("Set_More.common.ovl", "tks");
    write("Bend_data.common.ovl", "shs");
    write("Set_More.unique.ovl", "tks");
    std::ofstream(dir / "object::Broken.common.ovl") << "not an overlay";
    const auto path_2 = dir / "Set.common.ovl";
    CHECK(piece_files_beside(&path_2) == std::vector { dir / "Set_More.common.ovl" });
    fs::remove_all(dir);
}

TEST_CASE("slide_climbs: each slide is reached up the loop and along the path ending nearest its top")
{
    // A walk up from the water, a stub off each side at the top, and two slides down from the stubs' ends.
    const std::vector<glm::vec3> loop { { 0, 0, 10 }, { 0, 2, 6 }, { 0, 4, 2 }, { 0, 5, 0 } };
    const std::vector<std::vector<glm::vec3>> paths { { { 0, 4, 2 }, { -2, 4, 2 } }, { { 0, 5, 0 }, { 2, 5, 0 } } };
    const std::vector<std::vector<glm::vec3>> slides { { { 2.1f, 5, 0 }, { 3, 0, 10 } }, { { -2.1f, 4, 2 }, { -3, 0, 10 } } };
    const auto ways = slide_climbs(loop, paths, slides);
    REQUIRE(ways.size() == 2);
    CHECK(ways[0] == std::vector<glm::vec3> { { 0, 0, 10 }, { 0, 2, 6 }, { 0, 4, 2 }, { 0, 5, 0 }, { 0, 5, 0 }, { 2, 5, 0 }, { 2.1f, 5, 0 }, { 3, 0, 10 } });
    CHECK(ways[1] == std::vector<glm::vec3> { { 0, 0, 10 }, { 0, 2, 6 }, { 0, 4, 2 }, { 0, 4, 2 }, { -2, 4, 2 }, { -2.1f, 4, 2 }, { -3, 0, 10 } });
    // With no walk up, no ways.
    CHECK(slide_climbs({ }, paths, slides).empty());
}

TEST_CASE("a piece's middle line follows its rails even when they are split into a different number of parts")
{
    // Straight rails 8 long along -X, a metre apart: the left in two parts, the right in one.
    const auto rail = [](f32 z, std::vector<f32> xs) {
        ovl::Spline s;
        for (usize i = 0; i < xs.size(); ++i)
        {
            ovl::SplineNode n;
            n.position = { xs[i], 0, z };
            if (i > 0)
                n.tangent_in = { (xs[i - 1] - xs[i]) / 3, 0, 0 };
            if (i + 1 < xs.size())
                n.tangent_out = { (xs[i + 1] - xs[i]) / 3, 0, 0 };
            s.nodes.push_back(n);
        }
        return s;
    };
    const auto spline_2 = rail(0.5f, { 4, -4 });
    const auto spline = rail(-0.5f, { 4, 0, -4 });
    const auto line = middle_line(&spline, &spline_2);
    REQUIRE(line);
    REQUIRE(line->path.size() > 2);
    f32 length = 0;
    for (usize k = 0; k < line->path.size(); ++k)
    {
        CHECK(line->path[k].z == doctest::Approx(0));
        CHECK(line->ups[k].y == doctest::Approx(1));
        if (k > 0)
            length += glm::distance(line->path[k - 1], line->path[k]);
    }
    CHECK(length == doctest::Approx(8));
    CHECK(line->path[line->path.size() / 2].x == doctest::Approx(0));
}

TEST_CASE("a piece's middle line pairs its rails by length, not by how fast each runs along its curve")
{
    // Straight rails 4 long along -X, a metre apart. The right one moves evenly along its curve; the left one
    // starts slowly and finishes fast, so at the same share of their curves the two are far from abreast.
    const auto rail = [](f32 z, f32 out, f32 in) {
        ovl::Spline s;
        s.length = 4;
        s.segment_lengths = { 4 };
        s.nodes = { { .position = { 2, 0, z }, .tangent_out = { -out, 0, 0 } }, { .position = { -2, 0, z }, .tangent_in = { in, 0, 0 } } };
        return s;
    };
    ovl::Spline left = rail(-0.5f, 0.3f, 3);
    f32 within = 0.001f;
    SUBCASE("measured along the rails")
    {
    }
    SUBCASE("read from the curve parameter each rail stores at marks along its length")
    {
        // Rounded to 1/255 of the parameter as stored, which moves a point up to a couple of centimetres.
        within = 0.02f;
        auto& marks = left.segment_parameters.emplace_back();
        for (usize m = 0; m < marks.size(); ++m)
        {
            const f32 x = 2 - 4 * static_cast<f32>(m + 1) / static_cast<f32>(marks.size() + 1);
            f32 low = 0;
            f32 high = 1;
            for (i32 i = 0; i < 30; ++i)
                (ovl::spline_point(&left, 0, (low + high) / 2)[0] > x ? low : high) = (low + high) / 2;
            marks[m] = static_cast<u8>(std::lround(low * 255));
        }
    }
    const auto spline = rail(0.5f, 4.0f / 3, 4.0f / 3);
    const auto line = middle_line(&left, &spline);
    REQUIRE(line);
    CHECK(line->length == doctest::Approx(4));
    REQUIRE(line->path.size() > 2);
    for (usize k = 0; k < line->path.size(); ++k)
    {
        const f32 share = static_cast<f32>(k) / static_cast<f32>(line->path.size() - 1);
        CHECK(glm::distance(line->path[k], glm::vec3 { 2 - 4 * share, 0, 0 }) < within);
    }
}

namespace
{
    /// A lift tower of invented shape: a foot two tiles long whose train's track comes in level two above its base
    /// and turns up at its far tile, a middle four high and a top that ends pointing down a tile on. The car's way
    /// up each is a vertical line three to the side of where the track joins.
    struct LiftTower
    {
        PieceShape foot { };
        PieceShape middle { };
        PieceShape top { };
    };

    LiftTower lift_tower()
    {
        const auto vertical = [](glm::vec3 start, glm::vec3 end, glm::vec3 start_direction, glm::vec3 end_direction) { return PieceLine { .start = start, .end = end, .start_direction = start_direction, .end_direction = end_direction }; };
        const glm::vec3 up { 0, 1, 0 };
        const auto piece = [&](std::string name, u32 flag, std::string starts, std::string ends, PieceLine joins_at, f32 rise) {
            PieceRecord r = record(std::move(name), flag);
            r.joins[0].name = std::move(starts);
            r.joins[1].name = std::move(ends);
            r.join_line = std::move(joins_at);
            const auto piece_line = vertical({ 3, 0, 0 }, { 3, rise, 0 }, up, up);
            return shape_piece(std::move(r), &piece_line);
        };
        LiftTower tower {
            // Its joining rails end a little off true, as some rides' do.
            .foot = piece("LiftFoot", kPieceLiftBottom, "", "Lift", vertical({ kTile, 2, 0 }, { -kTile / 2, 4, 0 }, { -1, 0, 0 }, { 0.3f, 1, 0 }), 4),
            .middle = piece("LiftMiddle", kPieceLiftMiddle, "Lift", "Lift", vertical({ 0, 0, 0 }, { 0, 4, 0 }, up, up), 4),
            .top = piece("LiftTop", kPieceLiftTop, "Lift", "", vertical({ 0, 0, 0 }, { -kTile, 2, 0 }, up, { 0, -1, 0 }), 2),
        };
        tower.foot.record.squares = { 2, 1 };
        return tower;
    }
} // namespace

TEST_CASE("a lift tower's pieces meet others where the train's track joins them, not along the car's way up")
{
    const save::model::TerrainGrid g = flat();
    const LiftTower tower = lift_tower();
    CHECK(tower.foot.entry == PieceEnd { 0, 0, 0 });
    CHECK(tower.foot.exit == PieceEnd { 3, 0, 0 });
    CHECK(tower.top.exit == PieceEnd { -3, 0, 0 });
    CHECK(tower.middle.use == PieceUse::Special);

    const auto piece_line = straight_line();
    const auto piece_shape = shape_piece(record("Straight"), &piece_line);
    const auto placed_object = placed(1, 5, 0, 3);
    const TrackTip tip = tip_of(&placed_object, &piece_shape, false, &g);
    const auto foot = place_after(&tip, &tower.foot, false, &g);
    REQUIRE(foot);
    CHECK(foot->object.col == 2);
    CHECK(foot->object.base_height == 1);
    CHECK(foot->next.position.y == doctest::Approx(5));
    CHECK(foot->next.position.x == doctest::Approx(3.5f * kTile));
    const auto middle = place_after(&foot->next, &tower.middle, false, &g);
    REQUIRE(middle);
    CHECK(middle->object.col == 3);
    CHECK(middle->next.position.y == doctest::Approx(9));
    const auto top = place_after(&middle->next, &tower.top, false, &g);
    REQUIRE(top);
    CHECK(top->next.end == PieceEnd { -3, 0, 0 });
    CHECK(top->next.position.x == doctest::Approx(4.5f * kTile));
    // Where a placed foot starts is where the track before it ends.
    CHECK(glm::distance(start_of(&foot->object, &tower.foot, false, &g).position, tip.position) < 0.01f);
}

TEST_CASE("a lift tower's pieces follow in order: its foot, any middles, its top, never laid backwards")
{
    const LiftTower tower = lift_tower();
    PieceLine upright = straight_line();
    upright.start_direction = upright.end_direction = { 0, 1, 0 };
    const auto piece_line = straight_line();
    const std::vector<PieceShape> pieces { shape_piece(record("Straight"), &piece_line), shape_piece(record("Vertical"), &upright), tower.foot, tower.middle, tower.top };
    const auto after = [&](usize last) { return pieces_after(pieces, laid_exit(&pieces[last], false), LaidPiece { last, false }); };
    const std::vector<LaidPiece> level = after(0);
    CHECK(has(level, 2, false));
    CHECK_FALSE(has(level, 3, false));
    CHECK_FALSE(has(level, 4, false));
    for (const usize open : { 2, 3 })
    {
        CAPTURE(open);
        const std::vector<LaidPiece> tower_open = after(open);
        CHECK(has(tower_open, 3, false));
        CHECK(has(tower_open, 4, false));
        CHECK_FALSE(has(tower_open, 1, false));
        CHECK(tower_open.size() == 2);
    }
    // A top turned round would climb from a plain upright piece.
    const std::vector<LaidPiece> upward = after(1);
    CHECK_FALSE(has(upward, 4, true));
    CHECK_FALSE(has(upward, 3, false));
}
