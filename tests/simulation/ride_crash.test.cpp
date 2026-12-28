// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "physics/body.hpp"
#include "simulation/coaster.hpp"
#include "simulation/guests.hpp"
#include "simulation/holding.hpp"
#include "simulation/rides.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"

#include <algorithm>
#include <cstdint>
#include <doctest/doctest.h>
#include <vector>

using namespace rct3::simulation;

namespace
{
    /// A ride whose 20 m of track along +x from the ride's entrance stops short of joining up: its train of two
    /// cars, for two riders, sets off at 5 m/s and is off the end in about three seconds.
    entt::entity unfinished(Sandbox* park)
    {
        const auto ride = park->flat_ride("Looper", { 4, 0 }, 100, { .capacity = 2, .cycle_seconds = 1000 });
        auto& r = park->world().registry;
        const glm::vec3 from = park->world().paths.centre(*r.get<Attraction>(ride).entrance);
        Coaster train;
        train.distance = { 0, 20 };
        train.height = { 0, 0 };
        train.points = { from, from + glm::vec3(20, 0, 0) };
        train.kinds = { Stretch::Plain, Stretch::Plain };
        train.fixed_speed = 5;
        train.train_length = 4;
        train.cars = 2;
        train.closed = false;
        train.start = train.at = 4;
        r.emplace<Trains>(ride, Trains { { train }, { { } } });
        return ride;
    }

    bool thought(const entt::registry* r, entt::entity guest, ThoughtKind kind)
    {
        const auto* thoughts = r->try_get<Thoughts>(guest);
        return thoughts != nullptr && std::ranges::any_of(thoughts->recent, [&](const Thought& t) { return t.kind == kind; });
    }
} // namespace

TEST_CASE("a train off the end of its track crashes: the ride closes and its riders are thrown out hurt")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = unfinished(&park);
    auto& r = park.world().registry;
    const auto g = park.guest({ 4, 0 }, { .cash = { 1000 } });
    r.get<Errand>(g) = { ErrandKind::Heading, ride, 0 };
    CHECK(park.run_until([&] { return r.all_of<Wrecks>(ride); }, 30));
    const auto& wrecks = r.get<Wrecks>(ride);
    CHECK(wrecks.crashes == 1);
    CHECK(wrecks.dangers == 2); // The crash of an open ride, and its car with a rider
    CHECK(wrecks.injured == 1);
    REQUIRE(wrecks.trains.size() == 1);
    CHECK(wrecks.trains[0].size() == 2);
    CHECK(wrecks.trains[0][0].velocity.x > 4); // Flying on the way the train went
    CHECK(r.get<Trains>(ride).trains[0].crashed);
    CHECK(r.get<Trains>(ride).riders[0].empty());
    CHECK_FALSE(r.get<Attraction>(ride).open);
    CHECK(thought(&r, g, ThoughtKind::BeenInjured));
}

TEST_CASE("a crash sends the ride's whole queue away at once")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = unfinished(&park);
    auto& r = park.world().registry;
    std::vector<entt::entity> guests;
    for (i32 i = 0; i < 5; ++i)
    {
        guests.push_back(park.guest({ 4, 0 }, { .cash = { 1000 } }));
        r.get<Errand>(guests.back()) = { ErrandKind::Heading, ride, 0 };
    }
    CHECK(park.run_until([&] { return !r.get<CycleRide>(ride).queue.empty() && !r.get<Trains>(ride).riders[0].empty(); }, 30));
    CHECK(park.run_until([&] { return r.all_of<Wrecks>(ride); }, 30));
    park.run(1);
    CHECK(r.get<CycleRide>(ride).queue.empty());
    for (const entt::entity g : guests)
        if (const auto* errand = r.try_get<Errand>(g)) // The thrown riders have none till they are up again
            CHECK(errand->kind != ErrandKind::Queueing);
}

TEST_CASE("riders thrown from a crashed train fly on the way it went, land knocked over, then walk back to the paths")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = unfinished(&park);
    auto& r = park.world().registry;
    const auto g = park.guest({ 4, 0 }, { .cash = { 1000 } });
    r.get<Errand>(g) = { ErrandKind::Heading, ride, 0 };
    CHECK(park.run_until([&] { return r.all_of<Wrecks>(ride); }, 30));
    REQUIRE(r.all_of<Dropped>(g));
    CHECK(r.get<Dropped>(g).thrown);
    CHECK(r.get<Dropped>(g).drift.x > 0);     // On the way the train went
    CHECK(r.get<Dropped>(g).fall.value <= 0); // Never thrown downwards
    CHECK_FALSE(r.any_of<Errand, Stride>(g));
    const f32 left = r.get<Pose>(g).position.x;
    park.run(5);
    CHECK(r.get<Pose>(g).position.x > left);
    CHECK(park.run_until([&] { return !r.get<Dropped>(g).thrown; }, 20));
    CHECK(r.get<Pose>(g).position.y == doctest::Approx(r.get<Dropped>(g).ground));
    REQUIRE(r.all_of<Gesture>(g));
    CHECK(r.get<Gesture>(g).kind == GestureKind::Down);
    // Lying there, then up and back on the paths.
    const glm::vec3 lying = r.get<Pose>(g).position;
    park.run(10);
    CHECK(r.get<Pose>(g).position == lying);
    CHECK(park.run_until([&] { return !r.all_of<Dropped>(g); }, 60));
    CHECK(r.all_of<Errand, Stride>(g));
}

TEST_CASE("a guest near a crash thinks it a disaster, and one beside a wreck blowing up is knocked over")
{
    Sandbox park;
    park.world().tumbling = false; // Wrecks on simple arcs, which can be moved by hand
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = unfinished(&park);
    auto& r = park.world().registry;
    r.get<Attraction>(ride).testing = true;
    const auto near = park.guest({ 3, 0 }, { .nausea = 0.7f }); // Too queasy to queue for a ride, so on foot
    CHECK(park.run_until([&] { return r.all_of<Wrecks>(ride); }, 30));
    CHECK(thought(&r, near, ThoughtKind::Disaster));
    CHECK_FALSE(r.get<Attraction>(ride).testing);
    // Right by a wreck till it blows up.
    Wreck& wreck = r.get<Wrecks>(ride).trains[0][0];
    for (i32 i = 0; i < 200 && wreck.state == WreckState::Flying; ++i)
    {
        wreck.at.x = r.get<Pose>(near).position.x;
        wreck.at.z = r.get<Pose>(near).position.z;
        park.run(1);
    }
    CHECK(wreck.state == WreckState::Burning);
    REQUIRE(r.all_of<Dropped>(near));
    CHECK(r.get<Dropped>(near).thrown);
    CHECK(r.get<Dropped>(near).fall.value < 0); // Thrown up
    CHECK(thought(&r, near, ThoughtKind::BeenInjured));
    CHECK(park.run_until([&] { return r.all_of<Gesture>(near); }, 20));
    CHECK(r.get<Gesture>(near).kind == GestureKind::Down);
}

TEST_CASE("a crashed train's cars tumble as bodies, knocking over a guest on foot in their way")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = unfinished(&park);
    auto& r = park.world().registry;
    r.get<Attraction>(ride).testing = true;
    const auto near = park.guest({ 3, 0 }, { .nausea = 0.7f }); // Too queasy to queue for a ride, so on foot
    CHECK(park.run_until([&] { return r.all_of<Wrecks>(ride); }, 30));
    Wreck& wreck = r.get<Wrecks>(ride).trains[0][0];
    REQUIRE(wreck.body);
    CHECK(wreck.body->points.size() == 8);
    // Carried, flying as it was, to just behind the guest.
    const glm::vec3 to = r.get<Pose>(near).position + glm::vec3(-1, 1, 0) - wreck.at;
    for (rct3::physics::Point& p : wreck.body->points)
        p.at += to, p.was += to;
    park.run(1);
    REQUIRE(r.all_of<Dropped>(near));
    CHECK(r.get<Dropped>(near).thrown);
    CHECK(thought(&r, near, ThoughtKind::BeenInjured));
    // It comes to rest on the ground at last and blows up there.
    CHECK(park.run_until([&] { return wreck.state != WreckState::Flying; }, 60));
    CHECK(wreck.state == WreckState::Burning);
    CHECK(wreck.at.y < 1.5f);
}

TEST_CASE("a tumbling wreck's blast throws a child off faster than a grown-up beside them; both are back on the paths later")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = unfinished(&park);
    auto& r = park.world().registry;
    r.get<Attraction>(ride).testing = true;
    const auto adult = park.guest({ 3, 0 }, { .nausea = 0.7f }); // Too queasy to queue for a ride, so on foot
    const auto child = park.guest({ 3, 0 }, { .nausea = 0.7f });
    r.get<Visitor>(child).age = AgeGroup::Child;
    CHECK(park.run_until([&] { return r.all_of<Wrecks>(ride); }, 30));
    // The first car set down still beside them, to blow up there; the other well away.
    std::vector<Wreck>& cars = r.get<Wrecks>(ride).trains[0];
    REQUIRE(cars.size() == 2);
    for (usize k = 0; k < cars.size(); ++k)
    {
        REQUIRE(cars[k].body);
        f32 lowest = cars[k].at.y;
        for (const rct3::physics::Point& p : cars[k].body->points)
            lowest = std::min(lowest, p.at.y);
        const glm::vec3 to = r.get<Pose>(adult).position + glm::vec3(k == 0 ? 0 : 60, 0, 2) - glm::vec3(cars[k].at.x, lowest, cars[k].at.z);
        for (rct3::physics::Point& p : cars[k].body->points)
            p.was = p.at += to;
    }
    CHECK(park.run_until([&] { return cars[0].state != WreckState::Flying; }, 10));
    REQUIRE(r.all_of<Dropped>(adult));
    REQUIRE(r.all_of<Dropped>(child));
    REQUIRE(r.get<Dropped>(adult).tumble);
    REQUIRE(r.get<Dropped>(child).tumble);
    const f32 grown = glm::length(rct3::physics::velocity_of(&*r.get<Dropped>(adult).tumble));
    CHECK(grown > 1);
    CHECK(glm::length(rct3::physics::velocity_of(&*r.get<Dropped>(child).tumble)) > 1.5f * grown);
    CHECK(thought(&r, child, ThoughtKind::BeenInjured));
    // Down, lying there, then up and back on the paths.
    CHECK(park.run_until([&] { return !r.get<Dropped>(child).tumble; }, 60));
    CHECK(r.get<Gesture>(child).kind == GestureKind::Down);
    CHECK(park.run_until([&] { return !r.all_of<Dropped>(adult) && !r.all_of<Dropped>(child); }, 120));
    CHECK(r.all_of<Errand, Stride>(adult));
    CHECK(r.all_of<Errand, Stride>(child));
}

TEST_CASE("a crashed train is back in the station once its wrecks are gone and the ride opens again")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = unfinished(&park);
    auto& r = park.world().registry;
    r.get<Attraction>(ride).testing = true;
    CHECK(park.run_until([&] { return r.all_of<Wrecks>(ride); }, 30));
    const auto& wrecks = r.get<Wrecks>(ride);
    CHECK(park.run_until([&] { return wrecks.trains[0].empty(); }, 30));
    park.run_seconds(5);
    CHECK(r.get<Trains>(ride).trains[0].crashed); // Still off the track while the ride stays closed
    r.get<Attraction>(ride).testing = true;
    park.run(1);
    const Coaster& train = r.get<Trains>(ride).trains[0];
    CHECK_FALSE(train.crashed);
    CHECK(train.travelled < 1);
}

TEST_CASE("a ghost train's crash flies its wrecks but hurts no one, closes nothing and is not counted")
{
    Sandbox park;
    park.world().tumbling = false; // Wrecks on simple arcs, which can be moved by hand
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = unfinished(&park);
    auto& r = park.world().registry;
    r.get<Attraction>(ride).testing = true;
    r.get<Trains>(ride).trains[0].ghost = true;
    const auto near = park.guest({ 3, 0 });
    CHECK(park.run_until([&] { return r.all_of<Wrecks>(ride); }, 30));
    const auto& wrecks = r.get<Wrecks>(ride);
    REQUIRE(wrecks.trains.size() == 1);
    CHECK(wrecks.trains[0].size() == 2);
    CHECK(wrecks.trains[0][0].velocity.x > 4);
    CHECK(wrecks.trains[0][0].ghost);
    CHECK(wrecks.crashes == 0);
    CHECK(wrecks.dangers == 0);
    CHECK(wrecks.injured == 0);
    CHECK_FALSE(wrecks.since.has_value());
    CHECK(r.get<Attraction>(ride).testing);
    CHECK_FALSE(thought(&r, near, ThoughtKind::Disaster));
    // Right by a wreck as it blows up, and still standing.
    Wreck& wreck = r.get<Wrecks>(ride).trains[0][0];
    for (i32 i = 0; i < 200 && wreck.state == WreckState::Flying; ++i)
    {
        wreck.at.x = r.get<Pose>(near).position.x;
        wreck.at.z = r.get<Pose>(near).position.z;
        park.run(1);
    }
    CHECK(wreck.state == WreckState::Burning);
    CHECK_FALSE(thought(&r, near, ThoughtKind::BeenInjured));
    // Once its wrecks are gone, it sets off from the station again.
    CHECK(park.run_until([&] { return wrecks.trains[0].empty(); }, 30));
    park.run(1);
    CHECK_FALSE(r.get<Trains>(ride).trains[0].crashed);
}

TEST_CASE("the park forgets a crash after a while")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Looper", { 4, 0 }, 100);
    auto& r = park.world().registry;
    r.emplace<Wrecks>(ride, Wrecks { .since = rct3::units::Seconds { builtin_crash_tuning().forgotten.value - 2 } });
    park.run_seconds(1);
    REQUIRE(r.get<Wrecks>(ride).since.has_value());
    CHECK(r.get<Wrecks>(ride).since->value > 0);
    park.run_seconds(2);
    CHECK_FALSE(r.get<Wrecks>(ride).since.has_value());
}

TEST_CASE("a guest on ground grown too steep slides down it along the ground, falls over, then gets up and walks to a path")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    auto& r = park.world().registry;
    const auto g = park.guest({ 1, 0 }, { .nausea = 0.7f }); // Too queasy to queue for a ride, so on foot
    // The ground falls away along +x from just behind them, then levels out four units on.
    const f32 x0 = r.get<Pose>(g).position.x;
    r.ctx().insert_or_assign(WreckSurroundings { .ground = [x0](glm::vec2 p) { return -0.8f * std::clamp(p.x - x0 + 1, 0.0f, 5.0f); } });
    REQUIRE(slide(&park.world(), g));
    REQUIRE(r.all_of<Dropped>(g));
    CHECK(r.get<Dropped>(g).sliding);
    CHECK_FALSE(r.any_of<Errand, Stride>(g));
    CHECK(park.run_until([&] { return !r.get<Dropped>(g).sliding; }, 20));
    CHECK(r.get<Pose>(g).position.x > x0 + 3); // Down the slope
    CHECK(r.get<Pose>(g).position.y == doctest::Approx(-4.0f));
    REQUIRE(r.all_of<Gesture>(g));
    CHECK(r.get<Gesture>(g).kind == GestureKind::Down);
    CHECK(park.run_until([&] { return !r.all_of<Dropped>(g); }, 60));
    CHECK(r.all_of<Errand, Stride>(g));
}
