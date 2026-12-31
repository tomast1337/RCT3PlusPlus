// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/ride_walks.hpp"

#include "core/types.hpp"
#include "simulation/coaster.hpp"
#include "simulation/enjoyment.hpp"
#include "simulation/guests.hpp"
#include "simulation/rides.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"

#include <algorithm>
#include <cstdint>
#include <doctest/doctest.h>

using namespace rct3::simulation;

namespace
{
    bool near(glm::vec3 a, glm::vec3 b)
    {
        return glm::distance(a, b) < 0.01f;
    }
} // namespace

TEST_CASE("riders walk past the ticket spot to their seats, and off past the exit")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 }).path({ 4, 1 }, { 4, 3 });
    const auto ride = park.flat_ride("Twirl", { 4, 0 }, 100, { .capacity = 2, .cycle_seconds = 10, .exit = glm::ivec2 { 4, 3 } });
    auto& r = park.world().registry;
    const auto& paths = park.world().paths;
    const glm::vec3 entrance = paths.centre(*r.get<Attraction>(ride).entrance);
    const glm::vec3 ticket = entrance + glm::vec3(1, 0, 0);
    const glm::vec3 seat = entrance + glm::vec3(6, 1, 0);
    const glm::vec3 way_out = entrance + glm::vec3(6, 0, 8);
    r.emplace<RideWalks>(ride, RideWalks { .ticket = ticket, .ticket_heading = { 1 }, .on = { { entrance + glm::vec3(4, 0, 0), seat } }, .off = { { seat, way_out } } });
    const auto g = park.guest({ 4, 0 }, { .cash = { 1000 } });
    r.get<Errand>(g) = { ErrandKind::Heading, ride, 0 };

    // Pays, walks to the ticket spot and stands there facing the way given, the ride waiting.
    REQUIRE(park.run_until([&] { return r.all_of<RideWalk>(g) && r.get<RideWalk>(g).next == 1; }, 30));
    CHECK(r.get<Errand>(g).kind == ErrandKind::Riding);
    CHECK(r.get<Wallet>(g).cash.value == 900);
    CHECK(near(r.get<Pose>(g).position, ticket));
    const u64 at_ticket = park.world().tick;
    park.run(2);
    CHECK(r.get<CycleRide>(ride).phase == RidePhase::Loading);
    CHECK(r.get<Pose>(g).heading.value == doctest::Approx(1.0f));
    CHECK(near(r.get<Pose>(g).position, ticket));

    // On to the seat, and only then off it goes.
    REQUIRE(park.run_until([&] { return !r.all_of<RideWalk>(g); }, 30));
    CHECK(near(r.get<Pose>(g).position, seat));
    CHECK(park.world().tick - at_ticket >= ticks(kTuning.queues.ticket.value));
    CHECK(park.run_until([&] { return r.get<CycleRide>(ride).phase != RidePhase::Loading; }, 1));

    // Off the seat on foot once the ride is done, still riding till on the paths at the exit.
    REQUIRE(park.run_until([&] { return r.all_of<RideWalk>(g); }, 60));
    CHECK(r.get<RideWalk>(g).off);
    CHECK(r.get<Errand>(g).kind == ErrandKind::Riding);
    CHECK(r.get<CycleRide>(ride).riders.empty());
    REQUIRE(park.run_until([&] { return r.get<Errand>(g).kind != ErrandKind::Riding; }, 30));
    CHECK_FALSE(r.all_of<RideWalk>(g));
    const glm::vec3 exit = paths.centre(*r.get<CycleRide>(ride).exit);
    CHECK(glm::distance(glm::vec2(r.get<Pose>(g).position.x, r.get<Pose>(g).position.z), glm::vec2(exit.x, exit.z)) < 1.0f);
}

TEST_CASE("the next rider steps up to the ticket spot once the one ahead has handed theirs over")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Twirl", { 4, 0 }, 100, { .capacity = 2, .cycle_seconds = 10 });
    auto& r = park.world().registry;
    const glm::vec3 entrance = park.world().paths.centre(*r.get<Attraction>(ride).entrance);
    r.emplace<RideWalks>(ride, RideWalks { .ticket = entrance, .on = { { entrance + glm::vec3(20, 0, 0) }, { entrance + glm::vec3(20, 0, 1) } } });
    const auto a = park.guest({ 4, 0 }, { .cash = { 1000 } });
    const auto b = park.guest({ 4, 0 }, { .cash = { 1000 } });
    r.get<Errand>(a) = { ErrandKind::Heading, ride, 0 };
    r.get<Errand>(b) = { ErrandKind::Heading, ride, 0 };
    REQUIRE(park.run_until([&] { return r.all_of<RideWalk>(a) || r.all_of<RideWalk>(b); }, 30));
    const auto first = r.all_of<RideWalk>(a) ? a : b;
    const auto second = first == a ? b : a;
    CHECK(r.get<Errand>(second).kind == ErrandKind::Queueing);
    // Still queueing while the first hands over their ticket; boards as the first walks on.
    REQUIRE(park.run_until([&] { return r.get<RideWalk>(first).pause.value <= 0; }, 10));
    CHECK(park.run_until([&] { return r.all_of<RideWalk>(second); }, 1));
    CHECK(r.get<RideWalk>(first).next >= 1);
    // Both seated, in seats of their own, before it goes.
    REQUIRE(park.run_until([&] { return !r.all_of<RideWalk>(a) && !r.all_of<RideWalk>(b); }, 60));
    CHECK(glm::distance(r.get<Pose>(a).position, r.get<Pose>(b).position) == doctest::Approx(1.0f));
}

TEST_CASE("a load walks off abreast, each to a side of the way out within the way's width, and back to the path's middle")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 }).path({ 4, 1 }, { 4, 3 });
    const auto ride = park.flat_ride("Twirl", { 4, 0 }, 100, { .capacity = 3, .cycle_seconds = 10, .exit = glm::ivec2 { 4, 3 } });
    auto& r = park.world().registry;
    const glm::vec3 entrance = park.world().paths.centre(*r.get<Attraction>(ride).entrance);
    const glm::vec3 bend = entrance + glm::vec3(6, 0, 4);
    std::vector<std::vector<glm::vec3>> on, off;
    for (i32 seat = 0; seat < 3; ++seat)
    {
        on.push_back({ entrance + glm::vec3(6, 0, static_cast<f32>(seat)) });
        off.push_back({ on.back().front(), bend, bend + glm::vec3(0, 0, 4) });
    }
    r.emplace<RideWalks>(ride, RideWalks { .ticket = entrance, .on = on, .off = off });
    std::vector<entt::entity> load;
    for (i32 i = 0; i < 3; ++i)
    {
        load.push_back(park.guest({ 4, 0 }, { .cash = { 1000 } }));
        r.get<Errand>(load.back()) = { ErrandKind::Heading, ride, 0 };
    }
    REQUIRE(park.run_until([&] { return std::ranges::all_of(load, [&](entt::entity g) { return r.all_of<RideWalk>(g) && r.get<RideWalk>(g).off; }); }, 120));
    const glm::vec3 exit = park.world().paths.centre(*r.get<CycleRide>(ride).exit);
    std::vector<f32> sides;
    for (const entt::entity g : load)
    {
        const auto& points = r.get<RideWalk>(g).points;
        REQUIRE(points.size() == 4);
        // Off along +z, so a side is along x; the seat stays where it is and the path join on its middle.
        sides.push_back(points[1].x - bend.x);
        CHECK(std::abs(sides.back()) <= kTuning.queues.reach.value * kTuning.queues.way_out.value + 1e-4f);
        CHECK(std::abs(sides.back()) > 0);
        CHECK(near(points.back(), exit));
    }
    CHECK(sides[0] != sides[1]);
    CHECK(sides[1] != sides[2]);
    CHECK(sides[0] != sides[2]);
}

TEST_CASE("the way through a walk-through runs along its track from the entrance's end to the exit's")
{
    const WalkThrough open { .track = { { 0, 0, 0 }, { 1, 0, 0 }, { 2, 0, 0 }, { 3, 0, 0 } } };
    CHECK(way_through(&open, { 0.9f, 0, 1 }, { 2.9f, 0, 1 }) == std::vector<glm::vec3> { { 1, 0, 0 }, { 2, 0, 0 }, { 3, 0, 0 } });
    // An open track ends where it ends; a circuit goes round past its end.
    CHECK(way_through(&open, { 2, 0, 0 }, { 1, 0, 0 }) == std::vector<glm::vec3> { { 2, 0, 0 }, { 3, 0, 0 } });
    WalkThrough circuit = open;
    circuit.circuit = true;
    CHECK(way_through(&circuit, { 2, 0, 0 }, { 1, 0, 0 }) == std::vector<glm::vec3> { { 2, 0, 0 }, { 3, 0, 0 }, { 0, 0, 0 }, { 1, 0, 0 } });
    // Doors in course order on a circuit still send them round the whole of it.
    CHECK(way_through(&circuit, { 1, 0, 0 }, { 2, 0, 0 }) == std::vector<glm::vec3> { { 1, 0, 0 }, { 2, 0, 0 }, { 3, 0, 0 }, { 0, 0, 0 }, { 1, 0, 0 }, { 2, 0, 0 } });
    const WalkThrough walk_through;
    CHECK(way_through(&walk_through, { }, { }).empty());
}

TEST_CASE("a walk-through takes guests in one by one while there is room, walks each along its track and lets them out at its exit")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 }).path({ 4, 1 }, { 4, 3 });
    const auto ride = park.flat_ride("Aquarium", { 4, 0 }, 100, { .capacity = 1, .cycle_seconds = 10, .exit = glm::ivec2 { 4, 3 } });
    auto& r = park.world().registry;
    const auto& paths = park.world().paths;
    const glm::vec3 entrance = paths.centre(*r.get<Attraction>(ride).entrance);
    const glm::vec3 exit = paths.centre(*r.get<CycleRide>(ride).exit);
    const std::vector<glm::vec3> track { entrance + glm::vec3(2, 0, 0), entrance + glm::vec3(8, 0, 0), exit + glm::vec3(8, 0, 0), exit + glm::vec3(2, 0, 0) };
    r.emplace<WalkThrough>(ride, WalkThrough { .track = track });
    const auto a = park.guest({ 4, 0 }, { .cash = { 1000 } });
    const auto b = park.guest({ 4, 0 }, { .cash = { 1000 } });
    r.get<Errand>(a) = { ErrandKind::Heading, ride, 0 };
    r.get<Errand>(b) = { ErrandKind::Heading, ride, 0 };

    // In past the ticket spot at the track's start, along it and on to the exit's path.
    REQUIRE(park.run_until([&] { return r.all_of<RideWalk>(a) || r.all_of<RideWalk>(b); }, 30));
    const auto first = r.all_of<RideWalk>(a) ? a : b;
    const auto second = first == a ? b : a;
    CHECK(r.get<Wallet>(first).cash.value == 900);
    const auto& points = r.get<RideWalk>(first).points;
    REQUIRE(points.size() == track.size() + 1);
    CHECK(near(points.front(), track.front()));
    CHECK(near(points.back(), exit));

    // The second waits outside while the first fills it; there is no cycle to start.
    bool crowded = false;
    REQUIRE(park.run_until(
        [&] {
            // The second may go in on the very step the first comes out.
            if (r.get<Errand>(first).kind != ErrandKind::Riding)
                return true;
            crowded = crowded || r.all_of<RideWalk>(second);
            return false;
        },
        120));
    CHECK_FALSE(crowded);
    CHECK(r.get<CycleRide>(ride).phase == RidePhase::Loading);
    CHECK(std::ranges::contains(r.get<Ridden>(first).rides, ride));
    CHECK(glm::distance(glm::vec2(r.get<Pose>(first).position.x, r.get<Pose>(first).position.z), glm::vec2(exit.x, exit.z)) < 1.0f);
    CHECK(park.run_until([&] { return r.all_of<RideWalk>(second); }, 30));
}

TEST_CASE("a flat ride out of its longest wait shuts its gates on a rider still walking on, and starts once they sit")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Twirl", { 4, 0 }, 100, { .capacity = 2, .cycle_seconds = 10 });
    auto& r = park.world().registry;
    const glm::vec3 entrance = park.world().paths.centre(*r.get<Attraction>(ride).entrance);
    r.emplace<RideWalks>(ride, RideWalks { .ticket = entrance, .on = { { entrance + glm::vec3(12, 0, 0) }, { entrance + glm::vec3(12, 0, 1) } } });
    r.emplace<Departure>(ride, Departure { .max_wait = rct3::units::Seconds { 2 } });
    const auto g = park.guest({ 4, 0 }, { .cash = { 1000 } });
    r.get<Errand>(g) = { ErrandKind::Heading, ride, 0 };
    const auto walking = [&] { return r.all_of<RideWalk>(g) && !r.get<RideWalk>(g).off; };
    REQUIRE(park.run_until(walking, 30));
    // Its gates shut while they walk, and no one else gets on.
    REQUIRE(park.run_until([&] { return r.get<CycleRide>(ride).phase == RidePhase::Starting; }, 5));
    CHECK(walking());
    const auto late = park.guest({ 4, 0 }, { .cash = { 1000 } });
    r.get<Errand>(late) = { ErrandKind::Heading, ride, 0 };
    park.run(1);
    CHECK(r.get<CycleRide>(ride).in_phase.value == 0);
    CHECK(r.get<CycleRide>(ride).riders.size() == 1);
    // Seated, it starts.
    REQUIRE(park.run_until([&] { return !walking(); }, 60));
    CHECK(park.run_until([&] { return r.get<CycleRide>(ride).in_phase.value > 0; }, 1));
}

TEST_CASE("a flat ride being tested goes once those walking on sit, without waiting for a load")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Twirl", { 4, 0 }, 100, { .capacity = 2, .cycle_seconds = 10 });
    auto& r = park.world().registry;
    r.emplace<Departure>(ride, Departure { .wait_for = LoadWait::Full, .min_wait = rct3::units::Seconds { 30 } });
    r.get<Attraction>(ride).testing = true;
    park.run(1);
    CHECK(r.get<CycleRide>(ride).phase != RidePhase::Loading);
}

TEST_CASE("riders walking on to a train one by one stop coming once its longest wait is up, and it goes once they sit")
{
    // A tower's car of many seats, its riders walking on past the ticket spot one at a time, a long line waiting.
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Tower", { 4, 0 }, 100, { .capacity = 20, .cycle_seconds = 1000 });
    auto& r = park.world().registry;
    const glm::vec3 entrance = park.world().paths.centre(*r.get<Attraction>(ride).entrance);
    RideWalks walks { .ticket = entrance };
    for (i32 seat = 0; seat < 20; ++seat)
        walks.on.push_back({ entrance + glm::vec3(8, 0, static_cast<f32>(seat)) });
    r.emplace<RideWalks>(ride, std::move(walks));
    r.emplace<Departure>(ride, Departure { .wait_for = LoadWait::Full, .max_wait = rct3::units::Seconds { 6 } });
    Coaster car;
    car.distance = { 0, 40 };
    car.height = { 0, 40 };
    car.kinds = { Stretch::Station, Stretch::Plain };
    car.closed = false;
    car.shuttle = Shuttle::UpAndDown;
    car.fixed_speed = 4;
    r.emplace<Trains>(ride, Trains { { car }, { { } } });
    for (i32 i = 0; i < 20; ++i)
        r.get<Errand>(park.guest({ 4, 0 }, { .cash = { 1000 } })) = { ErrandKind::Heading, ride, 0 };
    CHECK(park.run_until([&] { return r.get<Trains>(ride).trains[0].running; }, 60));
    CHECK(r.get<Trains>(ride).riders[0].size() < 20);
}

TEST_CASE("riders keep walking on to a train that waits for part of a load while others queue, past its least wait, till it is full")
{
    LoadWait load = LoadWait::Any;
    SUBCASE("any load")
    {
    }
    SUBCASE("three quarters")
    {
        load = LoadWait::ThreeQuarters;
    }
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Coaster", { 4, 0 }, 100, { .capacity = 4, .cycle_seconds = 1000 });
    auto& r = park.world().registry;
    const glm::vec3 entrance = park.world().paths.centre(*r.get<Attraction>(ride).entrance);
    RideWalks walks { .ticket = entrance };
    for (i32 seat = 0; seat < 4; ++seat)
        walks.on.push_back({ entrance + glm::vec3(8, 0, static_cast<f32>(seat)) });
    r.emplace<RideWalks>(ride, std::move(walks));
    r.emplace<Departure>(ride, Departure { .wait_for = load, .min_wait = rct3::units::Seconds { 1 }, .max_wait = rct3::units::Seconds { 60 } });
    Coaster train;
    train.distance = { 0, 40 };
    train.height = { 0, 40 };
    train.kinds = { Stretch::Station, Stretch::Plain };
    train.closed = false;
    train.shuttle = Shuttle::UpAndDown;
    train.fixed_speed = 4;
    r.emplace<Trains>(ride, Trains { { train }, { { } } });
    for (i32 i = 0; i < 8; ++i)
        r.get<Errand>(park.guest({ 4, 0 }, { .cash = { 1000 } })) = { ErrandKind::Heading, ride, 0 };
    REQUIRE(park.run_until([&] { return r.get<Trains>(ride).trains[0].running; }, 55));
    CHECK(r.get<Trains>(ride).riders[0].size() == 4);
}

TEST_CASE("the next rider sets off in time to step up as the one ahead is through, so tickets follow one another by the time each takes")
{
    // Four tiles of path to queue on; the ticket spot is a way off, a longer walk than handing over a ticket.
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Twirl", { 4, 0 }, 100, { .capacity = 6, .cycle_seconds = 10 });
    auto& r = park.world().registry;
    const glm::vec3 entrance = park.world().paths.centre(*r.get<Attraction>(ride).entrance);
    const glm::vec3 ticket = entrance + glm::vec3(4, 0, 0);
    RideWalks walks { .ticket = ticket };
    for (i32 seat = 0; seat < 6; ++seat)
        walks.on.push_back({ ticket + glm::vec3(40, 0, static_cast<f32>(seat)) });
    r.emplace<RideWalks>(ride, std::move(walks));
    std::vector<entt::entity> line;
    for (i32 i = 0; i < 6; ++i)
    {
        line.push_back(park.guest({ 4, 0 }, { .cash = { 1000 } }));
        r.get<Errand>(line.back()) = { ErrandKind::Heading, ride, 0 };
        r.get<Stride>(line.back()).speed = { 1.2f };
    }
    const auto at_spot = [&](entt::entity g) {
        const auto* walk = r.try_get<RideWalk>(g);
        return walk != nullptr && walk->next == 1 && walk->pause.value > 0;
    };
    std::vector<u64> through(line.size(), 0);
    usize most = 0;
    REQUIRE(park.run_until(
        [&] {
            most = std::max<usize>(most, static_cast<usize>(std::ranges::count_if(line, at_spot)));
            for (usize i = 0; i < line.size(); ++i)
                if (const auto* walk = r.try_get<RideWalk>(line[i]); through[i] == 0 && walk != nullptr && walk->next == 1 && walk->pause.value <= 0)
                    through[i] = park.world().tick;
            return std::ranges::none_of(through, [](u64 t) { return t == 0; });
        },
        60));
    CHECK(most == 1); // Never two at the spot
    std::ranges::sort(through);
    const f32 each = static_cast<f32>(through.back() - through.front()) * kTickSeconds / static_cast<f32>(line.size() - 1);
    CHECK(each >= kTuning.queues.ticket.value);
    CHECK(each < kTuning.queues.ticket.value + 0.6f); // Not the walk to the spot as well, over 3 s
}

TEST_CASE("riders run from the ticket spot to their seat and walk off; through a walk-through they walk")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Twirl", { 4, 0 }, 100, { .capacity = 1, .cycle_seconds = 4 });
    auto& r = park.world().registry;
    const glm::vec3 entrance = park.world().paths.centre(*r.get<Attraction>(ride).entrance);
    const std::vector<glm::vec3> way { entrance + glm::vec3(30, 0, 0) };
    r.emplace<RideWalks>(ride, RideWalks { .ticket = entrance, .on = { way }, .off = { { way.front(), entrance + glm::vec3(0, 0, 1) } } });
    const auto g = park.guest({ 4, 0 }, { .cash = { 1000 } });
    r.get<Errand>(g) = { ErrandKind::Heading, ride, 0 };
    const auto pace = [&] {
        const glm::vec3 was = r.get<Pose>(g).position;
        park.run(1);
        return glm::distance(r.get<Pose>(g).position, was) / kTickSeconds;
    };
    REQUIRE(park.run_until([&] { return r.all_of<RideWalk>(g) && r.get<RideWalk>(g).next == 1; }, 30));
    CHECK_FALSE(running_to_seat(&r, g)); // Handing over their ticket
    REQUIRE(park.run_until([&] { return running_to_seat(&r, g); }, 5));
    const f32 walk = r.get<Stride>(g).speed.value;
    CHECK(pace() > 1.5f * walk);
    REQUIRE(park.run_until([&] { return r.all_of<RideWalk>(g) && r.get<RideWalk>(g).off; }, 60));
    CHECK_FALSE(running_to_seat(&r, g));
    CHECK(pace() == doctest::Approx(walk));

    r.emplace<WalkThrough>(ride);
    r.emplace_or_replace<RideWalk>(g, RideWalk { .points = { entrance, way.front() }, .next = 1 });
    CHECK_FALSE(running_to_seat(&r, g));
}
