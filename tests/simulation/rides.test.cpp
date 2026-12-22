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

TEST_CASE("a lap run while a ride is tested, or before it was rated, becomes its test results and ratings")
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

    // Rated and open: a lap redraws the graphs but keeps the results.
    lap(60);
    take_lap(&world, e, &ride);
    CHECK(ride.graphs.speed == std::vector<f32> { 60 });
    CHECK(ride.stats.last_lap->max_speed == 40);
    CHECK(ride.assessment.excitement == doctest::Approx(4));

    // Tested again: measured again.
    r.get<Attraction>(e).testing = true;
    lap(60);
    take_lap(&world, e, &ride);
    CHECK(ride.stats.last_lap->max_speed == 60);
    CHECK(ride.assessment.excitement == doctest::Approx(6));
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
