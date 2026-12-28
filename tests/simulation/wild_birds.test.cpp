// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/wild_birds.hpp"

#include "assets/embedded_files.hpp"
#include "config/json_text.hpp"
#include "core/types.hpp"
#include "simulation/guests.hpp"

#include <algorithm>
#include <cstdint>
#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::simulation;

namespace
{
    constexpr units::Seconds kStep { 0.25f };

    /// Flat ground over a 200 square park, with a lake across it from x 80 to 120, so every flock crossing the
    /// park passes over it.
    BirdGround pond_park()
    {
        const auto in_pond = [](glm::vec2 p) { return p.x >= 80 && p.x <= 120 && p.y >= -300 && p.y <= 500; };
        return {
            .height = [](glm::vec2) { return 0.0f; },
            .water = [=](glm::vec2 p) -> std::optional<f32> { return in_pond(p) ? std::optional { -0.5f } : std::nullopt; },
            .water_spot = [](random::RandomState& dice) -> std::optional<glm::vec2> { return glm::vec2 { static_cast<f32>(random::between(&dice, 82.0, 118.0)), static_cast<f32>(random::between(&dice, 82.0, 118.0)) }; },
            .low = { 0, 0 },
            .high = { 200, 200 },
        };
    }

    void run(SimWorld* world, const BirdGround* ground, f32 seconds)
    {
        for (f32 t = 0; t < seconds; t += kStep.value)
            step_wild_birds(world, ground, kStep);
    }

    bool all_in(SimWorld* world, BirdJob job)
    {
        const auto view = world->registry.view<const WildBird>();
        return std::ranges::all_of(view, [&](entt::entity e) { return view.get<const WildBird>(e).job == job; });
    }
} // namespace

TEST_CASE("a flock of ducks comes down on the lake it flies over and stays on it")
{
    SimWorld world;
    const BirdGround ground = pond_park();
    world.registry.ctx().emplace<WildBirds>(WildBirds { .dice = random::seeded({ 3 }), .automatic = false });
    REQUIRE(add_ducks(&world, &ground, 12) == 12);
    run(&world, &ground, 160);
    CHECK(world.registry.view<WildBird>().size() == 12);
    CHECK(all_in(&world, BirdJob::Resting));
    for (i32 i = 0; i < 40; ++i)
    {
        run(&world, &ground, 1);
        // Whenever it is down, a duck is over the pond; in the air on the way off it need not be.
        for (const auto [e, bird, pose] : world.registry.view<const WildBird, const Pose>().each())
            if (bird.job == BirdJob::Resting)
                CHECK(ground.water({ pose.position.x, pose.position.z }).has_value());
    }
}

TEST_CASE("ducks on the water keep together")
{
    SimWorld world;
    const BirdGround ground = pond_park();
    world.registry.ctx().emplace<WildBirds>(WildBirds { .dice = random::seeded({ 4 }), .automatic = false });
    add_ducks(&world, &ground, 10);
    run(&world, &ground, 160);
    glm::vec2 sum { 0.0f };
    for (const auto [e, pose] : world.registry.view<const Pose>().each())
        sum += glm::vec2 { pose.position.x, pose.position.z };
    const glm::vec2 middle = sum / 10.0f;
    for (const auto [e, pose] : world.registry.view<const Pose>().each())
        CHECK(glm::distance(middle, { pose.position.x, pose.position.z }) < 12.0f);
}

TEST_CASE("ducks on the water stay with a guest close by")
{
    SimWorld world;
    const BirdGround ground = pond_park();
    world.registry.ctx().emplace<WildBirds>(WildBirds { .dice = random::seeded({ 5 }), .automatic = false });
    add_ducks(&world, &ground, 8);
    run(&world, &ground, 160);
    REQUIRE(all_in(&world, BirdJob::Resting));
    glm::vec2 where { 0.0f };
    for (const auto [e, pose] : world.registry.view<const Pose>().each())
        where = { pose.position.x, pose.position.z };
    const entt::entity guest = world.registry.create();
    world.registry.emplace<Visitor>(guest);
    world.registry.emplace<Pose>(guest, Pose { .position = { where.x + 2, 0, where.y } });
    run(&world, &ground, 3);
    CHECK(all_in(&world, BirdJob::Resting));
}

TEST_CASE("a flock that is done on the water leaves the park")
{
    SimWorld world;
    const BirdGround ground = pond_park();
    world.registry.ctx().emplace<WildBirds>(WildBirds { .dice = random::seeded({ 6 }), .automatic = false });
    add_ducks(&world, &ground, 6);
    run(&world, &ground, 160);
    REQUIRE(all_in(&world, BirdJob::Resting));
    run(&world, &ground, 400);
    CHECK(world.registry.view<WildBird>().empty());
}

TEST_CASE("a flock crosses a park without water and leaves it")
{
    SimWorld world;
    BirdGround ground = pond_park();
    ground.water = nullptr;
    ground.water_spot = nullptr;
    world.registry.ctx().emplace<WildBirds>(WildBirds { .dice = random::seeded({ 8 }), .automatic = false });
    REQUIRE(add_ducks(&world, &ground, 9) == 9);
    bool over_park = false;
    for (i32 i = 0; i < 400 && !world.registry.view<WildBird>().empty(); ++i)
    {
        run(&world, &ground, 1);
        CHECK(all_in(&world, BirdJob::Flying));
        for (const auto [e, pose] : world.registry.view<const Pose>().each())
            over_park |= pose.position.x > 0 && pose.position.x < 200;
    }
    CHECK(over_park);
    CHECK(world.registry.view<WildBird>().empty());
}

TEST_CASE("ducks wear the colourings the rates allow")
{
    SimWorld world;
    const BirdGround ground = pond_park();
    world.registry.ctx().emplace<WildBirds>(WildBirds { .dice = random::seeded({ 9 }), .automatic = false });
    world.bird_rates.palette_least = 2;
    add_ducks(&world, &ground, 17);
    for (const auto [e, bird] : world.registry.view<const WildBird>().each())
        CHECK(bird.palette >= 2);
}

TEST_CASE("the built-in wild life file sets every rate, and a file may set only some")
{
    // Each rate the program reads is in the shipped file, so it can be changed there.
    const auto file = assets::embedded_file("simulation/wild_life.json");
    REQUIRE(file);
    const auto root = config::parse_json_object(assets::as_text(*file));
    REQUIRE(root);
    BirdRates rates;
    each_bird_rate(&rates, [&](std::string_view section, std::string_view name, auto*) {
        INFO(section, ".", name);
        CHECK((root->contains(section) && (*root)[std::string(section)].contains(name)));
    });
    const auto some = parse_bird_rates(R"({ "ducks": { "flight": { "value": 7, "unit": "metres a second" }, "flock_most": 20 } })");
    REQUIRE(some);
    CHECK(some->flight.value == doctest::Approx(7));
    CHECK(some->flock_most == 20);
    CHECK(some->flock_least == BirdRates { }.flock_least);
    CHECK_FALSE(parse_bird_rates("[]"));
    CHECK_FALSE(parse_bird_rates(R"({ "gulls": { "visits": "many" } })"));
}

TEST_CASE("a gull comes down at litter and then goes")
{
    SimWorld world;
    const BirdGround ground = pond_park();
    world.registry.ctx().emplace<WildBirds>(WildBirds { .dice = random::seeded({ 7 }), .automatic = false });
    add_gulls(&world, &ground, 3);
    CHECK(world.registry.view<WildBird>().size() == 3);
    run(&world, &ground, 600);
    CHECK(world.registry.view<WildBird>().empty());
    add_gulls(&world, &ground, 2);
    CHECK(remove_wild_birds(&world) == 2);
}
