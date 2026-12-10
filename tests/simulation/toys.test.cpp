// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/toys.hpp"

#include "core/types.hpp"
#include "simulation/animals.hpp"
#include "simulation/components.hpp"
#include "simulation/park/messages.hpp"

#include <doctest/doctest.h>
#include <optional>

using namespace rct3;
using namespace rct3::simulation;

namespace
{
    /// Flat open ground, all of it enclosure 0 between (0, 0) and (20, 20).
    AnimalGround pen()
    {
        return {
            .height = [](glm::vec2) { return 0.0f; },
            .enclosure = [](glm::vec2 p) -> std::optional<i32> {
                if (p.x < 0 || p.y < 0 || p.x >= 20 || p.y >= 20)
                    return std::nullopt;
                return 0;
            },
        };
    }

    /// An animal standing about at `at` in enclosure 0.
    entt::entity animal(SimWorld* world, glm::vec3 at)
    {
        const Animal zed { .species = "Zebra", .name = "Zed", .adult = true, .male = true };
        const entt::entity e = add_animal(world, &zed, at);
        Animal& a = world->registry.get<Animal>(e);
        a.job = AnimalJob::Idle;
        a.enclosure = 0;
        a.health = { 0.5f };
        return e;
    }

    /// Runs the animals and toys for `seconds`.
    void run(SimWorld* world, const AnimalGround* ground, f32 seconds)
    {
        simulation::park::ParkMessages messages;
        for (f32 t = 0; t < seconds; t += 0.25f)
        {
            step_toys(world, ground, { 0.25f });
            (void)step_animals(world, ground, { 0.25f }, &messages);
        }
    }
} // namespace

TEST_CASE("a toy suits animals by diet and strength, and an ice block for one diet is food")
{
    SimWorld world;
    const entt::entity grazer = animal(&world, { 5, 0, 5 });
    const entt::entity cat = animal(&world, { 6, 0, 6 });
    world.registry.emplace<Hunter>(cat);
    world.registry.emplace<Danger>(cat, Danger { .by_age = { 3, 3, 1, 1 } });
    const Toy ball { };
    const Toy mango { .fit = { .plant_eaters = true } };
    const Toy box { .fit = { .meat_eaters = true, .strong = true } };
    CHECK(suits(&world.registry, grazer, &ball));
    CHECK(suits(&world.registry, cat, &ball));
    CHECK(suits(&world.registry, grazer, &mango));
    CHECK_FALSE(suits(&world.registry, cat, &mango));
    CHECK_FALSE(suits(&world.registry, grazer, &box));
    CHECK(suits(&world.registry, cat, &box));
    world.registry.get<Animal>(cat).adult = false; // A young one is not strong enough
    CHECK_FALSE(suits(&world.registry, cat, &box));
    CHECK(edible(&mango));
    CHECK_FALSE(edible(&ball));
    CHECK_FALSE(edible(&box));
}

TEST_CASE("an animal called by a toy goes to it, hits it about for its health, and wears it through")
{
    SimWorld world;
    const AnimalGround ground = pen();
    const entt::entity zebra = animal(&world, { 5, 0, 5 });
    const Toy ball_toy { .wear = { 0.25f }, .enclosure = 0 };
    const entt::entity ball = add_toy(&world, &ball_toy, { 8, 0, 5 });
    run(&world, &ground, 0.25f);
    CHECK(world.registry.get<Animal>(zebra).job == AnimalJob::PlayingWithToy);
    CHECK(world.registry.get<Toy>(ball).player == zebra);
    run(&world, &ground, 10);
    CHECK(world.registry.get<Toy>(ball).condition.value < 1.0f);
    CHECK(world.registry.get<Animal>(zebra).health.value > 0.5f);
    // Called again and again as it stops, it wears the ball through in four hits.
    run(&world, &ground, 600);
    CHECK_FALSE(world.registry.valid(ball));
    CHECK(world.registry.get<Animal>(zebra).job != AnimalJob::PlayingWithToy);
}

TEST_CASE("a toy outside every enclosure, or one no animal there suits, calls nobody")
{
    SimWorld world;
    const AnimalGround ground = pen();
    const entt::entity zebra = animal(&world, { 5, 0, 5 });
    const Toy meat_toy { .fit = { .meat_eaters = true }, .wear = { 0.25f }, .enclosure = 0 };
    const entt::entity meat = add_toy(&world, &meat_toy, { 6, 0, 5 });
    const Toy lost_toy { .wear = { 0.25f } };
    const entt::entity lost = add_toy(&world, &lost_toy, { 30, 0, 30 });
    run(&world, &ground, 30);
    CHECK(world.registry.get<Toy>(meat).player == entt::null);
    CHECK(world.registry.get<Toy>(lost).player == entt::null);
    CHECK(world.registry.get<Toy>(meat).condition.value == doctest::Approx(1.0f));
    CHECK(world.registry.get<Animal>(zebra).job != AnimalJob::PlayingWithToy);
}

TEST_CASE("an ice block is bitten where it lies, which takes some of the animal's hunger")
{
    SimWorld world;
    const AnimalGround ground = pen();
    const entt::entity zebra = animal(&world, { 5, 0, 5 });
    world.registry.get<Animal>(zebra).hunger = { 0.4f };
    const Toy toy { .fit = { .plant_eaters = true }, .wear = { 0.1f }, .enclosure = 0 };
    const entt::entity mango = add_toy(&world, &toy, { 6, 0, 5 });
    run(&world, &ground, 10);
    CHECK(world.registry.get<Animal>(zebra).hunger.value < 0.4f);
    CHECK(world.registry.get<Toy>(mango).condition.value < 1.0f);
    CHECK(world.registry.get<Pose>(mango).position == glm::vec3 { 6, 0, 5 });
}

TEST_CASE("taken away, a toy sends the animal playing with it back to standing about")
{
    SimWorld world;
    const AnimalGround ground = pen();
    const entt::entity zebra = animal(&world, { 5, 0, 5 });
    const Toy ball_toy { .wear = { 0.25f }, .enclosure = 0 };
    const entt::entity ball = add_toy(&world, &ball_toy, { 8, 0, 5 });
    run(&world, &ground, 0.25f);
    REQUIRE(world.registry.get<Animal>(zebra).job == AnimalJob::PlayingWithToy);
    remove_toy(&world, ball);
    CHECK_FALSE(world.registry.valid(ball));
    CHECK(world.registry.get<Animal>(zebra).job == AnimalJob::Idle);
}
