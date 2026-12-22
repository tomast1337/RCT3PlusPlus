// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/fireworks.hpp"

#include "core/types.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/rides.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/systems.hpp"

#include <cmath>
#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::simulation;

namespace
{
    /// Fires `shots` from display 0 every tick until `g` stops to watch, for at most `seconds`; whether they did.
    bool watch_shots(Sandbox* park, entt::entity g, std::vector<ShowShot> shots, f32 seconds = 60)
    {
        auto& r = park->world().registry;
        return park->run_until(
            [&] {
                r.ctx().insert_or_assign(FireworkShow { .playing = { 0 }, .shots = shots });
                return r.all_of<FireworkWatcher>(g);
            },
            seconds);
    }

    /// Keeps display 0 playing, firing nothing, for `ticks`.
    void quiet(Sandbox* park, u32 ticks)
    {
        for (u32 i = 0; i < ticks; ++i)
        {
            park->world().registry.ctx().insert_or_assign(FireworkShow { .playing = { 0 } });
            park->run(1);
        }
    }
} // namespace

TEST_CASE("a shot near a guest now and then stops them to watch its display, facing it")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    const entt::entity g = park.guest({ 3, 0 });
    auto& r = park.world().registry;
    park.run(1);
    const glm::vec3 launcher { 30, 0, 60 };
    REQUIRE(watch_shots(&park, g, { { .at = launcher } }));
    CHECK(r.all_of<Linger>(g));
    CHECK(r.get<FireworkWatcher>(g).display == 0);
    const glm::vec3 at = r.get<Pose>(g).position;
    const f32 heading = r.get<Pose>(g).heading.value;
    CHECK(std::sin(heading) * (launcher.z - at.z) - std::cos(heading) * (launcher.x - at.x) == doctest::Approx(0).epsilon(1e-3));
    quiet(&park, 50);
    CHECK(r.all_of<FireworkWatcher>(g)); // Watching while the display goes on
}

TEST_CASE("guests far from every shot walk on")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    const entt::entity g = park.guest({ 3, 0 });
    park.run(1);
    CHECK_FALSE(watch_shots(&park, g, { { .at = { kShotReach.value * 2, 0, 0 } } }));
    // Reach is in a straight line: a shot high overhead is out of it too.
    const glm::vec3 at = park.world().registry.get<Pose>(g).position;
    CHECK_FALSE(watch_shots(&park, g, { { .at = at + glm::vec3 { 0, kShotReach.value * 1.1f, 0 } } }));
}

TEST_CASE("only a guest strolling or walking with their party stops for a shot")
{
    // Whether a guest kept at `kind` stops for shots fired every tick for a minute.
    const auto stops = [](ErrandKind kind) {
        Sandbox park;
        park.path({ 0, 0 }, { 6, 0 });
        const entt::entity g = park.guest({ 3, 0 });
        auto& r = park.world().registry;
        park.run(1);
        for (u32 i = 0; i < ticks(60); ++i)
        {
            r.get<Errand>(g).kind = kind;
            r.ctx().insert_or_assign(FireworkShow { .playing = { 0 }, .shots = { { .at = { 30, 0, 60 } } } });
            park.run(1);
            if (r.all_of<FireworkWatcher>(g))
                return true;
        }
        return false;
    };
    CHECK(stops(ErrandKind::Wandering));
    CHECK(stops(ErrandKind::Following));
    CHECK_FALSE(stops(ErrandKind::Heading));
    CHECK_FALSE(stops(ErrandKind::Waiting));
}

TEST_CASE("a party stops together for a shot")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    const entt::entity a = park.guest({ 2, 0 });
    const entt::entity b = park.guest({ 3, 0 });
    const entt::entity c = park.guest({ 4, 0 });
    const auto members = std::vector<entt::entity> { a, b, c };
    park.party(&members);
    auto& r = park.world().registry;
    park.run(1);
    REQUIRE(park.run_until(
        [&] {
            r.ctx().insert_or_assign(FireworkShow { .playing = { 0 }, .shots = { { .at = { 30, 0, 60 } } } });
            return r.all_of<FireworkWatcher>(a) || r.all_of<FireworkWatcher>(b) || r.all_of<FireworkWatcher>(c);
        },
        120));
    for (const entt::entity m : { a, b, c })
        CHECK(r.all_of<FireworkWatcher>(m));
}

TEST_CASE("watchers think of what they saw most of as their display ends, and the happy ones cheer")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    const entt::entity g = park.guest({ 3, 0 });
    auto& r = park.world().registry;
    park.run(1);
    REQUIRE(watch_shots(&park, g, { { .at = { 30, 0, 60 }, .sight = ShowSight::WaterJet } }));
    // Two jets to each firework from here on, one beyond their reach not counted.
    r.ctx().insert_or_assign(FireworkShow { .playing = { 0 }, .shots = { { .at = { 30, 0, 60 }, .sight = ShowSight::WaterJet }, { .at = { 30, 0, 50 }, .sight = ShowSight::WaterJet }, { .at = { 30, 0, 40 } }, { .at = { kShotReach.value * 3, 0, 0 }, .sight = ShowSight::Laser } } });
    park.run(1);
    const std::array<u16, 3> seen = r.get<FireworkWatcher>(g).seen;
    CHECK(seen[std::to_underlying(ShowSight::Firework)] == 1);
    CHECK(seen[std::to_underlying(ShowSight::Laser)] == 0);
    CHECK(seen[std::to_underlying(ShowSight::WaterJet)] >= 3);

    SUBCASE("happy")
    {
        r.get<Mood>(g).happiness.value = 0.9f;
        const f32 before = r.get<Mood>(g).happiness.value;
        r.ctx().insert_or_assign(FireworkShow { .ended = { 0 } });
        park.run(1);
        CHECK_FALSE(r.all_of<FireworkWatcher>(g));
        CHECK_FALSE(r.all_of<Linger>(g));
        CHECK(r.get<Gesture>(g).kind == GestureKind::Cheer);
        CHECK(r.get<Mood>(g).happiness.value == doctest::Approx(before).epsilon(0.02)); // The show itself lifts no one
        const auto& recent = r.get<Thoughts>(g).recent;
        REQUIRE_FALSE(recent.empty());
        CHECK(recent.front().kind == ThoughtKind::WaterShowGood);
    }
    SUBCASE("glum")
    {
        r.get<Mood>(g).happiness.value = 0.3f;
        r.ctx().insert_or_assign(FireworkShow { .ended = { 0 } });
        park.run(1);
        CHECK_FALSE(r.all_of<FireworkWatcher>(g));
        CHECK_FALSE(r.all_of<Gesture>(g));
        CHECK(r.get<Thoughts>(g).recent.front().kind == ThoughtKind::WaterShowGood);
    }
}

TEST_CASE("a display cut short leaves its watchers standing a few seconds, then let down")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    const entt::entity g = park.guest({ 3, 0 });
    auto& r = park.world().registry;
    park.run(1);
    REQUIRE(watch_shots(&park, g, { { .at = { 30, 0, 60 } } }));
    r.ctx().erase<FireworkShow>();
    park.run(ticks(kLetDownLeast.value) - 1);
    CHECK(r.all_of<FireworkWatcher, Linger>(g));
    park.run(ticks(kLetDownMost.value - kLetDownLeast.value) + 2);
    CHECK_FALSE(r.all_of<FireworkWatcher>(g));
    CHECK_FALSE(r.all_of<Linger>(g));
    const auto& recent = r.get<Thoughts>(g).recent;
    REQUIRE_FALSE(recent.empty());
    CHECK(recent.front().kind == ThoughtKind::BoringFireworks);
}

TEST_CASE("guests passing a stage watch its show while it runs and walk on cheered and lifted")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    const entt::entity g = park.guest({ 3, 0 });
    const entt::entity stage = park.flat_ride("Stage", { 0, 0 }, 0);
    auto& r = park.world().registry;
    r.get<Attraction>(stage).open = false; // Watched from the path, not ridden
    r.emplace<Stage>(stage, Stage { .centre = { 30, 0, 20 } });
    park.run(1);
    r.get<Mood>(g).happiness.value = 0.5f;
    park.run(1);
    CHECK_FALSE(r.all_of<FireworkWatcher>(g)); // Between shows nothing goes on

    r.get<CycleRide>(stage).phase = RidePhase::Running;
    park.run(1);
    REQUIRE(r.all_of<FireworkWatcher, Linger>(g));
    CHECK(r.get<FireworkWatcher>(g).stage == stage);
    const f32 before = r.get<Mood>(g).happiness.value;
    park.run(5);
    CHECK(r.all_of<FireworkWatcher>(g)); // Still on

    r.get<CycleRide>(stage).phase = RidePhase::Loading;
    park.run(1);
    CHECK_FALSE(r.all_of<FireworkWatcher>(g));
    CHECK_FALSE(r.all_of<Linger>(g));
    CHECK(r.get<Gesture>(g).kind == GestureKind::Cheer);
    CHECK(r.get<Mood>(g).happiness.value - before == doctest::Approx(kStageLift.value).epsilon(0.2));
    const auto& recent = r.get<Thoughts>(g).recent;
    REQUIRE_FALSE(recent.empty());
    CHECK(recent.front().kind == ThoughtKind::GreatEntertainer);
    CHECK(recent.front().about == stage);
}

TEST_CASE("guests far from a stage walk on past its show")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    const entt::entity g = park.guest({ 3, 0 });
    const entt::entity stage = park.flat_ride("Stage", { 0, 0 }, 0);
    auto& r = park.world().registry;
    r.get<Attraction>(stage).open = false;
    r.emplace<Stage>(stage, Stage { .centre = { kStageReach.value * 3, 0, 0 } });
    park.run(1);
    r.get<CycleRide>(stage).phase = RidePhase::Running;
    park.run(1);
    CHECK_FALSE(r.all_of<FireworkWatcher>(g));
}
