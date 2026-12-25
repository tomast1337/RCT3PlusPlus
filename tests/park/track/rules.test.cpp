// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/track/rules.hpp"

#include "core/types.hpp"
#include "ovl/tracked_ride.hpp"

#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::park;
using namespace rct3::park::track;

namespace
{
    /// A tracked ride of `pieces` pieces in one part, with `stations` stations that have their doors.
    save::model::Ride built_ride(usize pieces, usize stations = 1, bool circuit = true)
    {
        save::model::Ride r;
        r.kind = save::model::RideKind::Tracked;
        r.track.emplace();
        r.track->pieces.resize(pieces);
        r.track->segments.resize(1);
        r.track->circuit = circuit;
        r.stations.resize(stations, save::model::Station { .entrance = 1, .exit = 2 });
        return r;
    }

    PieceShape piece(std::string name, std::string group = { }, u32 flags = 0)
    {
        PieceShape s;
        s.record.name = std::move(name);
        s.record.group = std::move(group);
        s.record.flags = flags;
        return s;
    }

    PieceTest named(std::string name)
    {
        return { .kind = PieceTest::Kind::Piece, .name = std::move(name) };
    }

    PieceTest in_group(std::string name, bool negate = false)
    {
        return { .kind = PieceTest::Kind::Group, .name = std::move(name), .negate = negate };
    }

    /// Default rules changed by `change`.
    TrackRules rules_with(auto change)
    {
        TrackRules r;
        change(r);
        return r;
    }

    constexpr auto kOpen = save::model::AttractionState::Open;
    constexpr auto kTest = save::model::AttractionState::Testing;
} // namespace

TEST_CASE("a ride opens when its track and doors keep to its rules, and says why not first")
{
    const TrackRules rules;
    const auto built = built_ride(6);
    CHECK_FALSE(open_refusal(&built, &rules, kOpen, false));
    const auto bare_ride = built_ride(0, 0);
    CHECK_FALSE(open_refusal(&bare_ride, &rules, save::model::AttractionState::Closed, false));

    save::model::Ride split = built_ride(6, 0);
    split.track->segments.resize(2);
    CHECK(open_refusal(&split, &rules, kOpen, false) == "TrackedRideIsDisjoint");
    const auto track_rules = rules_with([](TrackRules& r) { r.may_be_split = true; });
    CHECK(open_refusal(&split, &track_rules, kOpen, false) == "RideHasNoStation");
    const auto three_pieces = rules_with([](TrackRules& r) { r.min_pieces = 3; });
    const auto two_pieces = built_ride(2);
    CHECK(open_refusal(&two_pieces, &three_pieces, kTest, false) == "CannotOpenOrTestInsufficientPieces");
    const auto circuit_rules = rules_with([](TrackRules& r) { r.circuit_only = true; });
    const auto open_track = built_ride(6, 1, false);
    CHECK(open_refusal(&open_track, &circuit_rules, kOpen, false) == "CannotOpenOrTestNotCircuit");
    const auto untested_rules = rules_with([](TrackRules& r) { r.never_tested = true; });
    CHECK(open_refusal(&built, &untested_rules, kTest, false) == "CannotTestTrackedRide");
    CHECK_FALSE(open_refusal(&built, &untested_rules, kOpen, false));
    // Built while the panel has it, it may be tested but not opened.
    CHECK(open_refusal(&built, &rules, kOpen, true) == "CannotOpenTrackedRideWhileEditing");
    CHECK_FALSE(open_refusal(&built, &rules, kTest, true));
}

TEST_CASE("an unfinished track with a station tests and opens, as one stretch; without a station, or in two, it does not")
{
    using K = CourseKind;
    TrackCourse course;
    course.points.resize(3);
    course.distance = { 0, 6, 20 };
    course.kinds = { K::Station, K::Plain, K::Plain };
    course.closed = false;
    const save::model::Ride r = built_ride(4, 1, false);
    const TrackRules track_rules;
    CHECK_FALSE(open_refusal(&r, &track_rules, kTest, false, course));
    CHECK_FALSE(open_refusal(&r, &track_rules, kOpen, false, course));
    // Tested while it is built; opened only once it is not.
    CHECK_FALSE(open_refusal(&r, &track_rules, kTest, true, course));
    CHECK(open_refusal(&r, &track_rules, kOpen, true, course) == "CannotOpenTrackedRideWhileEditing");
    const auto circuit_rules = rules_with([](TrackRules& t) { t.circuit_only = true; });
    CHECK(open_refusal(&r, &circuit_rules, kOpen, false, course) == "CannotOpenOrTestNotCircuit");
    save::model::Ride split = r;
    split.track->segments.resize(2);
    CHECK(open_refusal(&split, &track_rules, kTest, false, course) == "TrackedRideIsDisjoint");
    course.kinds[0] = K::Plain;
    CHECK(open_refusal(&r, &track_rules, kTest, false, course) == "RideHasNoStation");
}

TEST_CASE("a slide climbed on foot opens with no station or doors, and tests only if its kind may be")
{
    TrackCourse course;
    course.points.resize(2);
    course.distance = { 0, 20 };
    course.kinds = { CourseKind::Plain, CourseKind::Plain };
    course.closed = false;
    course.climbs = { { { 0, 0, 0 }, { 0, 8, -6 }, { 3, 1, 10 } } };
    save::model::Ride r = built_ride(1, 0, false);
    const TrackRules track_rules;
    CHECK_FALSE(open_refusal(&r, &track_rules, kOpen, false, course));
    const auto untested_rules = rules_with([](TrackRules& t) { t.never_tested = true; });
    CHECK(open_refusal(&r, &untested_rules, kTest, false, course) == "CannotTestTrackedRide");
    course.climbs.clear();
    CHECK(open_refusal(&r, &track_rules, kOpen, false, course) == "RideHasNoStation");
}

TEST_CASE("entrances and exits are counted as the ride's door rules say")
{
    save::model::Ride two = built_ride(6, 2);
    two.stations[1] = { };
    // At least one: the first station's do.
    const TrackRules track_rules;
    CHECK_FALSE(open_refusal(&two, &track_rules, kOpen, false));
    // One per station.
    const auto no_entrances = rules_with([](TrackRules& r) { r.entrances = 0; });
    CHECK(open_refusal(&two, &no_entrances, kOpen, false) == "CantOpenRideMissingEntrance");
    const auto no_exits = rules_with([](TrackRules& r) { r.exits = 0; });
    CHECK(open_refusal(&two, &no_exits, kOpen, false) == "CantOpenRideMissingExit");
    // A second station on the course, given no doors yet, counts as one too.
    using K = CourseKind;
    TrackCourse course;
    course.points.resize(5);
    course.distance = { 0, 6, 10, 16, 20 };
    course.kinds = { K::Station, K::Plain, K::Station, K::Plain, K::Plain };
    const auto one_station = built_ride(6, 1);
    CHECK_FALSE(open_refusal(&one_station, &no_entrances, kOpen, false));
    CHECK(open_refusal(&one_station, &no_entrances, kOpen, false, course) == "CantOpenRideMissingEntrance");
    // None anywhere.
    save::model::Ride bare = built_ride(6, 1);
    bare.stations[0] = { .entrance = 1 };
    CHECK(open_refusal(&bare, &track_rules, kOpen, false) == "CantOpenRideNoExit");
    const auto one_exit = rules_with([](TrackRules& r) { r.exits = 1; });
    CHECK_FALSE(open_refusal(&bare, &one_exit, kOpen, false));
    const auto one_door = rules_with([](TrackRules& r) { r.exits = kOneDoor; });
    CHECK(open_refusal(&bare, &one_door, kOpen, false) == "CantOpenRideNoExit");
    // A test run needs no doors.
    CHECK_FALSE(open_refusal(&bare, &track_rules, kTest, false));
}

TEST_CASE("a flat ride always tests, and opens once it has its doors")
{
    save::model::Ride flat;
    flat.kind = save::model::RideKind::Flat;
    flat.stations.resize(1);
    const TrackRules track_rules;
    CHECK_FALSE(open_refusal(&flat, &track_rules, kTest, false));
    CHECK(open_refusal(&flat, &track_rules, kOpen, false) == "CantOpenRideNoEntrance");
    flat.stations[0] = { .entrance = 1, .exit = 2 };
    CHECK_FALSE(open_refusal(&flat, &track_rules, kOpen, false));
}

TEST_CASE("a pool ride opens once its stations join a pool complex, with no entrance or exit")
{
    save::model::Ride river = built_ride(6, 2);
    const TrackRules pool = rules_with([](TrackRules& r) {
        r.entrances = 0;
        r.exits = 1;
        r.pool_ride = true;
    });
    const TrackRules any = rules_with([](TrackRules& r) { r.pool_ride = true; });
    CHECK(open_refusal(&river, &pool, kOpen, false) == "CantOpenPoolRideMissingEntrance");
    CHECK(open_refusal(&river, &pool, kOpen, false, std::nullopt, 1) == "CantOpenPoolRideMissingEntrance");
    CHECK_FALSE(open_refusal(&river, &pool, kOpen, false, std::nullopt, 2));
    // At least one joined station, the default rule.
    CHECK(open_refusal(&river, &any, kOpen, false) == "CantOpenPoolRideNoEntrance");
    CHECK_FALSE(open_refusal(&river, &any, kOpen, false, std::nullopt, 1));
    // Doors placed on a pool ride's stations do not join it to a pool.
    river.stations[0] = { .entrance = 1, .exit = 2 };
    CHECK(open_refusal(&river, &any, kOpen, false) == "CantOpenPoolRideNoEntrance");
}

TEST_CASE("patterns swap a station run's ends for its own end pieces")
{
    // Middles are what the player lays; a middle with no station piece after it becomes the end, and the
    // end becomes a middle again once more station follows.
    const std::vector<PieceShape> pieces { piece("Middle", "station"), piece("End", "station"), piece("Straight") };
    const std::vector<PiecePattern> patterns {
        { { named("Middle"), named("End") }, { in_group("station", true), { } } },
        { { [] {
               auto t = named("Middle");
               t.last = true;
               return t;
           }(),
            named("End") } },
        { { named("End"), named("Middle") }, { in_group("station"), { } } },
    };
    using L = LaidPiece;
    CHECK(apply_patterns(pieces, { L { 0 }, L { 0 }, L { 2 } }, patterns, false) == std::vector<L> { { 0 }, { 1 }, { 2 } });
    CHECK(apply_patterns(pieces, { L { 2 }, L { 0 } }, patterns, false) == std::vector<L> { { 2 }, { 1 } });
    CHECK(apply_patterns(pieces, { L { 0 }, L { 1 }, L { 0 } }, patterns, false) == std::vector<L> { { 0 }, { 0 }, { 1 } });
    // On a circuit nothing is last: a ring of station stays as laid.
    CHECK(apply_patterns(pieces, { L { 0 }, L { 0 } }, patterns, true) == std::vector<L> { { 0 }, { 0 } });
    // A circuit's run is matched across where its list starts again.
    CHECK(apply_patterns(pieces, { L { 0 }, L { 0 }, L { 2 } }, patterns, true) == std::vector<L> { { 0 }, { 1 }, { 2 } });
    CHECK(apply_patterns(pieces, { L { 2 }, L { 0 }, L { 0 } }, patterns, true) == std::vector<L> { { 2 }, { 0 }, { 1 } });
    CHECK(apply_patterns(pieces, { L { 0 }, L { 2 }, L { 0 } }, patterns, true) == std::vector<L> { { 1 }, { 2 }, { 0 } });
}

TEST_CASE("a pattern lays its piece backwards when asked, unless the piece keeps its way")
{
    PieceTest back = named("Start");
    back.backward = true;
    const std::vector<PiecePattern> patterns { { { named("Middle"), back } } };
    std::vector<PieceShape> pieces { piece("Middle"), piece("Start") };
    CHECK(apply_patterns(pieces, { LaidPiece { 0 } }, patterns, false) == std::vector<LaidPiece> { { 1, true } });
    pieces[1].record.flags = kPieceKeepsWay;
    CHECK(apply_patterns(pieces, { LaidPiece { 0 } }, patterns, false) == std::vector<LaidPiece> { { 0 } });
}

TEST_CASE("a ride whose cable lift is missing does not open; one whose station is shorter than its train, or whose closed course was laid unclosed, does")
{
    using K = CourseKind;
    TrackCourse course;
    course.points.resize(4);
    course.distance = { 0, 6, 10, 30 };
    course.kinds = { K::Station, K::Plain, K::Plain, K::Plain };
    course.closed = true;
    save::model::Ride r = built_ride(6);
    r.trains.resize(1);
    r.trains[0].length = { 5 };
    const TrackRules track_rules;
    CHECK_FALSE(open_refusal(&r, &track_rules, kOpen, false, course));
    r.trains[0].length = { 7 };
    CHECK_FALSE(open_refusal(&r, &track_rules, kTest, false, course));
    // A course that comes round to its start is a circuit, however its pieces were laid.
    r.track->circuit = false;
    const TrackRules circuit_only { .circuit_only = true };
    CHECK_FALSE(open_refusal(&r, &circuit_only, kTest, false, course));

    // Its station pieces count before the park keeps the station.
    save::model::Ride bare = r;
    bare.stations.clear();
    CHECK(open_refusal(&bare, &track_rules, kOpen, false, course) == "CantOpenRideNoEntrance");
    course.kinds[0] = K::Plain;
    CHECK(open_refusal(&bare, &track_rules, kOpen, false, course) == "RideHasNoStation");
    course.kinds[0] = K::Station;

    r.mode = save::model::OperatingMode::ReverseCableLiftHill;
    r.trains[0].length = { 5 };
    CHECK(open_refusal(&r, &track_rules, kOpen, false, course) == "CannotOpenOrTestNoReverseCableLiftHill");
    course.reverse_lift = 0.0f;
    CHECK_FALSE(open_refusal(&r, &track_rules, kOpen, false, course));
}

TEST_CASE("a ride whose special pieces fill only the first two slots is built back from its station")
{
    ovl::TrackedRide stack;
    stack.track_sections = { "Top", "Middle", "", "" };
    CHECK(track_rules(&stack).builds_back);
    ovl::TrackedRide coaster;
    coaster.track_sections = { "Lift", "Brake", "Station", "" };
    CHECK_FALSE(track_rules(&coaster).builds_back);
    coaster.track_sections = { "", "", "", "" };
    CHECK_FALSE(track_rules(&coaster).builds_back);
}

TEST_CASE("a ride its file marks as one building is set down in one piece")
{
    ovl::TrackedRide house;
    house.rules.flags = 0x410;
    CHECK(track_rules(&house).one_piece);
    CHECK(track_rules(&house).never_tested);
    house.rules.flags = 0x2;
    CHECK_FALSE(track_rules(&house).one_piece);
}

TEST_CASE("a ride is rated without a lap by its kind's flag, its want of trains, or a mode with no lap")
{
    using enum save::model::OperatingMode;
    ovl::TrackedRide coaster;
    coaster.operating = ovl::RideOperatingDefaults { .trains = { "Train" } };
    const TrackRules plain = track_rules(&coaster);
    CHECK_FALSE(rated_without_lap(&plain, ContinuousCircuit));
    for (const auto mode : { Boat, Race, MiniGolf, Aquarium })
        CHECK(rated_without_lap(&plain, mode));
    SUBCASE("the flag golf, rivers and slides carry; not the other that keeps a ride from a test")
    {
        coaster.rules.flags = 0x10;
        const auto golf_flag_rules = track_rules(&coaster);
        CHECK(rated_without_lap(&golf_flag_rules, ContinuousCircuit));
        coaster.rules.flags = 0x4000;
        const auto no_test_flag_rules = track_rules(&coaster);
        CHECK_FALSE(rated_without_lap(&no_test_flag_rules, ContinuousCircuit));
    }
    SUBCASE("no train to ride: offered a test, but refused it, with nothing to run")
    {
        coaster.operating->trains.clear();
        const TrackRules walk = track_rules(&coaster);
        CHECK(rated_without_lap(&walk, ContinuousCircuit));
        CHECK_FALSE(walk.never_tested);
        const auto built = built_ride(6);
        CHECK(open_refusal(&built, &walk, kTest, false) == "CannotTestTrackedRide");
        CHECK_FALSE(open_refusal(&built, &walk, kOpen, false));
    }
}

TEST_CASE("guests know a ride's ratings only after a lap, unless its kind is rated without one")
{
    ovl::TrackedRide coaster;
    coaster.operating = ovl::RideOperatingDefaults { .trains = { "Train" } };
    const save::model::Ride fresh = built_ride(6);
    const auto coaster_rules = track_rules(&coaster);
    CHECK(awaits_first_lap(&coaster_rules, &fresh));
    save::model::Ride rated = fresh;
    rated.assessment.valid = true;
    CHECK_FALSE(awaits_first_lap(&coaster_rules, &rated));
    save::model::Ride lapped = fresh;
    lapped.stats.last_lap = save::model::TestResults { };
    CHECK_FALSE(awaits_first_lap(&coaster_rules, &lapped));
    save::model::Ride race = fresh;
    race.mode = save::model::OperatingMode::Race;
    CHECK_FALSE(awaits_first_lap(&coaster_rules, &race));
    for (const u32 never_tested : { 0x10u, 0x4000u })
    {
        coaster.rules.flags = never_tested;
        const auto never_tested_rules = track_rules(&coaster);
        CHECK_FALSE(awaits_first_lap(&never_tested_rules, &fresh));
    }
}

TEST_CASE("a walk-through opens only when its exit comes after its entrance")
{
    const TrackRules walk = rules_with([](TrackRules& r) { r.entrances = r.exits = kOneDoor; });
    save::model::Ride r = built_ride(6, 2, false);
    r.stations[0] = { .entrance = 1 };
    r.stations[1] = { .exit = 2 };
    CHECK_FALSE(open_refusal(&r, &walk, kOpen, false));
    std::swap(r.stations[0], r.stations[1]);
    CHECK(open_refusal(&r, &walk, kOpen, false) == "CannotOpenExitBeforeEntrance");
    // Tested either way, and on a circuit there is no before.
    CHECK_FALSE(open_refusal(&r, &walk, kTest, false));
    r.track->circuit = true;
    CHECK_FALSE(open_refusal(&r, &walk, kOpen, false));
}

TEST_CASE("a ride builds only the pieces its file lists")
{
    ovl::TrackedRide upright;
    upright.pieces = { "Straight", "Station" };
    const TrackRules rules = track_rules(&upright);
    CHECK(lists_piece(&rules, "station"));
    CHECK_FALSE(lists_piece(&rules, "InvStation"));
    const TrackRules no_rules;
    CHECK(lists_piece(&no_rules, "InvStation")); // a file listing none takes all its overlay's pieces
}

TEST_CASE("a new track starts in the colours of the first piece its ride lists")
{
    ovl::TrackedRide upright;
    upright.pieces = { "Straight", "Station" };
    const TrackRules rules = track_rules(&upright);
    // The overlay's own order differs from the ride's list.
    std::vector<PieceShape> set { piece("InvStraight"), piece("Station"), piece("STRAIGHT") };
    set[0].record.colours = { 9, 9, 9 };
    set[2].record.colours = { 4, 5, 6 };
    CHECK(starting_colours(&rules, set) == save::model::RideColours { 4, 5, 6 });
    const TrackRules no_rules;
    CHECK(starting_colours(&no_rules, set) == save::model::RideColours { 9, 9, 9 });
    CHECK(starting_colours(&rules, { }) == save::model::RideColours { });
}

TEST_CASE("only the safari rides' track may cross enclosures")
{
    ovl::TrackedRide ride;
    CHECK_FALSE(track_rules(&ride).crosses_enclosures);
    ride.info.type_id = kSafariType;
    CHECK(track_rules(&ride).crosses_enclosures);
}
