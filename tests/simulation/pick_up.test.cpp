// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "simulation/animals.hpp"
#include "simulation/components.hpp"
#include "simulation/holding.hpp"
#include "simulation/parties.hpp"
#include "simulation/rides.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/systems.hpp"

#include <algorithm>
#include <cstdint>
#include <doctest/doctest.h>

using namespace rct3::simulation;

TEST_CASE("a guest picked up out of a queue leaves it, and those behind move up")
{
    Sandbox park;
    park.path({ 0, 0 }, { 2, 0 });
    park.queue({ 3, 0 }, { 6, 0 });
    const auto ride = park.flat_ride("Spinner", { 6, 0 }, 0, { .capacity = 1, .cycle_seconds = 60, .line = { { 6, 0 }, { 5, 0 }, { 4, 0 }, { 3, 0 } } });
    auto& r = park.world().registry;
    std::vector<entt::entity> guests;
    for (i32 i = 0; i < 3; ++i)
    {
        guests.push_back(park.guest({ 2, 0 }));
        r.get<Errand>(guests.back()) = { ErrandKind::Heading, ride, 0 };
    }
    CHECK(park.run_until([&] { return r.get<CycleRide>(ride).queue.size() == 2; }, 60));
    const entt::entity held = r.get<CycleRide>(ride).queue.front();
    REQUIRE(pick_up(&park.world(), held));
    CHECK(r.all_of<Held>(held));
    CHECK_FALSE(r.any_of<Errand, Stride>(held));
    const auto& queue = r.get<CycleRide>(ride).queue;
    CHECK(std::ranges::find(queue, held) == queue.end());
    CHECK(queue.size() == 1);
    park.run_seconds(5); // The ride goes on without them
    CHECK(r.all_of<Held>(held));
}

TEST_CASE("a guest picked up out of a later station's queue leaves that queue")
{
    Sandbox park;
    park.path({ 0, 0 }, { 2, 0 });
    const auto ride = park.flat_ride("Spinner", { 2, 0 }, 0, { .capacity = 1, .cycle_seconds = 60 });
    auto& r = park.world().registry;
    auto& cycle = r.get<CycleRide>(ride);
    cycle.stops.emplace_back();
    const auto guest = park.guest({ 0, 0 });
    r.get<Errand>(guest) = { .kind = ErrandKind::Queueing, .target = ride, .station = 1 };
    cycle.stops[0].queue.push_back(guest);
    REQUIRE(pick_up(&park.world(), guest));
    CHECK(r.get<CycleRide>(ride).stops[0].queue.empty());
    park.run_seconds(2); // The ride goes on without them
    CHECK(r.all_of<Held>(guest));
}

TEST_CASE("a rider cannot be picked up, and a guest picked up thinks of it")
{
    Sandbox park;
    park.path({ 0, 0 }, { 2, 0 });
    const auto ride = park.flat_ride("Spinner", { 2, 0 }, 0, { .capacity = 4, .cycle_seconds = 60 });
    auto& r = park.world().registry;
    const auto rider = park.guest({ 2, 0 });
    r.get<Errand>(rider) = { ErrandKind::Heading, ride, 0 };
    CHECK(park.run_until([&] { return r.get<Errand>(rider).kind == ErrandKind::Riding; }, 20));
    CHECK_FALSE(pick_up(&park.world(), rider));
    CHECK_FALSE(r.all_of<Held>(rider));

    const auto walker = park.guest({ 0, 0 });
    REQUIRE(pick_up(&park.world(), walker));
    CHECK_FALSE(pick_up(&park.world(), walker)); // Held already
    const auto kind = r.get<Thoughts>(walker).recent.front().kind;
    CHECK((kind == ThoughtKind::PickedUpHappy || kind == ThoughtKind::PickedUpNeutral || kind == ThoughtKind::PickedUpSad));
    CHECK(r.get<Held>(walker).height.value >= 3);
}

TEST_CASE("a party member picked up or sliding away stays in the party, which waits for them, and they walk back to it")
{
    for (const bool held : { true, false })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 8, 0 });
        const auto a = park.guest({ 0, 0 });
        const auto b = park.guest({ 0, 0 });
        const auto c = park.guest({ 0, 0 });
        const auto members = std::vector<entt::entity> { a, b, c };
        const auto party = park.party(&members);
        auto& r = park.world().registry;
        park.run(2);
        REQUIRE((held ? pick_up(&park.world(), c) : slide(&park.world(), c)));
        CHECK(r.get<Party>(party).members == std::vector<entt::entity> { a, b });
        CHECK(r.get<Party>(party).away == std::vector<entt::entity> { c });
        CHECK_FALSE(r.any_of<Member>(c));
        park.run_seconds(3);
        CHECK(r.get<Errand>(a).kind == ErrandKind::Waiting);
        CHECK(r.get<Errand>(b).kind == ErrandKind::Waiting);
        if (held)
        {
            const glm::vec3 ground = park.world().paths.centre(*park.world().paths.nearest({ 30, 0, 1 }));
            r.get<Pose>(c).position = ground + glm::vec3 { 0, r.get<Held>(c).height.value, 0 };
            REQUIRE(let_go(&park.world(), c, ground));
        }
        CHECK(park.run_until([&] { return r.all_of<Member>(c); }, 60));
        CHECK(r.get<Party>(party).away.empty());
        // Together on one tile, then on again behind the leader.
        CHECK(park.run_until([&] { return r.get<Errand>(c).kind == ErrandKind::Following; }, 120));
        CHECK(r.get<Stride>(c).to == r.get<Stride>(a).to);
    }
}

TEST_CASE("a party's leader picked up hands the lead to the next, whom the rest wait with, and comes back to follow")
{
    Sandbox park;
    park.path({ 0, 0 }, { 8, 0 });
    const auto a = park.guest({ 0, 0 });
    const auto b = park.guest({ 0, 0 });
    const auto members = std::vector<entt::entity> { a, b };
    const auto party = park.party(&members);
    auto& r = park.world().registry;
    REQUIRE(pick_up(&park.world(), a));
    REQUIRE(r.valid(party));
    CHECK(r.get<Party>(party).leader == b);
    CHECK(r.get<Party>(party).members == std::vector<entt::entity> { b });
    park.run_seconds(30); // Waiting, not going on alone
    CHECK(r.get<Errand>(b).kind == ErrandKind::Waiting);
    const glm::vec3 ground = park.world().paths.centre(*park.world().paths.nearest({ 30, 0, 1 }));
    REQUIRE(let_go(&park.world(), a, ground));
    CHECK(park.run_until([&] { return r.all_of<Member>(a) && r.get<Errand>(a).kind == ErrandKind::Following; }, 120));
    CHECK(r.get<Party>(party).leader == b);
}

TEST_CASE("a person let go of falls to the ground and walks on from the nearest path")
{
    for (const bool on_path : { true, false })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 4, 0 });
        auto& r = park.world().registry;
        const auto g = park.guest({ 0, 0 });
        REQUIRE(pick_up(&park.world(), g));
        // Hung over the spot, as the player holds them.
        const glm::vec3 ground = on_path ? park.world().paths.centre(*park.world().paths.nearest({ 9, 0, 1 })) : park.world().paths.centre(*park.world().paths.nearest({ 9, 0, 1 })) + glm::vec3 { 0, 0, 12 };
        r.get<Pose>(g).position = ground + glm::vec3 { 0, r.get<Held>(g).height.value, 0 };
        REQUIRE(let_go(&park.world(), g, ground));
        CHECK(r.all_of<Dropped>(g));
        park.run(2);
        CHECK(r.get<Pose>(g).position.y > ground.y); // Still falling
        CHECK(park.run_until([&] { return r.all_of<Errand, Stride>(g); }, 30));
        CHECK_FALSE(r.any_of<Held, Dropped>(g));
        const NodeId at = r.get<Stride>(g).from;
        CHECK(at == *park.world().paths.nearest({ 9, 0, 1 }));
        park.run_seconds(10);
        CHECK(park.world().paths.nearest(r.get<Pose>(g).position).has_value()); // Walking the paths again
    }
}

TEST_CASE("a mechanic picked up drops their job, and another is sent")
{
    Sandbox park;
    park.path({ 0, 0 }, { 8, 0 });
    const auto ride = park.flat_ride("Spinner", { 8, 0 }, 0);
    auto& r = park.world().registry;
    r.emplace_or_replace<Upkeep>(ride, Upkeep { .broken = true });
    const auto first = park.staff(StaffRole::Mechanic, { 0, 0 });
    const auto second = park.staff(StaffRole::Mechanic, { 0, 0 });
    CHECK(park.run_until([&] { return r.get<Upkeep>(ride).mechanic != entt::null; }, 30));
    const entt::entity sent = r.get<Upkeep>(ride).mechanic;
    REQUIRE(pick_up(&park.world(), sent));
    CHECK(r.get<Staff>(sent).ride == entt::null);
    CHECK(park.run_until([&] { return r.get<Upkeep>(ride).mechanic == (sent == first ? second : first); }, 30));
}

TEST_CASE("a hire given back goes to the walkway staff may use nearest the park's entrance")
{
    Sandbox park;
    park.path({ 0, 0 }, { 5, 0 });
    SimWorld& world = park.world();
    CHECK_FALSE(entrance_drop(&world)); // No entrance
    const NodeId gate = *world.paths.find({ 0, 0, 0 });
    world.registry.emplace<ParkGate>(world.registry.create(), gate);
    world.paths.keep_staff_off(gate, true); // Under the entrance
    const auto drop = entrance_drop(&world);
    REQUIRE(drop);
    CHECK(*drop == world.paths.centre(*world.paths.find({ 1, 0, 0 })));
}

TEST_CASE("a guest let go on open ground runs from the animal that frightened them, and back to the paths after")
{
    Sandbox park;
    park.path({ 0, 0 }, { 8, 0 });
    const auto guest = park.guest({ 0, 0 });
    auto& r = park.world().registry;
    park.run(2);
    REQUIRE(pick_up(&park.world(), guest));
    const glm::vec3 ground = park.world().paths.centre(*park.world().paths.nearest({ 0, 0, 0 })) + glm::vec3 { 0, 0, 12 };
    r.get<Pose>(guest).position = ground;
    REQUIRE(let_go(&park.world(), guest, ground));
    const glm::vec2 lion { ground.x + 3, ground.z };
    r.get<Dropped>(guest).fled = lion;
    r.get<Dropped>(guest).fleeing = kAnimalRates.scared;
    const auto away = [&] { return glm::distance(glm::vec2 { r.get<Pose>(guest).position.x, r.get<Pose>(guest).position.z }, lion); };
    park.run_seconds(2);
    CHECK(away() > 6);
    // Frightened no more, they go back to the paths.
    CHECK(park.run_until([&] { return !r.all_of<Dropped>(guest); }, 120));
}

TEST_CASE("a guest let go beside an escaped lion outruns it as it walks their way")
{
    Sandbox park;
    park.path({ 0, 0 }, { 8, 0 });
    const auto guest = park.guest({ 0, 0 });
    auto& r = park.world().registry;
    park.run(2);
    REQUIRE(pick_up(&park.world(), guest));
    const glm::vec3 ground = park.world().paths.centre(*park.world().paths.nearest({ 0, 0, 0 })) + glm::vec3 { 0, 0, 12 };
    r.get<Pose>(guest).position = ground;
    REQUIRE(let_go(&park.world(), guest, ground));
    // Two tiles off, strolling straight at the guest and on past them.
    const Animal lion { .species = "Lion", .adult = true, .male = true, .escaped = true };
    const entt::entity animal = add_animal(&park.world(), &lion, ground - glm::vec3 { 0, 0, 8 });
    r.get<Animal>(animal).job = AnimalJob::Strolling; // Out of its crate
    r.get<Animal>(animal).goal = ground + glm::vec3 { 0, 0, 40 };
    r.emplace<Danger>(animal, Danger { .by_age = { 3, 3, 3, 3 } });
    const AnimalGround open { .height = [](glm::vec2) { return 0.0f; }, .enclosure = [](glm::vec2) { return std::optional<i32> { }; } };
    park::ParkMessages messages;
    const auto apart = [&] {
        const glm::vec3 a = r.get<Pose>(guest).position;
        const glm::vec3 b = r.get<Pose>(animal).position;
        return glm::distance(glm::vec2 { a.x, a.z }, glm::vec2 { b.x, b.z });
    };
    const f32 near = apart();
    // Running at more than twice their walk, they gain on its walk by over a tile within four seconds.
    for (i32 tick = 0; tick < 16; ++tick)
    {
        step_animals(&park.world(), &open, { kTickSeconds }, &messages);
        park.run(1);
    }
    CHECK(r.get<Animal>(animal).job == AnimalJob::Strolling);
    CHECK(apart() > near + 4);
}
