// SPDX-License-Identifier: GPL-3.0-or-later
#include "save/model/rides.hpp"

#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/path_network.hpp"
#include "simulation/ratings.hpp"
#include "simulation/rides.hpp"
#include "simulation/sim_world.hpp"

#include <doctest/doctest.h>

using namespace rct3::simulation;

namespace
{
    // An invented model: every ride's excitement is its top speed over ten, its intensity five.
    constexpr std::string_view kModel = R"({
        "features": { "max_speed": 100 },
        "intensity_penalty": { "bounds": [], "keep": 1 },
        "families": { "default": { "excitement": { "max_speed": 0.1 }, "intensity": { "one": 5 } } }
    })";
} // namespace

TEST_CASE("a lap run tested or open becomes a ride's test results, and its ratings follow")
{
    SimWorld world;
    auto model = parse_rating_model(kModel);
    REQUIRE(model);
    world.ratings = *model;
    auto& r = world.registry;
    const auto e = r.create();
    r.emplace<Attraction>(e, Attraction { .kind = AttractionKind::Ride, .open = true });
    r.emplace<CycleRide>(e);
    auto& fleet = r.emplace<Trains>(e);
    const auto lap = [&](f32 top_speed) {
        fleet.lap_done = rct3::save::model::RideGraphs { .speed = { top_speed } };
        fleet.lap_results = rct3::save::model::TestResults { .max_speed = top_speed, .valid = true };
    };
    rct3::save::model::Ride ride;
    CHECK_FALSE(take_lap(&world, e, &ride)); // No lap yet
    CHECK_FALSE(ride.assessment.valid);

    // Never rated: the first lap rates it, and its guests know it.
    lap(40);
    CHECK(take_lap(&world, e, &ride));
    CHECK(ride.graphs.speed == std::vector<f32> { 40 });
    REQUIRE(ride.stats.last_lap);
    CHECK(ride.stats.last_lap->max_speed == 40);
    CHECK(ride.assessment.valid);
    CHECK(ride.assessment.excitement == doctest::Approx(4));
    CHECK(ride.assessment.intensity == doctest::Approx(5));
    CHECK(r.get<CycleRide>(e).excitement.value == doctest::Approx(0.4f));
    CHECK_FALSE(fleet.lap_done);
    CHECK_FALSE(fleet.lap_results);

    // Rated and open: a lap is measured too, and its ratings move by as much as the lap differs from the last, from
    // those it had (here a park's own, a little over what the model gives).
    ride.assessment.excitement = 4.5f;
    lap(60);
    take_lap(&world, e, &ride);
    CHECK(ride.graphs.speed == std::vector<f32> { 60 });
    CHECK(ride.stats.last_lap->max_speed == 60);
    CHECK(ride.assessment.excitement == doctest::Approx(6.5));
    CHECK(ride.assessment.intensity == doctest::Approx(5));
    lap(60);
    take_lap(&world, e, &ride);
    CHECK(ride.assessment.excitement == doctest::Approx(6.5)); // The same lap again: the same ratings

    // Tested again: rated afresh.
    r.get<Attraction>(e).testing = true;
    lap(50);
    take_lap(&world, e, &ride);
    CHECK(ride.stats.last_lap->max_speed == 50);
    CHECK(ride.assessment.excitement == doctest::Approx(5));
}

TEST_CASE("a ride with no lap to measure is rated once tested or open, and keeps its ratings when closed")
{
    SimWorld world;
    auto model = parse_rating_model(kModel);
    REQUIRE(model);
    world.ratings = *model;
    auto& r = world.registry;
    const auto e = r.create();
    r.emplace<Attraction>(e, Attraction { .kind = AttractionKind::Ride });
    r.emplace<CycleRide>(e);
    rct3::save::model::Ride ride;
    ride.kind = rct3::save::model::RideKind::Flat;

    // Closed: not rated.
    CHECK_FALSE(rate_unmeasured(&world, e, &ride));
    CHECK_FALSE(ride.assessment.valid);

    // Tested: rated with nothing measured, and its guests know it.
    ride.base.state = rct3::save::model::AttractionState::Testing;
    CHECK(rate_unmeasured(&world, e, &ride));
    CHECK(ride.assessment.valid);
    CHECK(ride.assessment.excitement == doctest::Approx(0));
    CHECK(ride.assessment.intensity == doctest::Approx(5));
    CHECK(r.get<CycleRide>(e).intensity.value == doctest::Approx(0.5f));
    CHECK_FALSE(rate_unmeasured(&world, e, &ride)); // Rated once

    // Closed again: the ratings stay.
    ride.base.state = rct3::save::model::AttractionState::Closed;
    CHECK_FALSE(rate_unmeasured(&world, e, &ride));
    CHECK(ride.assessment.valid);
    CHECK(ride.assessment.intensity == doctest::Approx(5));

    // One the park does not run yet, no path reaching it, is rated all the same.
    rct3::save::model::Ride unjoined;
    unjoined.base.state = rct3::save::model::AttractionState::Open;
    CHECK(rate_unmeasured(&world, entt::null, &unjoined));
    CHECK(unjoined.assessment.intensity == doctest::Approx(5));
}

TEST_CASE("a flat ride worth what its item says is rated afresh as its circuits and breakdowns change")
{
    SimWorld world;
    auto model = parse_rating_model(R"({ "features": {}, "broken_down": { "nausea": 10 }, "families": { "default": { "intensity": { "one": 5 } } } })");
    REQUIRE(model);
    world.ratings = *model;
    auto& r = world.registry;
    const auto e = r.create();
    r.emplace<Attraction>(e, Attraction { .kind = AttractionKind::Ride, .open = true });
    r.emplace<CycleRide>(e, CycleRide { .scenery = { 0.5f } });
    world.flat_worths["Carousel:anr"] = FlatRideRatings { .fixed = { 2, 1, 1 }, .per_circuit = { 0.5f, 0.5f, 0.5f }, .scenery = { 1, 0, 0 } };
    rct3::save::model::Ride ride;
    ride.kind = rct3::save::model::RideKind::Flat;
    ride.base.symbol = "carousel:ANR"; // Kinds match whatever their case
    ride.loop_count = 1;
    ride.base.state = rct3::save::model::AttractionState::Open;

    // Its item's amounts, not the model's default family; its scenery share kept.
    CHECK(rate_unmeasured(&world, e, &ride));
    CHECK(ride.assessment.excitement == doctest::Approx(3));
    CHECK(ride.assessment.intensity == doctest::Approx(1.5));
    CHECK_FALSE(rate_unmeasured(&world, e, &ride)); // Nothing changed

    // Two more circuits: each adds its amounts.
    ride.loop_count = 3;
    CHECK(rate_unmeasured(&world, e, &ride));
    CHECK(ride.assessment.excitement == doctest::Approx(4));
    CHECK(ride.assessment.nausea == doctest::Approx(2.5));
    CHECK(r.get<CycleRide>(e).intensity.value == doctest::Approx(0.25f));

    // Broken down, its nausea is ten times as high, and back when mended.
    r.emplace<Upkeep>(e).broken = true;
    CHECK(rate_unmeasured(&world, e, &ride));
    CHECK(ride.assessment.nausea == doctest::Approx(25));
    r.get<Upkeep>(e).broken = false;
    CHECK(rate_unmeasured(&world, e, &ride));
    CHECK(ride.assessment.nausea == doctest::Approx(2.5));

    // Closed, its ratings stay as they were.
    ride.base.state = rct3::save::model::AttractionState::Closed;
    ride.loop_count = 1;
    CHECK_FALSE(rate_unmeasured(&world, e, &ride));
    CHECK(ride.assessment.excitement == doctest::Approx(4));
}

TEST_CASE("a rider off at a station no path reaches comes out where the first station lets riders out")
{
    PathNetwork paths;
    const NodeId out = paths.add({ 0, 0, 0 });
    entt::registry r;
    const auto e = r.create();
    r.emplace<Attraction>(e, Attraction { .kind = AttractionKind::Ride, .entrance = out });
    r.emplace<CycleRide>(e, CycleRide { .exit = out, .stops = { Stop { } } });
    const auto guest = r.create();
    r.emplace<Errand>(guest, Errand { .kind = ErrandKind::Riding, .target = e, .off = 1 });
    r.emplace<Stride>(guest);
    r.emplace<Pose>(guest);
    r.emplace<Dice>(guest);
    r.emplace<Mood>(guest);
    CHECK(exit_of(&r, e, 1) == out);
    let_out(&r, &paths, guest, e, std::nullopt);
    CHECK(r.get<Stride>(guest).from == out);
    CHECK(r.get<Errand>(guest).kind == ErrandKind::Wandering);
}
