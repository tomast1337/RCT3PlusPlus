// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/balloons.hpp"

#include "core/types.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/sim_world.hpp"
#include "simulation/systems.hpp"

#include <doctest/doctest.h>
#include <optional>

using namespace rct3;
using namespace rct3::simulation;

namespace
{
    /// A guest wandering the paths at `at`.
    entt::entity guest(SimWorld* world, glm::vec3 at)
    {
        entt::registry& r = world->registry;
        const entt::entity g = r.create();
        r.emplace<Visitor>(g);
        r.emplace<Errand>(g, Errand { .kind = ErrandKind::Wandering });
        r.emplace<Pose>(g, Pose { .position = at, .was = at });
        r.emplace<Dice>(g, Dice { .state = random::stream({ 7 }, random::RandomStream::Gameplay) });
        return g;
    }

    void run(SimWorld* world, f32 seconds)
    {
        std::optional<profiling::Scope> phase;
        for (f32 t = 0; t < seconds; t += kTickSeconds)
            step_balloons(world, &phase);
    }
} // namespace

TEST_CASE("the built-in balloon values are all set, and a file replaces only those it gives")
{
    const BalloonTuning& k = builtin_balloon_tuning();
    CHECK(k.letting_go.value > 0);
    CHECK(k.rise.value > 0);
    CHECK(k.gone.value > 0);
    CHECK(k.hand.value > 0);

    const auto over = parse_balloon_tuning(R"({ "rise": { "value": 3, "unit": "metres a second" } })", &k);
    REQUIRE(over);
    CHECK(over->rise.value == doctest::Approx(3));
    CHECK(over->gone.value == doctest::Approx(k.gone.value));
    CHECK(over->letting_go.value == doctest::Approx(k.letting_go.value));

    CHECK_FALSE(parse_balloon_tuning(R"({ "rise": 3 })", &k));
    CHECK_FALSE(parse_balloon_tuning("[1]", &k));
}

TEST_CASE("a guest lets their balloon go, and it floats up till it is gone")
{
    SimWorld world;
    world.balloons.letting_go = units::Frequency::every({ kTickSeconds }); // Every tick, for the test
    const entt::entity g = guest(&world, { 4, 0, 6 });
    world.registry.emplace<Balloon>(g, Balloon { .symbol = "Balloon:cid", .colour = 11 });

    run(&world, kTickSeconds);
    CHECK_FALSE(world.registry.all_of<Balloon>(g));
    const auto loose = world.registry.view<const LooseBalloon, const Pose>();
    REQUIRE(loose.size_hint() == 1);
    const entt::entity e = *loose.begin();
    CHECK(world.registry.get<LooseBalloon>(e).symbol == "Balloon:cid");
    CHECK(world.registry.get<LooseBalloon>(e).colour == 11);
    const f32 from = world.registry.get<Pose>(e).position.y;
    CHECK(from > 0);

    run(&world, 2);
    CHECK(world.registry.get<Pose>(e).position.y > from);

    const BalloonTuning& k = world.balloons;
    run(&world, k.gone.value / k.rise.value + 1);
    CHECK_FALSE(world.registry.valid(e));
}

TEST_CASE("guests without balloons draw nothing from their dice")
{
    SimWorld world;
    const entt::entity g = guest(&world, { 0, 0, 0 });
    const auto before = world.registry.get<Dice>(g).state;
    run(&world, 60);
    CHECK(world.registry.get<Dice>(g).state == before);
}

TEST_CASE("popping a loose balloon takes it away and turns the guests near it to look")
{
    SimWorld world;
    const entt::entity holder = guest(&world, { 0, 0, 0 });
    const entt::entity near = guest(&world, { 2, 0, 0 });
    const entt::entity far = guest(&world, { 200, 0, 0 });
    world.registry.emplace<Balloon>(holder, Balloon { .symbol = "CrocodileBalloon:cid" });
    const auto balloon = let_balloon_go(&world, holder);
    REQUIRE(balloon);

    CHECK(pop_balloon(&world, *balloon));
    CHECK_FALSE(world.registry.valid(*balloon));
    CHECK(world.registry.all_of<Gesture>(near));
    CHECK_FALSE(world.registry.all_of<Gesture>(far));
    CHECK_FALSE(pop_balloon(&world, *balloon));
    CHECK_FALSE(pop_balloon(&world, near));
}
