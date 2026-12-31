// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/animals.hpp"

#include "core/types.hpp"
#include "save/model/park.hpp"
#include "simulation/animal_care.hpp"
#include "simulation/animal_looks.hpp"
#include "simulation/components.hpp"
#include "simulation/day_clock.hpp"
#include "simulation/guests.hpp"
#include "simulation/name_cheats.hpp"
#include "simulation/park/state.hpp"
#include "simulation/staff/patrol.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <doctest/doctest.h>
#include <format>
#include <numbers>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace rct3;
using namespace rct3::simulation;
using namespace rct3::simulation::park;

namespace
{
    /// Flat ground, one unit to a tile: enclosure 0 the square from (0, 0) to (4, 4), enclosure 1 from (10, 0)
    /// to (14, 4).
    AnimalGround two_pens()
    {
        return {
            .height = [](glm::vec2) { return 0.0f; },
            .enclosure = [](glm::vec2 p) -> std::optional<i32> {
                if (p.y < 0 || p.y >= 4)
                    return std::nullopt;
                if (p.x >= 0 && p.x < 4)
                    return 0;
                if (p.x >= 10 && p.x < 14)
                    return 1;
                return std::nullopt;
            },
            .somewhere = [](std::optional<i32> which, random::RandomState& dice) -> std::optional<glm::vec2> {
                if (!which || *which > 1)
                    return std::nullopt;
                return glm::vec2 { static_cast<f32>(*which * 10) + static_cast<f32>(random::between(&dice, 0.0, 4.0)), static_cast<f32>(random::between(&dice, 0.0, 4.0)) };
            },
        };
    }

    void run(SimWorld* world, const AnimalGround* ground, f32 seconds, ParkMessages* messages)
    {
        for (f32 t = 0; t < seconds; t += 0.25f)
            step_animals(world, ground, { 0.25f }, messages);
    }

    void run(SimWorld* world, const AnimalGround* ground, f32 seconds)
    {
        ParkMessages messages;
        run(world, ground, seconds, &messages);
    }
} // namespace

TEST_CASE("animals: an animal house comes with a paid keeper at the given spot")
{
    SimWorld world;
    const AnimalHouse animal_house { .object = 7, .hut = 8, .enclosure = std::optional { 1 } };
    const entt::entity keeper = add_animal_house(&world, &animal_house, { 11, 0, 1 });
    const auto& r = world.registry;
    CHECK(r.get<Staff>(keeper).role == StaffRole::Keeper);
    CHECK(r.get<Staff>(keeper).wage.value > 0);
    CHECK(r.get<Pose>(keeper).position == glm::vec3 { 11, 0, 1 });
    const entt::entity house = r.get<KeeperDuty>(keeper).house;
    CHECK(r.get<AnimalHouse>(house).object == 7);
}

TEST_CASE("animals: a keeper strolls about their own enclosure and nowhere else, never to the house")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    const AnimalHouse animal_house { .enclosure = std::optional { 1 }, .troughs = { 13, 0, 2 }, .low = { 10, 0 }, .high = { 12, 4 } };
    const entt::entity keeper = add_animal_house(&world, &animal_house, { 12, 0, 2 });
    const glm::vec3 first = world.registry.get<Pose>(keeper).position;
    bool moved = false;
    for (i32 i = 0; i < 400; ++i)
    {
        run(&world, &ground, 1);
        const glm::vec3 at = world.registry.get<Pose>(keeper).position;
        REQUIRE(ground.enclosure({ at.x, at.z }) == 1);
        const KeeperDuty& duty = world.registry.get<KeeperDuty>(keeper);
        REQUIRE((duty.job == KeeperJob::Idle || duty.goal.x >= 12));
        moved = moved || at != first;
    }
    CHECK(moved);
}

namespace
{
    /// A house in enclosure 0 with its troughs at (3, 2), and an animal of `species` let out of its crate at
    /// (1, 1); returns the animal.
    entt::entity animal_at_home(SimWorld* world, const AnimalGround* ground, std::string species = "zebu")
    {
        const AnimalHouse animal_house { .enclosure = std::optional { 0 }, .troughs = { 3, 0, 2 }, .low = { 3.5f, 0 }, .high = { 4, 4 } };
        (void)add_animal_house(world, &animal_house, { 3, 0, 3 });
        const Animal animal { .species = std::move(species), .enclosure = std::optional { 0 } };
        const entt::entity e = add_animal(world, &animal, { 1, 0, 1 });
        run(world, ground, kAnimalRates.crated.value + 0.5f);
        return e;
    }
} // namespace

TEST_CASE("animals: an animal stays in its crate a while, then walks out about its enclosure")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    const Animal zebu { .species = "zebu", .enclosure = std::optional { 0 } };
    const entt::entity e = add_animal(&world, &zebu, { 1, 0, 1 });
    run(&world, &ground, kAnimalRates.crated.value - 1);
    CHECK(world.registry.get<Animal>(e).job == AnimalJob::Crated);
    CHECK(world.registry.get<Pose>(e).position == glm::vec3 { 1, 0, 1 });
    bool moved = false;
    for (i32 i = 0; i < 120; ++i)
    {
        run(&world, &ground, 1);
        const glm::vec3 at = world.registry.get<Pose>(e).position;
        REQUIRE(ground.enclosure({ at.x, at.z }) == 0);
        moved = moved || at != glm::vec3 { 1, 0, 1 };
    }
    CHECK(moved);
}

TEST_CASE("animals: an animal keeps to the ground it may walk on, though asked to stroll past it")
{
    SimWorld world;
    AnimalGround ground = two_pens();
    ground.walkable = [](glm::vec2 p) { return p.x < 2; }; // The far half of enclosure 0 kept off
    const Animal zebu { .species = "zebu", .enclosure = std::optional { 0 } };
    const entt::entity e = add_animal(&world, &zebu, { 1, 0, 1 });
    bool moved = false;
    for (i32 i = 0; i < 240; ++i)
    {
        run(&world, &ground, 1);
        const glm::vec3 at = world.registry.get<Pose>(e).position;
        REQUIRE(at.x < 2);
        moved = moved || at != glm::vec3 { 1, 0, 1 };
    }
    CHECK(moved);
}

TEST_CASE("animals: an animal setting off on a stroll first turns on the spot to face its way")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    const Animal zebu { .species = "zebu", .enclosure = std::optional { 0 } };
    const entt::entity e = add_animal(&world, &zebu, { 1, 0, 1 });
    auto& r = world.registry;
    r.get<Animal>(e).job = AnimalJob::Strolling;
    r.get<Animal>(e).goal = { 1, 0, 3 }; // Straight ahead is heading 0; face away from it
    r.get<Pose>(e).heading.value = std::numbers::pi_v<f32>;
    ParkMessages messages;
    step_animals(&world, &ground, { 0.25f }, &messages);
    CHECK(r.get<Pose>(e).position == glm::vec3 { 1, 0, 1 });
    CHECK(std::abs(r.get<Pose>(e).heading.value) < std::numbers::pi_v<f32>);
    for (i32 i = 0; i < 20 && r.get<Pose>(e).position == glm::vec3 { 1, 0, 1 }; ++i)
        step_animals(&world, &ground, { 0.25f }, &messages);
    CHECK(std::abs(r.get<Pose>(e).heading.value) <= kAnimalRates.facing_slack.value);
    CHECK(r.get<Pose>(e).position.z > 1);
}

TEST_CASE("animals: a crate the helicopter is lowering stays shut, then waits as any crate does")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    const Animal animal { .species = "zebu", .enclosure = std::optional { 0 }, .flying = kAnimalRates.delivery };
    const entt::entity e = add_animal(&world, &animal, { 1, 0, 1 });
    CHECK_FALSE(open_crate(&world, e));
    run(&world, &ground, kAnimalRates.delivery.value + kAnimalRates.crated.value - 1);
    CHECK(world.registry.get<Animal>(e).job == AnimalJob::Crated);
    CHECK(world.registry.get<Animal>(e).flying.value == 0);
    CHECK(open_crate(&world, e));
}

TEST_CASE("animals: a crate opened by hand lets its animal out at once, but not one carried")
{
    SimWorld world;
    const Animal zebu { .species = "zebu", .enclosure = std::optional { 0 } };
    const entt::entity e = add_animal(&world, &zebu, { 1, 0, 1 });
    CHECK(open_crate(&world, e));
    CHECK(world.registry.get<Animal>(e).job == AnimalJob::Idle);
    CHECK_FALSE(open_crate(&world, e));
    const Animal loose_zebu { .species = "zebu" };
    const entt::entity carried = add_animal(&world, &loose_zebu, { 1, 0, 1 });
    REQUIRE(lift_animal(&world, carried));
    CHECK_FALSE(open_crate(&world, carried));
    CHECK(world.registry.get<Animal>(carried).job == AnimalJob::Crated);
}

TEST_CASE("animals: an animal lifted into its crate stays shut while carried, and set down in another enclosure lives there")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    auto& r = world.registry;
    const Animal hurt_zebu { .species = "zebu", .enclosure = std::optional { 0 }, .health = units::Share { 0.8f } };
    const entt::entity e = add_animal(&world, &hurt_zebu, { 1, 0, 1 });
    run(&world, &ground, kAnimalRates.crated.value + 1);
    REQUIRE(r.get<Animal>(e).job != AnimalJob::Crated);

    CHECK(lift_animal(&world, e));
    CHECK(r.get<Animal>(e).job == AnimalJob::Crated);
    CHECK_FALSE(lift_animal(&world, e)); // Held already
    CHECK_FALSE(open_crate(&world, e));
    r.get<Pose>(e).position = { 7, 3, 2 }; // Hanging from the pointer, which moves it
    run(&world, &ground, kAnimalRates.crated.value * 3);
    CHECK(r.get<Animal>(e).job == AnimalJob::Crated);
    CHECK(r.get<Pose>(e).position == glm::vec3 { 7, 3, 2 });

    CHECK(set_down_animal(&world, e, { 11, 0, 2 }, 1));
    CHECK_FALSE(set_down_animal(&world, e, { 11, 0, 2 }, 1)); // No longer carried
    CHECK(r.get<Animal>(e).enclosure == 1);
    run(&world, &ground, kAnimalRates.crated.value + 1);
    const Animal& moved = r.get<Animal>(e);
    CHECK(moved.job != AnimalJob::Crated);
    CHECK(moved.enclosure == 1);
    CHECK_FALSE(moved.escaped);
    CHECK(moved.health.value >= 0.8f);
    const glm::vec3 at = r.get<Pose>(e).position;
    CHECK(ground.enclosure({ at.x, at.z }) == 1);

    // And back into the first.
    CHECK(lift_animal(&world, e));
    CHECK(set_down_animal(&world, e, { 2, 0, 2 }, 0));
    run(&world, &ground, kAnimalRates.crated.value + 1);
    CHECK(r.get<Animal>(e).enclosure == 0);
}

TEST_CASE("animals: an animal set down outside every enclosure escapes once out; one escaped set down in one is home")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    ParkMessages messages;
    auto& r = world.registry;
    const Animal zebu { .species = "zebu", .name = "Zebu", .enclosure = std::optional { 0 } };
    const entt::entity e = add_animal(&world, &zebu, { 1, 0, 1 });
    REQUIRE(lift_animal(&world, e));
    REQUIRE(set_down_animal(&world, e, { 7, 0, 2 }, std::nullopt));
    run(&world, &ground, kAnimalRates.crated.value + 1, &messages);
    CHECK(r.get<Animal>(e).escaped);
    CHECK(messages.list.size() == 1);

    REQUIRE(lift_animal(&world, e));
    REQUIRE(set_down_animal(&world, e, { 12, 0, 2 }, 1));
    CHECK_FALSE(r.get<Animal>(e).escaped);
    run(&world, &ground, kAnimalRates.crated.value + 1, &messages);
    CHECK_FALSE(r.get<Animal>(e).escaped);
    CHECK(r.get<Animal>(e).enclosure == 1);
}

TEST_CASE("animals: no lifting an animal the helicopter is lowering, or what is not an animal")
{
    SimWorld world;
    auto& r = world.registry;
    const Animal flying_zebu { .species = "zebu", .flying = kAnimalRates.delivery };
    const entt::entity flown = add_animal(&world, &flying_zebu, { 1, 0, 1 });
    CHECK_FALSE(lift_animal(&world, flown));
    const entt::entity keeper = r.create();
    r.emplace<KeeperDuty>(keeper, KeeperDuty { });
    CHECK_FALSE(lift_animal(&world, keeper));
    CHECK_FALSE(lift_animal(&world, entt::null));
    CHECK_FALSE(r.all_of<Held>(flown));
    CHECK_FALSE(set_down_animal(&world, flown, { 1, 0, 1 }, 0)); // Never lifted
}

TEST_CASE("animals: a hungry animal eats at its house's troughs, which empty as it does")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    const entt::entity e = animal_at_home(&world, &ground);
    auto& r = world.registry;
    r.get<Animal>(e).hunger = { 0.9f };
    run(&world, &ground, 30);
    CHECK(r.get<Animal>(e).hunger.value < 0.5f);
    const auto houses = r.view<const AnimalHouse>();
    CHECK(houses.get<const AnimalHouse>(houses.front()).food.value < 1);
}

TEST_CASE("animals: the keeper fills the troughs once they run low")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    (void)animal_at_home(&world, &ground);
    auto& r = world.registry;
    const auto houses = r.view<AnimalHouse>();
    AnimalHouse& house = houses.get<AnimalHouse>(houses.front());
    house.food = { 0.1f };
    house.water = { 0.2f };
    run(&world, &ground, 40);
    CHECK(house.food.value > 0.8f);
    CHECK(house.water.value > 0.8f);
    CHECK(house.since_fed.value < 40);
}

TEST_CASE("animals: an animal leaves dung now and then, which its keeper clears")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    (void)animal_at_home(&world, &ground);
    auto& r = world.registry;
    const auto dung = [&] { return r.view<const Dung>().size(); };
    usize most = 0;
    for (i32 i = 0; i < static_cast<i32>(kAnimalRates.dung.value) * 3; ++i)
    {
        run(&world, &ground, 1);
        most = std::max(most, dung());
    }
    CHECK(most >= 1);
    run(&world, &ground, 60);
    CHECK(dung() <= 1); // Cleared, bar what was just left
}

TEST_CASE("animals: a keeper counts the troughs they fill and the dung they clear")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    (void)animal_at_home(&world, &ground);
    auto& r = world.registry;
    const entt::entity keeper = r.view<KeeperDuty>().front();
    const auto houses = r.view<AnimalHouse>();
    houses.get<AnimalHouse>(houses.front()).food = { 0.1f };
    run(&world, &ground, kAnimalRates.dung.value * 3 + 60);
    CHECK(r.get<Staff>(keeper).filled >= 1);
    CHECK(r.get<Staff>(keeper).cleared >= 1);
}

TEST_CASE("animals: a keeper told off filling troughs leaves them, and one told off clearing dung leaves it")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    (void)animal_at_home(&world, &ground);
    auto& r = world.registry;
    const entt::entity keeper = r.view<KeeperDuty>().front();
    r.get<Staff>(keeper).tasks = 0;
    const auto houses = r.view<AnimalHouse>();
    houses.get<AnimalHouse>(houses.front()).food = { 0.1f };
    run(&world, &ground, kAnimalRates.dung.value * 3 + 60);
    CHECK(houses.get<AnimalHouse>(houses.front()).food.value < 0.2f);
    CHECK(r.view<const Dung>().size() >= 2);
    CHECK(r.get<Staff>(keeper).filled == 0);
    CHECK(r.get<Staff>(keeper).cleared == 0);
}

TEST_CASE("animals: a keeper fills another house in their enclosure, but not one beyond their patrol")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    auto& r = world.registry;
    const AnimalHouse animal_house { .object = 1, .enclosure = std::optional { 0 }, .troughs = { 0.5f, 0, 0.5f } };
    const entt::entity keeper = add_animal_house(&world, &animal_house, { 1, 0, 1 });
    const AnimalHouse near_house { .object = 2, .enclosure = std::optional { 0 }, .troughs = { 3.5f, 0, 3.5f } };
    const entt::entity other = r.get<KeeperDuty>(add_animal_house(&world, &near_house, { 3, 0, 3 })).house;
    r.destroy(*std::ranges::find_if(r.view<KeeperDuty>(), [&](entt::entity k) { return k != keeper; }));
    r.get<AnimalHouse>(other).food = { 0.1f };
    world.paths.tile_size = 1;
    r.emplace<staff::Patrol>(keeper, staff::Patrol { .tiles = { { 0, 0 } } });
    run(&world, &ground, 40);
    CHECK(r.get<AnimalHouse>(other).food.value < 0.2f);
    r.get<staff::Patrol>(keeper).tiles.push_back({ 3, 3 });
    run(&world, &ground, 40);
    CHECK(r.get<AnimalHouse>(other).food.value > 0.8f);
}

namespace
{
    /// Hires the park an inspector and returns the Findings left after `seconds` of the animals.
    std::vector<Findings::Found> found_after(SimWorld* world, const AnimalGround* ground, f32 seconds, i32 tasks = 0)
    {
        auto& r = world->registry;
        if (std::ranges::none_of(r.view<const Staff>(), [&](entt::entity e) { return r.get<const Staff>(e).role == StaffRole::Inspector; }))
            r.emplace<Staff>(r.create(), Staff { .role = StaffRole::Inspector, .tasks = tasks });
        r.ctx().erase<Findings>();
        run(world, ground, seconds);
        return r.ctx().contains<Findings>() ? r.ctx().get<Findings>().found : std::vector<Findings::Found> { };
    }
} // namespace

TEST_CASE("animals: the inspector tells of a house due its filling with no keeper set to fill it")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    (void)animal_at_home(&world, &ground);
    auto& r = world.registry;
    const entt::entity house = r.view<AnimalHouse>().front();
    r.get<AnimalHouse>(house).food = { 0.1f };
    r.get<Staff>(r.view<KeeperDuty>().front()).tasks = kClearDungTask;
    CHECK(std::ranges::contains(found_after(&world, &ground, 1), Findings::Found { Finding::NoKeeperCanReach, house }));
}

TEST_CASE("animals: the inspector tells of a house its keepers' patrols all leave out")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    (void)animal_at_home(&world, &ground);
    auto& r = world.registry;
    const entt::entity house = r.view<AnimalHouse>().front();
    r.get<AnimalHouse>(house).food = { 0.1f };
    world.paths.tile_size = 1;
    r.emplace<staff::Patrol>(r.view<KeeperDuty>().front(), staff::Patrol { .tiles = { { 0, 0 } } });
    CHECK(std::ranges::contains(found_after(&world, &ground, 1), Findings::Found { Finding::KeeperBadZones, house }));
}

TEST_CASE("animals: without an inspector nobody tells of an unfilled house")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    (void)animal_at_home(&world, &ground);
    auto& r = world.registry;
    r.get<AnimalHouse>(r.view<AnimalHouse>().front()).food = { 0.1f };
    r.get<Staff>(r.view<KeeperDuty>().front()).tasks = 0;
    run(&world, &ground, 1);
    CHECK(!r.ctx().contains<Findings>());
}

TEST_CASE("animals: the inspector tells of an animal that keeps finding its food trough empty")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    const entt::entity e = animal_at_home(&world, &ground);
    auto& r = world.registry;
    r.get<Staff>(r.view<KeeperDuty>().front()).tasks = 0;
    r.get<AnimalHouse>(r.view<AnimalHouse>().front()).food = { };
    r.get<Animal>(e).hunger = { 0.9f };
    CHECK(std::ranges::contains(found_after(&world, &ground, 120), Findings::Found { Finding::TroughsEmpty, e }));
}

TEST_CASE("animals: with empty troughs and no keeper to fill them, a starving animal sickens")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    const entt::entity e = animal_at_home(&world, &ground);
    auto& r = world.registry;
    r.destroy(r.view<KeeperDuty>().front());
    const auto houses = r.view<AnimalHouse>();
    houses.get<AnimalHouse>(houses.front()).food = { };
    houses.get<AnimalHouse>(houses.front()).water = { };
    run(&world, &ground, kAnimalRates.thirsty.value + kAnimalRates.sickening.value / 2);
    CHECK(r.get<Animal>(e).health.value < 0.75f);
}

TEST_CASE("animals: an animal alone is lonely; one with its own kind about less so")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    const entt::entity alone = animal_at_home(&world, &ground, "zebu");
    const Animal yak { .species = "yak", .enclosure = std::optional { 1 } };
    const entt::entity a = add_animal(&world, &yak, { 11, 0, 1 });
    const entt::entity b = add_animal(&world, &yak, { 12, 0, 1 });
    run(&world, &ground, 120);
    auto& r = world.registry;
    // Of middling sociability: half content alone, three quarters with one other.
    CHECK(r.get<Animal>(alone).loneliness.value == doctest::Approx(0.5f));
    CHECK(r.get<Animal>(a).loneliness.value == doctest::Approx(0.25f));
    CHECK(r.get<Animal>(b).loneliness.value == doctest::Approx(0.25f));
}

TEST_CASE("animals: an animal let out of its crate outside every enclosure escapes, and the park says so")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    ParkMessages messages;
    const Animal zebu { .species = "zebu", .name = "Zebu" };
    const entt::entity e = add_animal(&world, &zebu, { 7, 0, 2 });
    run(&world, &ground, kAnimalRates.crated.value + 1, &messages);
    const Animal& animal = world.registry.get<Animal>(e);
    CHECK(animal.escaped);
    REQUIRE(messages.list.size() == 1);
    CHECK(messages.list.front().text_key == kAnimalEscaped);
    CHECK(messages.list.front().subject_name == "Zebu");
    run(&world, &ground, 20, &messages);
    CHECK(messages.list.size() == 1); // Said once
}

TEST_CASE("animals: an animal whose enclosure is taken from under it escapes")
{
    SimWorld world;
    AnimalGround ground = two_pens();
    const Animal zebu { .species = "zebu", .enclosure = std::optional { 0 } };
    const entt::entity e = add_animal(&world, &zebu, { 1, 0, 1 });
    run(&world, &ground, kAnimalRates.crated.value + 1);
    CHECK_FALSE(world.registry.get<Animal>(e).escaped);
    ground.enclosure = [](glm::vec2) -> std::optional<i32> { return std::nullopt; };
    run(&world, &ground, 1);
    CHECK(world.registry.get<Animal>(e).escaped);
}

TEST_CASE("animals: no keeper leaves their enclosure for an escaped animal, which stays out")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    const AnimalHouse animal_house { .enclosure = std::optional { 1 }, .troughs = { 13, 0, 2 }, .low = { 13.5f, 0 }, .high = { 14, 4 } };
    const entt::entity keeper = add_animal_house(&world, &animal_house, { 12, 0, 2 });
    const Animal zebu { .species = "zebu" };
    const entt::entity e = add_animal(&world, &zebu, { 7, 0, 2 });
    auto& r = world.registry;
    run(&world, &ground, kAnimalRates.crated.value + 1);
    REQUIRE(r.get<Animal>(e).escaped);
    for (i32 i = 0; i < 240; ++i)
    {
        run(&world, &ground, 1);
        const glm::vec3 at = r.get<Pose>(keeper).position;
        REQUIRE(ground.enclosure({ at.x, at.z }) == 1);
        REQUIRE(r.get<KeeperDuty>(keeper).target != e);
    }
    CHECK(r.get<Animal>(e).escaped);
}

TEST_CASE("animals: a dart sends an escaped animal to sleep in a crate, which carried home counts as caught")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    auto& r = world.registry;
    const Animal zebu { .species = "zebu" };
    const entt::entity home = add_animal(&world, &zebu, { 1, 0, 1 });
    const entt::entity e = add_animal(&world, &zebu, { 7, 0, 2 });
    run(&world, &ground, kAnimalRates.crated.value + 1);
    REQUIRE_FALSE(r.get<Animal>(home).escaped);
    REQUIRE(r.get<Animal>(e).escaped);
    CHECK_FALSE(tranquilise(&world, home)); // In its enclosure
    CHECK_FALSE(tranquilise(&world, entt::null));

    CHECK(tranquilise(&world, e));
    CHECK(r.get<Animal>(e).job == AnimalJob::Tranquilised);
    CHECK_FALSE(tranquilise(&world, e)); // Asleep already
    run(&world, &ground, kAnimalRates.dozing.value + 0.5f);
    CHECK(r.get<Animal>(e).job == AnimalJob::AwaitingPickup);
    CHECK_FALSE(tranquilise(&world, e));
    const glm::vec3 lying = r.get<Pose>(e).position;
    run(&world, &ground, 120);
    CHECK(r.get<Animal>(e).job == AnimalJob::AwaitingPickup);
    CHECK(r.get<Pose>(e).position == lying);
    CHECK(r.get<Animal>(e).escaped);

    save::model::ObjectiveSet goals { .conditions = { { .kind = save::model::ConditionKind::EscapedAnimals, .value = 1, .animals = save::model::AnimalTarget { } } } };
    // Set down outside again, it is not caught; in an enclosure it is, once.
    REQUIRE(lift_animal(&world, e));
    REQUIRE(set_down_animal(&world, e, { 7, 0, 3 }, std::nullopt, goals));
    CHECK(goals.conditions[0].animals->done == 0);
    REQUIRE(lift_animal(&world, e));
    REQUIRE(set_down_animal(&world, e, { 12, 0, 2 }, 1, goals));
    CHECK(goals.conditions[0].animals->done == 1);
    CHECK_FALSE(r.get<Animal>(e).escaped);
    REQUIRE(lift_animal(&world, e));
    REQUIRE(set_down_animal(&world, e, { 2, 0, 2 }, 0, goals)); // Moved between enclosures: not an escape caught
    CHECK(goals.conditions[0].animals->done == 1);
    run(&world, &ground, kAnimalRates.crated.value + 1);
    CHECK(r.get<Animal>(e).job != AnimalJob::Crated);
    CHECK(r.get<Animal>(e).enclosure == 0);
}

TEST_CASE("animals: a park's saved zoo animals come in where they stood, those in crates still crated")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    save::model::ZooAnimal out;
    out.species = "zebu";
    out.first_names = "Zia";
    out.is_adult = true;
    out.health = 0.5f;
    out.food = 0.75f; // Fed, as the park keeps it
    out.drink = 0.5f;
    out.social = 1;
    out.tiredness = 0.25f;
    out.world = { 0, 0, -1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 2, 0, 3, 1 }; // Facing along x, at (2, 0, 3)
    save::model::ZooAnimal crated = out;
    crated.in_crate = true;
    crated.world[12] = 11;
    const std::array saved { out, crated };
    import_animals(&world, saved, ground.enclosure, [](const save::model::ZooAnimal& z) { return z.first_names; }, 0);
    auto& r = world.registry;
    const auto animals = r.view<const Animal, const Pose>();
    REQUIRE(std::ranges::distance(animals) == 2);
    for (const entt::entity e : animals)
    {
        const Animal& a = animals.get<const Animal>(e);
        const Pose& pose = animals.get<const Pose>(e);
        CHECK(a.name == "Zia");
        CHECK(a.health.value == 0.5f);
        CHECK(a.hunger.value == 0.25f);
        CHECK(a.thirst.value == 0.5f);
        CHECK(a.loneliness.value == 0);
        CHECK(a.tiredness.value == 0.25f);
        if (pose.position.x == 2)
        {
            CHECK(a.job == AnimalJob::Idle);
            CHECK(a.enclosure == 0);
            CHECK(pose.heading.value == doctest::Approx(std::numbers::pi / 2));
        }
        else
        {
            CHECK(a.job == AnimalJob::Crated);
            CHECK(a.enclosure == 1);
        }
    }
}

TEST_CASE("animals: a park's dung lies where it lay, in its enclosure, and its keeper clears it")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    (void)animal_at_home(&world, &ground);
    auto& r = world.registry;
    r.clear<Dung>();
    const auto piece = [](u8 type, f32 x, save::model::LitterState state = save::model::LitterState::OnGround) { return save::model::Litter { .position = { x, 0, 2 }, .type = type, .state = state }; };
    // A cup on a path, two pieces of dung in enclosure 0 and one in enclosure 1, and dung being carried.
    const std::array saved { piece(1, 6), piece(save::model::kFirstDungType, 1), piece(save::model::kFirstDungType + 2, 2), piece(save::model::kFirstDungType + 1, 12), piece(save::model::kFirstDungType, 2, save::model::LitterState::Carried) };
    CHECK(import_dung(&world, saved, ground.enclosure) == 3);
    const auto dung = r.view<const Dung, const Pose>();
    REQUIRE(std::ranges::distance(dung) == 3);
    for (const entt::entity e : dung)
    {
        const glm::vec3 at = dung.get<const Pose>(e).position;
        CHECK(dung.get<const Dung>(e).enclosure == ground.enclosure({ at.x, at.z }));
        CHECK(dung.get<const Dung>(e).size == (at.x == 1 ? 0 : at.x == 2 ? 2 : 1));
    }
    // The keeper of enclosure 0 clears its two; enclosure 1 has no keeper.
    run(&world, &ground, 30);
    const auto in = [&](i32 enclosure) { return std::ranges::count_if(r.view<const Dung>(), [&](entt::entity e) { return r.get<const Dung>(e).enclosure == enclosure; }); };
    CHECK(in(0) == 0);
    CHECK(in(1) == 1);
}

TEST_CASE("animals: a park's keepers each keep a house of their own in the enclosure the park gave them")
{
    SimWorld world;
    auto& r = world.registry;
    const auto keeper_at = [&](glm::vec3 at) {
        const entt::entity e = r.create();
        r.emplace<Staff>(e, Staff { .role = StaffRole::Keeper });
        r.emplace<Pose>(e, Pose { .position = at });
        return e;
    };
    const entt::entity a = keeper_at({ 1, 0, 1 });
    const entt::entity b = keeper_at({ 1, 0, 1 }); // Nearer the first house too, which a has
    const entt::entity c = keeper_at({ 1, 0, 1 }); // Given an enclosure with no house
    const std::array houses { AnimalHouse { .object = 1, .enclosure = std::optional { 0 }, .troughs = { 1, 0, 2 } }, AnimalHouse { .object = 2, .enclosure = std::optional { 0 }, .troughs = { 3, 0, 3 } }, AnimalHouse { .object = 3, .enclosure = std::optional { 1 }, .troughs = { 11, 0, 2 } } };
    const std::array keepers { KeeperPost { a, 0, KeeperJob::Clearing }, KeeperPost { b, 0 }, KeeperPost { c, 5 } };
    import_animal_houses(&world, houses, keepers);
    // The keeper saved with the dung shovel in hand still holds it; one with none fetches a tool when work calls.
    REQUIRE(r.all_of<KeeperTool>(a));
    CHECK(r.get<KeeperTool>(a).holding == KeeperJob::Clearing);
    CHECK_FALSE(r.all_of<KeeperTool>(b));
    CHECK(r.view<const AnimalHouse>().size() == 3);
    REQUIRE(r.all_of<KeeperDuty>(a));
    REQUIRE(r.all_of<KeeperDuty>(b));
    CHECK(r.get<AnimalHouse>(r.get<KeeperDuty>(a).house).object == 1);
    CHECK(r.get<AnimalHouse>(r.get<KeeperDuty>(b).house).object == 2);
    CHECK_FALSE(r.all_of<KeeperDuty>(c));
}

TEST_CASE("animals: over a game month a house fed often has its troughs filled more times than one fed infrequently, each filling charged")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    const AnimalHouse animal_house { .enclosure = std::optional { 0 }, .troughs = { 2, 0, 2 }, .schedule = FeedingSchedule::Often };
    const entt::entity often = add_animal_house(&world, &animal_house, { 2, 0, 2 });
    const AnimalHouse seldom_house { .enclosure = std::optional { 1 }, .troughs = { 12, 0, 2 }, .schedule = FeedingSchedule::Infrequent };
    const entt::entity seldom = add_animal_house(&world, &seldom_house, { 12, 0, 2 });
    constexpr f32 kSecondsPerMonth = kSecondsPerHour * save::model::GameClock::kUnitsPerMonth / kCalendarUnitsPerHour;
    run(&world, &ground, kSecondsPerMonth);
    const auto& r = world.registry;
    const i32 fillings = r.get<Staff>(often).filled + r.get<Staff>(seldom).filled;
    CHECK(r.get<Staff>(often).filled > r.get<Staff>(seldom).filled);
    CHECK(r.get<Staff>(often).filled >= 2);
    // Each filling is charged on Animal food.
    CHECK(r.ctx().get<Supplies>().paid[std::to_underlying(LedgerLine::AnimalFood)].value == fillings * kAnimalRates.food.value);
}

TEST_CASE("animals: a called keeper is the nearest free one of the house's enclosure, and fills its troughs at once")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    const AnimalHouse animal_house { .enclosure = std::optional { 0 }, .troughs = { 1, 0, 1 } };
    const entt::entity near = add_animal_house(&world, &animal_house, { 1, 0, 1 });
    const AnimalHouse near_house { .enclosure = std::optional { 0 }, .troughs = { 3, 0, 3 } };
    const entt::entity far = add_animal_house(&world, &near_house, { 3, 0, 3 });
    const AnimalHouse far_house { .enclosure = std::optional { 1 }, .troughs = { 10, 0, 1 } };
    const entt::entity beyond = add_animal_house(&world, &far_house, { 10, 0, 1 });
    auto& r = world.registry;
    const entt::entity house = r.get<KeeperDuty>(near).house;
    CHECK(call_keeper(&world, house) == near);
    CHECK(r.get<KeeperDuty>(near).job == KeeperJob::Filling);
    CHECK(call_keeper(&world, house) == near); // Already on the way

    // The other keeper only clears dung, so nobody is free for the far house but the one beyond its enclosure.
    r.get<Staff>(far).tasks = kClearDungTask;
    CHECK(call_keeper(&world, r.get<KeeperDuty>(far).house) == entt::null);
    CHECK(r.get<KeeperDuty>(beyond).job != KeeperJob::Filling);

    run(&world, &ground, 20);
    CHECK(r.get<Staff>(near).filled == 1);
    CHECK(r.get<AnimalHouse>(house).since_fed.value < 20);
}

namespace
{
    /// A grown lion and a zebra let out of their crates in enclosure 0, the lion as hungry as `hunger`; returns them.
    struct LionAndZebra
    {
        entt::entity lion = entt::null;
        entt::entity zebra = entt::null;
    };
    LionAndZebra lion_and_zebra(SimWorld* world, units::Share hunger)
    {
        auto& r = world->registry;
        const Animal animal { .species = "lion", .name = "Leo", .enclosure = std::optional { 0 }, .hunger = hunger };
        const entt::entity lion = add_animal(world, &animal, { 0.5f, 0, 0.5f });
        r.emplace<Hunter>(lion, Hunter { .prey = { "zebra", "horse" } });
        const Animal stripes { .species = "Zebra", .name = "Stripes", .enclosure = std::optional { 0 } };
        const entt::entity zebra = add_animal(world, &stripes, { 3.5f, 0, 3.5f });
        open_crate(world, lion);
        open_crate(world, zebra);
        return { lion, zebra };
    }
} // namespace

TEST_CASE("animals: a grown predator runs down its prey in its enclosure, hungry or not, its adoptions end, and its body sinks away")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    auto& r = world.registry;
    const auto [lion, zebra] = lion_and_zebra(&world, { 0 });
    const entt::entity guest = r.create();
    r.emplace<Visitor>(guest);
    r.emplace<Pose>(guest, Pose { .position = { 6, 0, 2 } });
    r.emplace<Dice>(guest, dice_for(&world, guest));
    r.emplace<Adoption>(zebra, Adoption { .adopters = { Adopter { .guest = guest, .name = "Fond", .signed_at = { 100 } } }, .due = kAnimalMonth });
    ParkMessages messages;
    step_animals(&world, &ground, { 0.25f }, &messages);
    REQUIRE(r.valid(zebra));
    CHECK(r.get<Hunter>(lion).quarry == zebra);
    // The zebra runs from the lion, which runs faster.
    run(&world, &ground, 10, &messages);
    CHECK_FALSE(r.valid(zebra));
    CHECK(r.view<const Animal>().size() == 1);
    CHECK(r.get<Animal>(lion).hunger.value < 0.1f);
    CHECK(std::ranges::any_of(messages.list, [](const ParkMessage& m) { return m.text_key == kAnimalKilled && m.subject_name == "Stripes" && m.place.has_value(); }));
    CHECK(std::ranges::any_of(r.get<Thoughts>(guest).recent, [](const Thought& t) { return t.kind == ThoughtKind::AnimalKilled; }));
    REQUIRE(r.view<const Carcass>().size() == 1);
    const entt::entity body = r.view<const Carcass>().front();
    CHECK(r.get<Carcass>(body).species == "Zebra");
    CHECK(r.get<Carcass>(body).sunk.value < 0.05f);
    // Its adopter pays nothing more for it.
    step_adoptions(&world, kAnimalMonth);
    CHECK_FALSE(r.ctx().contains<AdoptionIncome>());
    // It sinks slowly, about halfway by half its time, and is gone after it.
    run(&world, &ground, kAnimalRates.carcass.value / 2, &messages);
    REQUIRE(r.valid(body));
    CHECK(r.get<Carcass>(body).sunk.value == doctest::Approx(kAnimalRates.sunk.value / 2).epsilon(0.05));
    run(&world, &ground, kAnimalRates.carcass.value / 2, &messages);
    CHECK(r.view<const Carcass>().empty());
}

TEST_CASE("animals: prey running from a predator never runs out of its enclosure")
{
    SimWorld world;
    AnimalGround ground = two_pens();
    ground.somewhere = nullptr; // No spot to pick: only straight on, which is out past the fence
    auto& r = world.registry;
    const auto [lion, zebra] = lion_and_zebra(&world, { 0 });
    ParkMessages messages;
    for (i32 i = 0; i < 40 && r.valid(zebra); ++i)
    {
        step_animals(&world, &ground, { 0.25f }, &messages);
        if (!r.valid(zebra))
            break; // Caught, at home
        const glm::vec3 at = r.get<Pose>(zebra).position;
        REQUIRE(ground.enclosure({ at.x, at.z }) == 0);
        REQUIRE_FALSE(r.get<Animal>(zebra).escaped);
    }
    CHECK(r.valid(lion));
}

TEST_CASE("animals: a young predator, one far off, and plant-eaters, live with others in peace")
{
    SimWorld world;
    AnimalGround ground = two_pens();
    auto& r = world.registry;
    SUBCASE("a young lion, however hungry")
    {
        const auto [lion, zebra] = lion_and_zebra(&world, { 1 });
        r.get<Animal>(lion).adult = false;
        run(&world, &ground, 30);
        CHECK(r.valid(zebra));
        CHECK(r.get<Hunter>(lion).quarry == entt::null);
    }
    SUBCASE("a lion beyond the zebra's sight in a long enclosure, till they meet")
    {
        ground.enclosure = [](glm::vec2 p) -> std::optional<i32> { return p.x >= 0 && p.x < 100 && p.y >= 0 && p.y < 4 ? std::optional { 0 } : std::nullopt; };
        ground.somewhere = [](std::optional<i32> which, random::RandomState&) -> std::optional<glm::vec2> { return which == 0 ? std::optional { glm::vec2 { 1, 1 } } : std::nullopt; };
        const auto [lion, zebra] = lion_and_zebra(&world, { 1 });
        r.get<Pose>(zebra).position = { 60, 0, 2 };
        run(&world, &ground, 0.25f);
        CHECK(r.get<Hunter>(lion).quarry == entt::null);
        // Nearer than the zebra sees the lion from, not as near as the lion goes after it from: the zebra runs.
        r.get<Pose>(zebra).position = { 45, 0, 2 };
        run(&world, &ground, 0.25f);
        CHECK(r.get<Hunter>(lion).quarry == zebra);
    }
    SUBCASE("a zebra and a horse, hungry as they get")
    {
        const Animal animal { .species = "zebra", .enclosure = std::optional { 0 }, .hunger = { 1 } };
        const entt::entity zebra = add_animal(&world, &animal, { 1, 0, 1 });
        const Animal hungry_horse { .species = "horse", .enclosure = std::optional { 0 }, .hunger = { 1 } };
        const entt::entity horse = add_animal(&world, &hungry_horse, { 2, 0, 2 });
        run(&world, &ground, 300);
        CHECK(r.valid(zebra));
        CHECK(r.valid(horse));
    }
    SUBCASE("a lion in another enclosure")
    {
        const auto [lion, zebra] = lion_and_zebra(&world, { 0.9f });
        r.get<Pose>(zebra).position = { 12, 0, 2 };
        r.get<Animal>(zebra).enclosure = 1;
        run(&world, &ground, 30);
        CHECK(r.valid(zebra));
    }
}

namespace
{
    /// Two pens of 16 tiles each, where zebu breed at 60% content, taking 4 tiles each, two to a litter, after
    /// a month and a half.
    AnimalGround breeding_pens()
    {
        AnimalGround ground = two_pens();
        ground.breeding = [](std::string_view species) -> std::optional<AnimalBreeding> {
            if (species != "zebu")
                return std::nullopt;
            return AnimalBreeding { .contentment = { 0.6f }, .room = 4, .rest = { 900 }, .litter = 2, .pregnancy = { 900 } };
        };
        ground.tiles = [](i32) { return 16; };
        return ground;
    }

    /// Runs `seconds` with every animal kept fed, watered and in company, and `health` well.
    void run_cared_for(SimWorld* world, const AnimalGround* ground, f32 seconds, ParkMessages* messages, f32 health = 1)
    {
        for (f32 t = 0; t < seconds; t += 0.25f)
        {
            for (auto [e, animal] : world->registry.view<Animal>().each())
            {
                animal.hunger = animal.thirst = animal.loneliness = { };
                animal.health = { health };
            }
            step_animals(world, ground, { 0.25f }, messages);
        }
    }

    /// An adult of `species` out of its crate in enclosure 0.
    entt::entity adult(SimWorld* world, bool male, std::string species = "zebu")
    {
        const Animal animal { .species = std::move(species), .name = male ? "Zack" : "Zoe", .male = male, .enclosure = std::optional { 0 } };
        const entt::entity e = add_animal(world, &animal, { 2, 0, 2 });
        (void)open_crate(world, e);
        return e;
    }
} // namespace

TEST_CASE("animals: a content adult pair in an enclosure with room breeds within the hour, the mother carrying a litter")
{
    SimWorld world;
    const AnimalGround ground = breeding_pens();
    const entt::entity father = adult(&world, true);
    const entt::entity mother = adult(&world, false);
    ParkMessages messages;
    run_cared_for(&world, &ground, 600, &messages);
    const Animal& her = world.registry.get<Animal>(mother);
    REQUIRE(her.due.has_value());
    CHECK(her.due->value > 0);
    CHECK(her.due->value <= 900);
    CHECK(her.litter >= 1);
    CHECK(her.litter <= 3);
    CHECK(her.mate == father);
    CHECK_FALSE(world.registry.get<Animal>(father).due.has_value());
    CHECK(std::ranges::count(messages.list, std::string(kAnimalPregnant), &ParkMessage::text_key) == 1);
    CHECK(std::ranges::find(messages.list, std::string(kAnimalPregnant), &ParkMessage::text_key)->subject_name == "Zoe");
}

TEST_CASE("animals: no young without a willing pair, content enough and with room for them")
{
    SimWorld world;
    AnimalGround ground = breeding_pens();
    ParkMessages messages;
    std::vector<entt::entity> females;
    SUBCASE("two females")
    {
        females = { adult(&world, false), adult(&world, false) };
        run_cared_for(&world, &ground, 1200, &messages);
    }
    SUBCASE("a sick pair")
    {
        (void)adult(&world, true);
        females = { adult(&world, false) };
        run_cared_for(&world, &ground, 1200, &messages, 0.4f);
    }
    SUBCASE("a full enclosure")
    {
        (void)adult(&world, true);
        females = { adult(&world, false) };
        ground.tiles = [](i32) { return 11; };
        run_cared_for(&world, &ground, 1200, &messages);
    }
    SUBCASE("a pair of different species")
    {
        (void)adult(&world, true, "okapi");
        females = { adult(&world, false) };
        run_cared_for(&world, &ground, 1200, &messages);
    }
    SUBCASE("a pair in different enclosures")
    {
        const Animal animal { .species = "zebu", .male = true, .enclosure = std::optional { 1 } };
        (void)add_animal(&world, &animal, { 11, 0, 2 });
        females = { adult(&world, false) };
        run_cared_for(&world, &ground, 1200, &messages);
    }
    SUBCASE("a male still young")
    {
        const Animal young_male { .species = "zebu", .adult = false, .male = true, .enclosure = std::optional { 0 } };
        const entt::entity e = add_animal(&world, &young_male, { 2, 0, 2 });
        (void)open_crate(&world, e);
        females = { adult(&world, false) };
        run_cared_for(&world, &ground, 1200, &messages);
    }
    for (const entt::entity f : females)
        CHECK_FALSE(world.registry.get<Animal>(f).due.has_value());
    CHECK(messages.list.empty());
}

TEST_CASE("animals: a female carrying young or resting from a birth does not breed again")
{
    SimWorld world;
    const AnimalGround ground = breeding_pens();
    (void)adult(&world, true);
    const entt::entity carrying = adult(&world, false);
    const entt::entity resting = adult(&world, false);
    world.registry.get<Animal>(carrying).due = units::Seconds { 5000 };
    world.registry.get<Animal>(resting).rest = units::Seconds { 5000 };
    ParkMessages messages;
    run_cared_for(&world, &ground, 1200, &messages);
    CHECK(world.registry.get<Animal>(carrying).due->value == doctest::Approx(3800));
    CHECK(world.registry.get<Animal>(carrying).litter == 0);
    CHECK_FALSE(world.registry.get<Animal>(resting).due.has_value());
    CHECK(world.registry.get<Animal>(resting).rest.value == doctest::Approx(3800));
}

TEST_CASE("animals: with the breeding cheat on, a sick, crowded or resting pair breeds at once, but one carrying young does not")
{
    SimWorld world;
    AnimalGround ground = breeding_pens();
    ground.tiles = [](i32) { return 4; }; // Full already
    world.registry.get<Animal>(adult(&world, true)).rest = units::Seconds { 5000 };
    const entt::entity resting = adult(&world, false);
    world.registry.get<Animal>(resting).rest = units::Seconds { 5000 };
    const entt::entity carrying = adult(&world, false);
    world.registry.get<Animal>(carrying).due = units::Seconds { 5000 };
    ParkMessages messages;
    // Off, nothing comes of it in a good while.
    run_cared_for(&world, &ground, 300, &messages, 0.1f);
    CHECK_FALSE(world.registry.get<Animal>(resting).due.has_value());
    set_off(&world, NameCheat::Breeding);
    run_cared_for(&world, &ground, 120, &messages, 0.1f);
    CHECK(world.registry.get<Animal>(resting).due.has_value());
    CHECK(world.registry.get<Animal>(carrying).litter == 0);
}

namespace
{
    /// Breeding pens whose newborns are named "son of" their father, or after how many animals there are.
    AnimalGround naming_pens(const SimWorld* world)
    {
        AnimalGround ground = breeding_pens();
        ground.name = [world](const Animal& young, std::optional<const Animal&> father) {
            if (father)
                return father->name + " Jr";
            return std::format("{} {}", young.male ? "Son" : "Daughter", world->registry.view<const Animal>().size());
        };
        return ground;
    }
} // namespace

TEST_CASE("animals: a due mother walks to her house, announced, and gives birth there one young at a time, then rests")
{
    SimWorld world;
    const AnimalGround ground = naming_pens(&world);
    const AnimalHouse animal_house { .enclosure = std::optional { 0 }, .troughs = { 3.5f, 0, 3.5f }, .low = { 3, 3 }, .high = { 4, 4 } };
    (void)add_animal_house(&world, &animal_house, { 3, 0, 3 });
    const entt::entity father = adult(&world, true);
    const entt::entity mother = adult(&world, false);
    {
        Animal& her = world.registry.get<Animal>(mother);
        her.due = units::Seconds { 10 };
        her.litter = 3;
        her.mate = father;
    }
    ParkMessages messages;
    usize born = 0;
    for (f32 t = 0; t < 9.5f; t += 0.25f)
        born += step_animals(&world, &ground, { 0.25f }, &messages);
    CHECK(born == 0);
    // She sets off once she next looks about, and the young come a few seconds apart once she is there.
    f32 first_birth = 0, last_birth = 0;
    for (f32 t = 0; t < 60 && born < 3; t += 0.25f)
    {
        const usize now = step_animals(&world, &ground, { 0.25f }, &messages);
        if (now > 0 && born == 0)
            first_birth = t;
        if (now > 0)
        {
            last_birth = t;
            // At the house, give or take stepping aside from the young born beside her.
            CHECK(glm::distance(world.registry.get<Pose>(mother).position, glm::vec3 { 3.5f, 0, 3.5f }) < 1.5f);
        }
        born += now;
    }
    CHECK(born == 3);
    CHECK(last_birth - first_birth == doctest::Approx(2 * kAnimalRates.birth_gap.value));
    const Animal& her = world.registry.get<Animal>(mother);
    CHECK_FALSE(her.due.has_value());
    CHECK(her.litter == 0);
    CHECK(her.job != AnimalJob::Birthing);
    CHECK(her.health.value > 0.9f); // No cost at a house
    CHECK(her.rest.value == doctest::Approx(900).epsilon(0.02));
    std::vector<const Animal*> young;
    for (const auto [e, animal, pose] : world.registry.view<const Animal, const Pose>().each())
        if (animal.mother == mother)
        {
            young.push_back(&animal);
            CHECK_FALSE(animal.adult);
            CHECK(animal.father == father);
            CHECK(animal.species == "zebu");
            CHECK(animal.enclosure == std::optional { 0 });
            CHECK(animal.job != AnimalJob::Crated);
            CHECK(animal.origin == AnimalOrigin::Bred);
        }
    REQUIRE(young.size() == 3);
    CHECK(world.registry.get<Animal>(mother).origin == AnimalOrigin::Bought);
    REQUIRE(messages.list.size() == 4);
    CHECK(messages.list.front().text_key == kAnimalAboutToGiveBirth);
    CHECK(messages.list.front().subject_name == "Zoe");
    for (const ParkMessage& m : messages.list | std::views::drop(1))
    {
        CHECK(m.text_key == kAnimalBorn);
        CHECK(m.subject_name == "Zoe");
        CHECK(std::ranges::any_of(young, [&](const Animal* y) { return y->name == m.other_name; }));
    }
    // Only the first son is named after his father.
    const auto sons = std::ranges::count_if(young, [](const Animal* y) { return y->male; });
    const auto juniors = std::ranges::count_if(young, [](const Animal* y) { return y->name == "Zack Jr"; });
    CHECK(juniors == std::min<i64>(sons, 1));
    for (const Animal* y : young)
        CHECK(y->generation == (y->name == "Zack Jr" ? 2 : 1));
}

TEST_CASE("animals: a due mother who keeps finding no house gives birth where she stands, unannounced, losing health for each young")
{
    SimWorld world;
    const AnimalGround ground = breeding_pens();
    const entt::entity mother = adult(&world, false);
    {
        Animal& her = world.registry.get<Animal>(mother);
        her.due = units::Seconds { 1 };
        her.litter = 2;
    }
    ParkMessages messages;
    usize born = 0;
    f32 first_birth = 0;
    for (f32 t = 0; t < 60 && born < 2; t += 0.25f)
    {
        if (world.registry.get<Animal>(mother).job != AnimalJob::Birthing)
            world.registry.get<Animal>(mother).health = units::Share { 1 }; // Only the births cost her
        const glm::vec3 was = world.registry.get<Pose>(mother).position;
        const usize now = step_animals(&world, &ground, { 0.25f }, &messages);
        if (now > 0 && born == 0)
            first_birth = t;
        if (now > 0)
            CHECK(world.registry.get<Pose>(mother).position == was);
        born += now;
    }
    CHECK(born == 2);
    // Four tries a few seconds apart before she gives up on a house.
    CHECK(first_birth >= kAnimalRates.missed_houses * kAnimalRates.birth_tries.value);
    CHECK(world.registry.get<Animal>(mother).health.value == doctest::Approx(1 - 2 * kAnimalRates.birth_toll.value).epsilon(0.03));
    CHECK(world.registry.get<Animal>(mother).missed_house == 0);
    CHECK(std::ranges::count(messages.list, std::string(kAnimalAboutToGiveBirth), &ParkMessage::text_key) == 0);
    CHECK(std::ranges::count(messages.list, std::string(kAnimalBorn), &ParkMessage::text_key) == 2);
}

TEST_CASE("animals: a son is named after a father who has a son already only if he is the first")
{
    SimWorld world;
    const AnimalGround ground = naming_pens(&world);
    const entt::entity father = adult(&world, true);
    const Animal calf { .species = "zebu", .name = "Zack Jr", .adult = false, .male = true, .enclosure = std::optional { 0 }, .father = father, .generation = 2 };
    (void)add_animal(&world, &calf, { 1, 0, 1 });
    const entt::entity mother = adult(&world, false);
    world.registry.get<Animal>(mother).due = units::Seconds { 1 };
    world.registry.get<Animal>(mother).litter = 8;
    world.registry.get<Animal>(mother).mate = father;
    ParkMessages messages;
    run_cared_for(&world, &ground, 70, &messages);
    for (const auto [e, animal] : world.registry.view<const Animal>().each())
        if (animal.mother == mother)
            CHECK(animal.generation == 1);
}

TEST_CASE("animals: a young animal grows up at its age for it, with a message, and is an adult from then on")
{
    SimWorld world;
    const AnimalGround ground = breeding_pens();
    const Animal zed { .species = "zebu", .name = "Zed", .adult = false, .enclosure = std::optional { 0 }, .grows_up = units::Seconds { 20 } };
    const entt::entity young = add_animal(&world, &zed, { 2, 0, 2 });
    const Animal young_zebu { .species = "zebu", .adult = false, .enclosure = std::optional { 0 } };
    const entt::entity bought = add_animal(&world, &young_zebu, { 2, 0, 2 });
    ParkMessages messages;
    usize changed = 0;
    for (f32 t = 0; t < 19.5f; t += 0.25f)
        changed += step_animals(&world, &ground, { 0.25f }, &messages);
    CHECK_FALSE(world.registry.get<Animal>(young).adult);
    CHECK(changed == 0);
    for (f32 t = 0; t < 1; t += 0.25f)
        changed += step_animals(&world, &ground, { 0.25f }, &messages);
    CHECK(world.registry.get<Animal>(young).adult);
    CHECK(changed == 1);
    REQUIRE(messages.list.size() == 1);
    CHECK(messages.list.front().text_key == kAnimalGrownUp);
    CHECK(messages.list.front().subject_name == "Zed");
    // One bought young grows up after the usual time.
    REQUIRE(world.registry.get<Animal>(bought).grows_up.has_value());
    CHECK(world.registry.get<Animal>(bought).grows_up->value == kAnimalRates.growing_up.value);
    CHECK_FALSE(world.registry.get<Animal>(bought).adult);
}

TEST_CASE("animals: the young grow up at about a parent's age for it")
{
    SimWorld world;
    const AnimalGround ground = naming_pens(&world);
    const Animal father_zebu { .species = "zebu", .male = true, .enclosure = std::optional { 0 }, .grows_up = units::Seconds { 1000 } };
    const entt::entity father = add_animal(&world, &father_zebu, { 2, 0, 2 });
    const Animal mother_zebu { .species = "zebu", .enclosure = std::optional { 0 }, .due = units::Seconds { 1 }, .litter = 20, .mate = father, .grows_up = units::Seconds { 1000 } };
    const entt::entity mother = add_animal(&world, &mother_zebu, { 2, 0, 2 });
    (void)open_crate(&world, father);
    (void)open_crate(&world, mother);
    ParkMessages messages;
    run_cared_for(&world, &ground, 130, &messages);
    usize young = 0;
    for (const auto [e, animal] : world.registry.view<const Animal>().each())
        if (animal.mother == mother)
        {
            ++young;
            REQUIRE(animal.grows_up.has_value());
            CHECK(animal.grows_up->value >= 900);
            CHECK(animal.grows_up->value <= 1100);
        }
    CHECK(young == 20);
}

TEST_CASE("animals: a young animal strolls about near its mother")
{
    SimWorld world;
    AnimalGround ground = two_pens();
    // A wide pen, so a stroll anywhere would take it far off.
    ground.enclosure = [](glm::vec2) -> std::optional<i32> { return 0; };
    ground.somewhere = [](std::optional<i32>, random::RandomState& dice) -> std::optional<glm::vec2> { return glm::vec2 { static_cast<f32>(random::between(&dice, 0.0, 100.0)), static_cast<f32>(random::between(&dice, 0.0, 100.0)) }; };
    const Animal mother_zebu { .species = "zebu", .enclosure = std::optional { 0 } };
    const entt::entity mother = add_animal(&world, &mother_zebu, { 50, 0, 50 });
    const Animal young_zebu { .species = "zebu", .adult = false, .enclosure = std::optional { 0 }, .mother = mother };
    const entt::entity young = add_animal(&world, &young_zebu, { 50, 0, 50 });
    (void)open_crate(&world, mother);
    (void)open_crate(&world, young);
    f32 farthest = 0;
    for (i32 i = 0; i < 300; ++i)
    {
        world.registry.get<Pose>(mother).position = { 50, 0, 50 };
        run(&world, &ground, 1);
        farthest = std::max(farthest, glm::distance(world.registry.get<Pose>(young).position, glm::vec3 { 50, 0, 50 }));
    }
    CHECK(farthest > 0);
    CHECK(farthest <= kAnimalRates.following.value * 2); // Its mother strolls a little before she is put back
}

TEST_CASE("animals: a park's saved young come in at their age, growing up when the park says, and its mothers still carrying")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    save::model::ZooAnimal young { .first_names = "Zia", .generation_suffix = 2, .is_adult = false, .date_of_birth = 360 * 2, .species_life_expectancy = 5, .species = "zebu" };
    young.world = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 2, 0, 3, 1 };
    save::model::ZooAnimal mother { .first_names = "Zoe", .generation_suffix = 1, .is_adult = true, .date_of_birth = -360 * 40, .species_life_expectancy = 30, .species = "zebu", .pregnancy_timer = 360 * 1.5f, .babies_in_womb = 2 };
    mother.world = young.world;
    const std::array saved { young, mother };
    // Five months into the park's calendar.
    import_animals(&world, saved, ground.enclosure, [](const save::model::ZooAnimal& z) { return z.first_names; }, 360 * 5);
    for (const auto [e, a] : world.registry.view<const Animal>().each())
        if (a.name == "Zia")
        {
            CHECK_FALSE(a.adult);
            CHECK(a.generation == 2);
            CHECK(a.age.value == doctest::Approx(3 * kAnimalMonth.value));
            REQUIRE(a.grows_up.has_value());
            CHECK(a.grows_up->value == doctest::Approx(5 * kAnimalMonth.value));
            CHECK_FALSE(a.due.has_value());
        }
        else
        {
            CHECK(a.age.value == doctest::Approx(45 * kAnimalMonth.value));
            REQUIRE(a.due.has_value());
            CHECK(a.due->value == doctest::Approx(1.5f * kAnimalMonth.value));
            CHECK(a.litter == 2);
        }
    // Two months on, the young one grows up.
    ParkMessages messages;
    run(&world, &ground, 2 * kAnimalMonth.value + 1, &messages);
    for (const auto [e, a] : world.registry.view<const Animal>().each())
        if (a.name == "Zia")
            CHECK(a.adult);
}

TEST_CASE("animals: a park's saved animals come in with their care: neglect, the counts of failed trips, their nature")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    // Past the park's warning, its troughs found empty twice, taken three times and out of reach once.
    save::model::ZooAnimal sick { .first_names = "Sid", .is_adult = true, .species_hunger = 15, .species_peep_enjoyment = 4, .species_social = 18, .species = "zebu", .low_health_time = 360 * 1.5f, .colon_fullness = 0.5f, .troughs_found_empty = 2, .troughs_found_taken = 3, .house_out_of_reach = 1, .births_away_from_house = 2, .greed = 0.6f };
    sick.world = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 2, 0, 3, 1 };
    // A park that gave no nature.
    save::model::ZooAnimal well { .first_names = "Wes", .is_adult = true, .species = "zebu" };
    well.world = sick.world;
    const std::array saved { sick, well };
    import_animals(&world, saved, ground.enclosure, [](const save::model::ZooAnimal& z) { return z.first_names; }, 0);
    for (const auto [e, a, care] : world.registry.view<const Animal, const AnimalCare>().each())
        if (a.name == "Sid")
        {
            CHECK(care.neglected.value == doctest::Approx(1.5f * kAnimalMonth.value));
            CHECK(care.warned == (care.neglected >= kAnimalCareRates.warning));
            CHECK(care.turned_away == 3);
            CHECK(care.out_of_reach == 1);
            CHECK(a.empty_troughs == 2);
            CHECK(a.missed_house == 2);
            CHECK(a.dung_in.value == doctest::Approx(kAnimalRates.dung.value / 2));
            CHECK(care.nature_kept);
            CHECK(care.appetite == 15);
            CHECK(care.sociability == 18);
            CHECK(care.appeal == 4);
            CHECK(care.greed == doctest::Approx(0.6f)); // Kept raw
        }
        else
        {
            CHECK(care.neglected.value == 0);
            CHECK_FALSE(care.warned);
            CHECK_FALSE(care.nature_kept);
            CHECK(a.dung_in.value == doctest::Approx(kAnimalRates.dung.value));
        }
}

TEST_CASE("animals: a park's saved animals come in with their rest after a birth, which were bred, and their families")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    using save::model::PeopleRef;
    save::model::ZooAnimal father { .id = 10, .first_names = "Zack", .is_male = true, .is_adult = true, .species = "zebu" };
    save::model::ZooAnimal mother { .id = 11, .first_names = "Zoe", .is_adult = true, .species = "zebu", .pregnancy_timer = 360, .babies_in_womb = 1, .dont_breed_timer = -5, .mate = PeopleRef { 10 } };
    save::model::ZooAnimal rested { .id = 12, .first_names = "Zara", .is_adult = true, .species = "zebu", .dont_breed_timer = 360 * 2, .mate = PeopleRef { 10 } };
    save::model::ZooAnimal young { .id = 13, .first_names = "Zia", .is_adult = false, .species = "zebu", .flags = 1 | 2, .mother = PeopleRef { 11 }, .father = PeopleRef { 10 } };
    save::model::ZooAnimal orphan { .id = 14, .first_names = "Zed", .is_adult = false, .species = "zebu", .flags = 2, .mother = PeopleRef { 99 } };
    const std::array saved { father, mother, rested, young, orphan };
    import_animals(&world, saved, ground.enclosure, [](const save::model::ZooAnimal& z) { return z.first_names; }, 0);
    const auto named = [&](std::string_view name) {
        const auto view = world.registry.view<const Animal>();
        const auto found = std::ranges::find_if(view, [&](entt::entity e) { return view.get<const Animal>(e).name == name; });
        REQUIRE(found != view.end());
        return *found;
    };
    const Animal& her = world.registry.get<Animal>(named("Zoe"));
    CHECK(her.rest.value == 0);
    CHECK(her.mate == named("Zack"));
    CHECK(her.origin == AnimalOrigin::Bought);
    const Animal& zara = world.registry.get<Animal>(named("Zara"));
    CHECK(zara.rest.value == doctest::Approx(2 * kAnimalMonth.value));
    CHECK(zara.mate == entt::null); // Not carrying
    const Animal& zia = world.registry.get<Animal>(named("Zia"));
    CHECK(zia.origin == AnimalOrigin::Bred);
    CHECK(zia.mother == named("Zoe"));
    CHECK(zia.father == named("Zack"));
    const Animal& zed = world.registry.get<Animal>(named("Zed"));
    CHECK(zed.origin == AnimalOrigin::Bought);
    CHECK(zed.mother == entt::null);
}

TEST_CASE("animals: a park's saved animal comes in with its adopters and guests' latest thoughts about it")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    using save::model::PeopleRef;
    // Guest 20 is still in the park; guest 21 adopted it and left.
    std::array<save::model::Guest, 1> people { };
    people[0].person.id = 20;
    people[0].person.name = "Ann B";
    const std::array<entt::entity, 1> guests { world.registry.create() };
    save::model::ZooAnimal zebu { .id = 10, .first_names = "Zack", .is_adult = true, .adoption_fee = 150, .adopters = { { .guest = PeopleRef { 20 }, .name = "Ann B", .fee = 125 }, { .guest = { }, .name = "Cy D", .fee = 100 } }, .species = "zebu" };
    // A ring of thoughts, its newest in the middle, an empty slot and one by a guest gone.
    zebu.thoughts[0] = { .about = PeopleRef { 10 }, .other = PeopleRef { 20 }, .id = std::to_underlying(ThoughtKind::SeeAnimal), .time = 700, .variant = 3 };
    zebu.thoughts[1] = { .about = PeopleRef { 10 }, .other = PeopleRef { 20 }, .id = std::to_underlying(ThoughtKind::AnimalIsBoring), .time = 710, .variant = 4 };
    zebu.thoughts[2] = { .about = PeopleRef { 10 }, .other = { }, .id = std::to_underlying(ThoughtKind::SeeAnimal), .time = 520, .variant = 5 };
    const std::array saved { zebu };
    import_animals(&world, saved, ground.enclosure, [](const save::model::ZooAnimal& z) { return z.first_names; }, 720, people, guests);
    const entt::entity e = world.registry.view<const Animal>().front();

    const auto* adoption = world.registry.try_get<Adoption>(e);
    REQUIRE(adoption != nullptr);
    CHECK(adoption->fee.value == 150);
    REQUIRE(adoption->adopters.size() == 2);
    CHECK(adoption->adopters[0].guest == guests[0]);
    CHECK(adoption->adopters[0].name == "Ann B");
    CHECK(adoption->adopters[0].signed_at.value == 125);
    CHECK(adoption->adopters[1].guest == entt::null);
    CHECK(adoption->adopters[1].name == "Cy D");

    const auto* thoughts = world.registry.try_get<AnimalThoughts>(e);
    REQUIRE(thoughts != nullptr);
    REQUIRE(thoughts->recent.size() == 3);
    CHECK(thoughts->recent[0].kind == ThoughtKind::AnimalIsBoring);
    CHECK(thoughts->recent[0].guest == "Ann B");
    CHECK(thoughts->recent[0].variant == 4);
    // Had before the run, by as long as the park's calendar says.
    CHECK(thoughts->recent[0].time.value == doctest::Approx(-10.0f / save::model::GameClock::kUnitsPerMonth * kAnimalMonth.value));
    CHECK(thoughts->recent[1].kind == ThoughtKind::SeeAnimal);
    CHECK(thoughts->recent[1].variant == 3);
    CHECK(thoughts->recent[2].guest.empty());
}

TEST_CASE("animals: two animals of an enclosure now and then play together, facing each other, then go their ways")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    const Animal animal { .species = "zebu", .enclosure = std::optional { 0 } };
    const entt::entity a = add_animal(&world, &animal, { 1, 0, 1 });
    const entt::entity b = add_animal(&world, &animal, { 3, 0, 3 });
    const Animal fenced_zebu { .species = "zebu", .enclosure = std::optional { 1 } };
    (void)add_animal(&world, &fenced_zebu, { 12, 0, 2 }); // Too far, behind a fence
    auto& r = world.registry;
    bool played = false;
    for (i32 i = 0; i < 2400 && !played; ++i)
    {
        run(&world, &ground, 0.25f);
        const Animal& one = r.get<Animal>(a);
        const Animal& two = r.get<Animal>(b);
        if (one.job != AnimalJob::Playing || two.job != AnimalJob::Playing || one.busy.value >= kAnimalRates.playing.value || two.busy.value >= kAnimalRates.playing.value)
            continue;
        // Together: each other's partners, side by side and facing.
        played = true;
        CHECK(one.partner == b);
        CHECK(two.partner == a);
        const Pose& p = r.get<Pose>(a);
        const Pose& q = r.get<Pose>(b);
        CHECK(glm::distance(p.position, q.position) == doctest::Approx(kAnimalRates.play_apart.value).epsilon(0.05));
        CHECK(std::sin(p.heading.value) == doctest::Approx((q.position.x - p.position.x) / glm::distance(p.position, q.position)).epsilon(0.01));
        CHECK(std::sin(q.heading.value) == doctest::Approx((p.position.x - q.position.x) / glm::distance(p.position, q.position)).epsilon(0.01));
    }
    REQUIRE(played);
    run(&world, &ground, kAnimalRates.playing.value + 0.5f);
    CHECK(r.get<Animal>(a).job != AnimalJob::Playing);
    CHECK(r.get<Animal>(b).job != AnimalJob::Playing);
    CHECK(r.get<Animal>(a).partner == entt::null);
}

TEST_CASE("animals: an animal whose playmate is taken off stops playing")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    const Animal idle_zebu { .species = "zebu", .enclosure = std::optional { 0 }, .job = AnimalJob::Idle };
    const entt::entity a = add_animal(&world, &idle_zebu, { 1, 0, 1 });
    const entt::entity b = add_animal(&world, &idle_zebu, { 3, 0, 3 });
    auto& r = world.registry;
    r.get<Animal>(a) = { .species = "zebu", .enclosure = std::optional { 0 }, .job = AnimalJob::Playing, .goal = { 2, 0, 2 }, .busy = kAnimalRates.playing, .partner = b };
    r.get<Animal>(b).job = AnimalJob::Crated;
    run(&world, &ground, 2);
    CHECK(r.get<Animal>(a).job != AnimalJob::Playing);
    CHECK(r.get<Animal>(a).partner == entt::null);
}

TEST_CASE("animals: after eating it stands while it gets up")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    const entt::entity e = animal_at_home(&world, &ground);
    auto& r = world.registry;
    r.get<Animal>(e).hunger = { 0.9f };
    bool fed = false;
    for (i32 i = 0; i < 400; ++i)
    {
        const bool eating = r.get<Animal>(e).job == AnimalJob::Feeding;
        run(&world, &ground, 0.25f);
        if (eating && r.get<Animal>(e).job == AnimalJob::Idle)
        {
            fed = true;
            CHECK(r.get<Animal>(e).busy.value >= kAnimalRates.getting_up.value - 0.25f);
            break;
        }
    }
    CHECK(fed);
}

TEST_CASE("animals: people on open ground run from a dangerous animal where they stand, as near as its danger reaches")
{
    struct Case
    {
        u8 danger = 0;
        glm::vec3 animal { 0.0f };
        bool escaped = false;
        glm::vec3 guest { 0.0f };
        bool running = false;
        bool runs = false;
    };
    // Enclosure 0 is the square from (0, 0) to (4, 4); outside it, the open ground of the park.
    for (const Case c : {
             Case { .danger = 3, .animal = { 1, 0, 1 }, .guest = { 3, 0, 3 }, .runs = true },  // In its enclosure
             Case { .danger = 1, .animal = { 1, 0, 1 }, .guest = { 3, 0, 3 }, .runs = false }, // Harmless
             Case { .danger = 3, .animal = { 1, 0, 1 }, .guest = { 6, 0, 1 }, .runs = false }, // Outside its fence
             Case { .danger = 2, .animal = { 20, 0, 2 }, .escaped = true, .guest = { 35, 0, 2 }, .runs = true },
             Case { .danger = 2, .animal = { 20, 0, 2 }, .escaped = true, .guest = { 45, 0, 2 }, .runs = false }, // Beyond its reach
             Case { .danger = 3, .animal = { 20, 0, 2 }, .escaped = true, .guest = { 45, 0, 2 }, .runs = true },
             Case { .danger = 3, .animal = { 6, 0, 2 }, .escaped = true, .guest = { 3, 0, 2 }, .runs = false },                    // Fenced in from it
             Case { .danger = 2, .animal = { 20, 0, 2 }, .escaped = true, .guest = { 45, 0, 2 }, .running = true, .runs = true },  // Running on
             Case { .danger = 2, .animal = { 20, 0, 2 }, .escaped = true, .guest = { 55, 0, 2 }, .running = true, .runs = false }, // Far enough
         })
    {
        CAPTURE(c.danger);
        CAPTURE(c.guest.x);
        SimWorld world;
        const AnimalGround ground = two_pens();
        auto& r = world.registry;
        const Animal rhino { .species = "Rhino", .enclosure = c.escaped ? std::nullopt : std::optional { 0 }, .escaped = c.escaped };
        const entt::entity animal = add_animal(&world, &rhino, c.animal);
        r.get<Animal>(animal).job = AnimalJob::Idle; // Out of its crate
        r.emplace<Danger>(animal, Danger { .by_age = { c.danger, c.danger, 0, 0 } });
        const entt::entity guest = r.create();
        r.emplace<Visitor>(guest);
        r.emplace<Pose>(guest, Pose { .position = c.guest });
        r.emplace<Dropped>(guest, Dropped { .fleeing = units::Seconds { c.running ? 0.1f : 0.0f } });
        ParkMessages messages;
        step_animals(&world, &ground, { 0.25f }, &messages);
        CHECK((r.get<Dropped>(guest).fleeing.value > 0.1f) == c.runs);
        if (c.runs)
            CHECK(r.get<Dropped>(guest).fled == glm::vec2 { r.get<Pose>(animal).position.x, r.get<Pose>(animal).position.z });
    }
}

namespace
{
    /// Flat ground, one unit to a tile: enclosure 0 the square from (0, 0) to (10, 10), with a rock wall across
    /// x = 5 from z = 0 to 8 that animals keep off.
    AnimalGround walled_pen()
    {
        return {
            .height = [](glm::vec2) { return 0.0f; },
            .enclosure = [](glm::vec2 p) -> std::optional<i32> {
                if (p.x >= 0 && p.x < 10 && p.y >= 0 && p.y < 10)
                    return 0;
                return std::nullopt;
            },
            .walkable = [](glm::vec2 p) { return !(p.x >= 5 && p.x < 6 && p.y < 8); },
            .grid = { .origin = { 0, 0 }, .size = { 1, 1 }, .cols = 10, .rows = 10 },
        };
    }
} // namespace

TEST_CASE("animals: an animal finds its way round what stands between it and its goal")
{
    SimWorld world;
    const AnimalGround ground = walled_pen();
    auto& r = world.registry;
    const Animal zebu { .species = "zebu", .enclosure = std::optional { 0 } };
    const entt::entity e = add_animal(&world, &zebu, { 2, 0, 2 });
    REQUIRE(open_crate(&world, e));
    r.get<Animal>(e).job = AnimalJob::Strolling;
    r.get<Animal>(e).goal = { 8, 0, 2 };
    ParkMessages messages;
    f32 farthest = 0;
    for (i32 i = 0; i < 400 && r.get<Animal>(e).job == AnimalJob::Strolling; ++i)
    {
        step_animals(&world, &ground, { 0.25f }, &messages);
        const glm::vec3 at = r.get<Pose>(e).position;
        REQUIRE(ground.walkable({ at.x, at.z }));
        farthest = std::max(farthest, at.z);
    }
    CHECK(r.get<Animal>(e).job == AnimalJob::Idle);
    CHECK(glm::distance(r.get<Pose>(e).position, glm::vec3 { 8, 0, 2 }) < 0.01f);
    CHECK(farthest >= 8); // Round the end of the wall
}

TEST_CASE("animals: an animal goes into its house and out again by the door")
{
    SimWorld world;
    const AnimalGround ground = walled_pen();
    auto& r = world.registry;
    // The house fills (7, 1) to (9, 3), its door in the middle of its wall facing +z.
    const AnimalHouse animal_house { .enclosure = std::optional { 0 }, .troughs = { 8, 0, 2 }, .low = { 7, 1 }, .high = { 9, 3 }, .door = glm::vec3 { 8, 0, 3 } };
    (void)add_animal_house(&world, &animal_house, { 9.5f, 0, 9.5f });
    const Animal zebu { .species = "zebu", .enclosure = std::optional { 0 }, .hunger = { 1 } };
    const entt::entity e = add_animal(&world, &zebu, { 8, 0, 0.5f });
    REQUIRE(open_crate(&world, e));
    ParkMessages messages;
    bool by_door = false;
    const auto in_house = [](glm::vec3 at) { return at.x > 7 && at.x < 9 && at.z > 1 && at.z < 3; };
    glm::vec3 was = r.get<Pose>(e).position;
    for (i32 i = 0; i < 400 && !(r.get<Animal>(e).job == AnimalJob::Feeding && r.get<Pose>(e).position == r.get<Animal>(e).goal); ++i)
    {
        step_animals(&world, &ground, { 0.25f }, &messages);
        const glm::vec3 at = r.get<Pose>(e).position;
        if (in_house(at) && !in_house(was))
            by_door = was.z >= 3; // Came in across the door's wall
        was = at;
    }
    CHECK(r.get<Animal>(e).job == AnimalJob::Feeding);
    CHECK(in_house(r.get<Pose>(e).position));
    CHECK(by_door);

    // Out again, by the door, to a spot behind the house.
    r.get<Animal>(e).job = AnimalJob::Strolling;
    r.get<Animal>(e).goal = { 8, 0, 0.5f };
    bool out_by_door = false;
    for (i32 i = 0; i < 400 && r.get<Animal>(e).job == AnimalJob::Strolling; ++i)
    {
        step_animals(&world, &ground, { 0.25f }, &messages);
        const glm::vec3 at = r.get<Pose>(e).position;
        if (!in_house(at) && in_house(was))
            out_by_door = at.z >= 3;
        was = at;
    }
    CHECK(out_by_door);
    CHECK(glm::distance(r.get<Pose>(e).position, glm::vec3 { 8, 0, 0.5f }) < 0.01f);
}

TEST_CASE("animals: two animals standing on one spot step apart till side by side")
{
    SimWorld world;
    const AnimalGround ground = walled_pen();
    auto& r = world.registry;
    const Animal zebu { .species = "zebu", .enclosure = std::optional { 0 } };
    const entt::entity a = add_animal(&world, &zebu, { 2, 0, 2 });
    const entt::entity b = add_animal(&world, &zebu, { 2, 0, 2 });
    for (const entt::entity e : { a, b })
    {
        REQUIRE(open_crate(&world, e));
        r.get<Animal>(e).busy = units::Seconds { 100 }; // Standing about
        r.emplace<AnimalBuild>(e, AnimalBuild { .half_width = { 0.6f } });
    }
    ParkMessages messages;
    step_animals(&world, &ground, { 0.25f }, &messages);
    CHECK(glm::distance(r.get<Pose>(a).position, r.get<Pose>(b).position) == doctest::Approx(1.2f));
    step_animals(&world, &ground, { 0.25f }, &messages);
    CHECK(glm::distance(r.get<Pose>(a).position, r.get<Pose>(b).position) == doctest::Approx(1.2f));
}

TEST_CASE("animals: an animal turns on the spot as fast as the turn motion it began with")
{
    SimWorld world;
    const AnimalGround ground = two_pens();
    auto& r = world.registry;
    const Animal zebu { .species = "zebu", .enclosure = std::optional { 0 } };
    const entt::entity e = add_animal(&world, &zebu, { 1, 0, 1 });
    REQUIRE(open_crate(&world, e));
    r.emplace<AnimalBuild>(e, AnimalBuild { .turning = { units::TurnRate { 1 }, units::TurnRate { 2 }, units::TurnRate { 0.5f } } });
    r.get<Animal>(e).job = AnimalJob::Strolling;
    r.get<Animal>(e).goal = { 1, 0, 3 };
    r.get<Pose>(e).heading.value = std::numbers::pi_v<f32>; // Facing away: the largest turn
    ParkMessages messages;
    step_animals(&world, &ground, { 0.25f }, &messages);
    CHECK(std::abs(r.get<Pose>(e).heading.value) == doctest::Approx(std::numbers::pi_v<f32> - 0.125f));
    // Well under 90 degrees left, it keeps the rate it began with.
    r.get<Pose>(e).heading.value = 0.5f;
    step_animals(&world, &ground, { 0.25f }, &messages);
    CHECK(r.get<Pose>(e).heading.value == doctest::Approx(0.375f));
    CHECK(turn_step({ 0.3f }) == 0);
    CHECK(turn_step({ -1.0f }) == 1);
    CHECK(turn_step({ 2.0f }) == 2);
}
