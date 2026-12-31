// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/animal_care.hpp"

#include "core/types.hpp"
#include "simulation/animals.hpp"
#include "simulation/components.hpp"
#include "simulation/park/messages.hpp"
#include "simulation/staff/care.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <doctest/doctest.h>
#include <string>
#include <vector>

using namespace rct3;
using namespace rct3::simulation;
using namespace rct3::simulation::park;

namespace
{
    /// Flat ground, one unit to a tile: enclosure 0 the square from (0, 0) to (10, 10), 100 tiles with no plants.
    AnimalGround pen()
    {
        return {
            .height = [](glm::vec2) { return 0.0f; },
            .enclosure = [](glm::vec2 p) -> std::optional<i32> {
                if (p.x >= 0 && p.x < 10 && p.y >= 0 && p.y < 10)
                    return 0;
                return std::nullopt;
            },
            .somewhere = [](std::optional<i32> which, random::RandomState& dice) -> std::optional<glm::vec2> {
                if (which != 0)
                    return std::nullopt;
                return glm::vec2 { static_cast<f32>(random::between(&dice, 0.0, 10.0)), static_cast<f32>(random::between(&dice, 0.0, 10.0)) };
            },
        };
    }

    constexpr std::array<EnclosureSite, 1> kRoomy { EnclosureSite { .tiles = 100, .plants = 20 } };

    void run(SimWorld* world, const AnimalGround* ground, std::span<const EnclosureSite> sites, f32 seconds, ParkMessages* messages)
    {
        for (f32 t = 0; t < seconds; t += 0.25f)
        {
            step_animals(world, ground, { 0.25f }, messages);
            step_animal_care(world, sites, { 0.25f }, messages);
            ++world->tick;
        }
    }

    void run(SimWorld* world, const AnimalGround* ground, std::span<const EnclosureSite> sites, f32 seconds)
    {
        ParkMessages messages;
        run(world, ground, sites, seconds, &messages);
    }

    /// A house of kind `kind` in enclosure 0 with its troughs at (5, 5) and its keeper's hut at (9, 9). Returns its keeper.
    entt::entity house_of(SimWorld* world, std::string kind)
    {
        const AnimalHouse animal_house { .enclosure = std::optional { 0 }, .troughs = { 5, 0, 5 }, .low = { 4, 4 }, .high = { 6, 6 } };
        const entt::entity keeper = add_animal_house(world, &animal_house, { 5, 0, 6 });
        world->registry.emplace<HouseCare>(world->registry.get<KeeperDuty>(keeper).house, HouseCare { .kind = std::move(kind), .hut = glm::vec3 { 9, 0, 9 } });
        return keeper;
    }

    /// An animal of `species` in enclosure 0 at `at`, eating at houses of kind `house`, wanting `space` tiles, out of
    /// its crate.
    entt::entity animal(SimWorld* world, std::string species, std::string house, i32 space, i32 sociability, glm::vec3 at)
    {
        const Animal animal { .species = std::move(species), .enclosure = std::optional { 0 } };
        const entt::entity e = add_animal(world, &animal, at);
        world->registry.emplace<AnimalCare>(e, AnimalCare { .house = std::move(house), .space = space, .sociability = sociability });
        (void)open_crate(world, e);
        return e;
    }

    bool found(const SimWorld* world, Finding finding, entt::entity about)
    {
        const auto* findings = world->registry.ctx().find<Findings>();
        return findings != nullptr && std::ranges::contains(findings->found, Findings::Found { finding, about });
    }

    void inspect(SimWorld* world)
    {
        world->registry.emplace<Staff>(world->registry.create(), Staff { .role = StaffRole::Inspector });
    }
} // namespace

TEST_CASE("animal care: an animal with only the wrong kind of house starves, and the inspector says it needs its own")
{
    SimWorld world;
    const AnimalGround ground = pen();
    inspect(&world);
    (void)house_of(&world, "Burrow");
    const entt::entity e = animal(&world, "zebu", "Stable", 10, 0, { 2, 0, 2 });
    const entt::entity fed = animal(&world, "wombat", "burrow", 10, 0, { 3, 0, 2 });
    run(&world, &ground, kRoomy, kAnimalRates.hungry.value + kAnimalRates.sickening.value / 2);
    auto& r = world.registry;
    CHECK(r.get<Animal>(e).hunger.value >= 1);
    CHECK(r.get<Animal>(e).health.value < 0.75f);
    CHECK(r.get<Animal>(fed).hunger.value < 1);
    CHECK(found(&world, Finding::AnimalNeedsHouse, e));
    CHECK_FALSE(found(&world, Finding::AnimalNeedsHouse, fed));
}

TEST_CASE("animal care: crowding an enclosure lowers its animals' habitat, and marks it overcrowded for the inspector")
{
    SimWorld world;
    const AnimalGround ground = pen();
    inspect(&world);
    (void)house_of(&world, "");
    const entt::entity first = animal(&world, "zebu", "", 60, 8, { 2, 0, 2 });
    run(&world, &ground, kRoomy, 1);
    const f32 alone = world.registry.get<AnimalCare>(first).habitat.value;
    CHECK(alone > 0.9f);
    for (i32 i = 0; i < 6; ++i)
        (void)animal(&world, "zebu", "", 60, 8, { 3, 0, static_cast<f32>(i) + 1 });
    run(&world, &ground, kRoomy, 1);
    const AnimalCare& care = world.registry.get<AnimalCare>(first);
    CHECK(care.habitat.value < alone - 0.2f);
    CHECK(care.most_health.value < 1);
    CHECK(care.crowded);
    CHECK_FALSE(care.cramped);
    // The inspector tells of it only looking in through a gallery.
    const auto* told = world.registry.ctx().find<Findings>();
    CHECK((told == nullptr || !std::ranges::contains(told->found, Finding::EnclosureOvercrowded, &Findings::Found::finding)));
}

TEST_CASE("animal care: an enclosure smaller than one animal of its species wants is too small")
{
    SimWorld world;
    const AnimalGround ground = pen();
    inspect(&world);
    const entt::entity e = animal(&world, "zebu", "", 150, 8, { 2, 0, 2 });
    const entt::entity small = animal(&world, "hare", "", 50, 8, { 3, 0, 2 });
    run(&world, &ground, kRoomy, 1);
    CHECK(world.registry.get<AnimalCare>(e).cramped);
    CHECK_FALSE(world.registry.get<AnimalCare>(small).cramped);
}

TEST_CASE("animal care: water is room only as far as an animal uses it, hard ground makes a poorer habitat, and plants count for nothing")
{
    const auto habitat_in = [](EnclosureSite site, i32 water_use) {
        SimWorld world;
        const AnimalGround ground = pen();
        const entt::entity e = animal(&world, "zebu", "", 100, 8, { 2, 0, 2 });
        world.registry.get<AnimalCare>(e).water_use = water_use;
        const std::array<EnclosureSite, 1> sites { site };
        run(&world, &ground, sites, 1);
        return world.registry.get<AnimalCare>(e).habitat.value;
    };
    // 100 tiles, 20 planted: half of them lake.
    const f32 land = habitat_in({ .tiles = 100, .plants = 20 }, 0);
    const f32 swimmer = habitat_in({ .tiles = 100, .plants = 20, .water = 50 }, 20);
    const f32 walker = habitat_in({ .tiles = 100, .plants = 20, .water = 50 }, 0);
    CHECK(land == doctest::Approx(1));
    CHECK(habitat_in({ .tiles = 100 }, 0) == doctest::Approx(1));
    CHECK(swimmer == doctest::Approx(0.7f));
    CHECK(walker == doctest::Approx(0.5f));
    // Concrete over half the ground (-1 a tile) halves the whole; natural ground (0 or more) takes nothing.
    CHECK(habitat_in({ .tiles = 100, .plants = 20, .ground = -50 }, 0) == doctest::Approx(0.5f));
    CHECK(habitat_in({ .tiles = 100, .plants = 20, .ground = 30 }, 0) == doctest::Approx(1));
}

TEST_CASE("animal care: a social animal alone loses health it does not mend, where one with company keeps well")
{
    SimWorld world;
    const AnimalGround ground = pen();
    inspect(&world);
    (void)house_of(&world, "");
    const entt::entity lone = animal(&world, "zebu", "", 10, 16, { 2, 0, 2 });
    auto& r = world.registry;
    r.get<Animal>(lone).health = { 1 };
    run(&world, &ground, kRoomy, 300);
    CHECK(r.get<Animal>(lone).loneliness.value == doctest::Approx(0.8f));
    CHECK(r.get<Animal>(lone).health.value < 0.8f);

    SimWorld herd_world;
    (void)house_of(&herd_world, "");
    std::vector<entt::entity> herd;
    for (i32 i = 0; i < 5; ++i)
        herd.push_back(animal(&herd_world, "zebu", "", 10, 16, { 2, 0, static_cast<f32>(i) + 1 }));
    run(&herd_world, &ground, kRoomy, 300);
    CHECK(herd_world.registry.get<Animal>(herd[0]).loneliness.value == 0);
    CHECK(herd_world.registry.get<Animal>(herd[0]).health.value > 0.9f);
}

TEST_CASE("animal care: an animal that wants little company is annoyed by a crowd of other animals")
{
    SimWorld world;
    const AnimalGround ground = pen();
    inspect(&world);
    const entt::entity loner = animal(&world, "panther", "", 10, 2, { 2, 0, 2 });
    for (i32 i = 0; i < 5; ++i)
        (void)animal(&world, "zebu", "", 10, 16, { 4, 0, static_cast<f32>(i) + 1 });
    run(&world, &ground, kRoomy, 1);
    CHECK(world.registry.get<AnimalCare>(loner).annoyed);
}

TEST_CASE("animal care: a neglected animal brings a warning, then is crated and lifted away; one that mends in time is not")
{
    SimWorld world;
    const AnimalGround ground = pen();
    const entt::entity e = animal(&world, "zebu", "", 10, 0, { 2, 0, 2 });
    auto& r = world.registry;
    r.get<Animal>(e).name = "Zed";
    r.get<Animal>(e).health = { 0.05f };
    r.get<Animal>(e).hunger = { 1 };
    ParkMessages messages;
    const auto posted = [&](std::string_view key) { return std::ranges::count_if(messages.list, [&](const ParkMessage& m) { return m.text_key == key && m.subject_name == "Zed"; }); };
    run(&world, &ground, kRoomy, kAnimalCareRates.warning.value + 1, &messages);
    CHECK(posted(kAboutToBeConfiscated) == 1);
    CHECK(posted(kConfiscated) == 0);
    CHECK(r.valid(e));
    run(&world, &ground, kRoomy, kAnimalCareRates.confiscation.value - kAnimalCareRates.warning.value, &messages);
    CHECK(posted(kAboutToBeConfiscated) == 1);
    CHECK(posted(kConfiscated) == 1);
    // Its crate rises under the helicopter, shut, and is gone once up.
    REQUIRE(r.valid(e));
    CHECK(r.get<Animal>(e).job == AnimalJob::Crated);
    REQUIRE(r.get<AnimalCare>(e).lifted.has_value());
    run(&world, &ground, kRoomy, kAnimalRates.delivery.value / 2, &messages);
    REQUIRE(r.valid(e));
    CHECK(r.get<Animal>(e).job == AnimalJob::Crated);
    CHECK(r.get<AnimalCare>(e).lifted->value > 0);
    run(&world, &ground, kRoomy, kAnimalRates.delivery.value / 2 + 1, &messages);
    CHECK_FALSE(r.valid(e));
    CHECK(posted(kConfiscated) == 1);

    // Fed again by a keeper after the warning, it mends and stays.
    SimWorld kept;
    (void)house_of(&kept, "");
    const entt::entity k = animal(&kept, "zebu", "", 10, 0, { 2, 0, 2 });
    kept.registry.get<Animal>(k).health = { 0.05f };
    kept.registry.get<Animal>(k).hunger = { 1 };
    ParkMessages told;
    run(&kept, &ground, kRoomy, kAnimalCareRates.confiscation.value * 2, &told);
    CHECK(kept.registry.valid(k));
    CHECK(kept.registry.get<Animal>(k).health.value > kAnimalCareRates.neglect.value);
}

TEST_CASE("animal care: an animal finding every trough of its house taken goes without, and the inspector says so")
{
    SimWorld world;
    const AnimalGround ground = pen();
    inspect(&world);
    (void)house_of(&world, "");
    std::vector<entt::entity> herd;
    for (i32 i = 0; i < kAnimalCareRates.places + 1; ++i)
        herd.push_back(animal(&world, "zebu", "", 1, 20, { 5, 0, 5 }));
    auto& r = world.registry;
    for (const entt::entity e : herd)
    {
        Animal& a = r.get<Animal>(e);
        a.job = AnimalJob::Feeding;
        a.goal = { 5, 0, 5 };
        a.busy = { 1000 };
    }
    const entt::entity late = herd.back();
    r.get<Animal>(late).job = AnimalJob::Idle;
    r.get<Animal>(late).hunger = { 0.9f };
    ParkMessages messages;
    for (i32 i = 0; i < kAnimalCareRates.tries && !found(&world, Finding::HouseFull, late); ++i)
    {
        r.get<Animal>(late).job = AnimalJob::Idle;
        r.get<Animal>(late).busy = { };
        step_animals(&world, &ground, { 0.25f }, &messages);
    }
    CHECK(r.get<Animal>(late).job != AnimalJob::Feeding);
    CHECK(found(&world, Finding::HouseFull, late));
}

TEST_CASE("animal care: an animal with a cliff between it and its house cannot reach it")
{
    SimWorld world;
    AnimalGround ground = pen();
    ground.height = [](glm::vec2 p) { return p.x >= 4 ? 10.0f : 0.0f; };
    inspect(&world);
    (void)house_of(&world, "");
    const entt::entity e = animal(&world, "zebu", "", 1, 20, { 1, 0, 5 });
    auto& r = world.registry;
    r.get<Animal>(e).hunger = { 0.9f };
    ParkMessages messages;
    for (i32 i = 0; i < kAnimalCareRates.tries; ++i)
    {
        r.get<Animal>(e).job = AnimalJob::Idle;
        r.get<Animal>(e).busy = { };
        r.get<Pose>(e).position = { 1, 0, 5 };
        step_animals(&world, &ground, { 0.25f }, &messages);
        CHECK(r.get<Animal>(e).job != AnimalJob::Feeding);
    }
    CHECK(found(&world, Finding::CannotReachHouse, e));
}

TEST_CASE("animal care: a keeper changing from filling troughs to clearing dung fetches the shovel from the hut first")
{
    SimWorld world;
    const AnimalGround ground = pen();
    const entt::entity keeper = house_of(&world, "");
    auto& r = world.registry;
    const entt::entity d = r.create();
    r.emplace<Dung>(d, Dung { std::optional { 0 } });
    r.emplace<Pose>(d, Pose { .position = { 2, 0, 2 }, .was = { 2, 0, 2 } });
    r.get<KeeperDuty>(keeper).busy = { };
    bool swapped = false;
    ParkMessages messages;
    for (i32 i = 0; i < 400 && r.valid(d); ++i)
    {
        step_animals(&world, &ground, { 0.25f }, &messages);
        const KeeperDuty& duty = r.get<KeeperDuty>(keeper);
        if (duty.job == KeeperJob::Swapping)
        {
            swapped = true;
            CHECK(duty.goal == glm::vec3 { 9, 0, 9 });
        }
    }
    CHECK(swapped);
    CHECK_FALSE(r.valid(d));
    CHECK(r.get<KeeperTool>(keeper).holding == KeeperJob::Clearing);
}

TEST_CASE("animal care: a keeper with no hut to reach clears with the tool in hand, and the inspector says so")
{
    SimWorld world;
    const AnimalGround ground = pen();
    inspect(&world);
    const entt::entity keeper = house_of(&world, "");
    auto& r = world.registry;
    r.get<HouseCare>(r.get<KeeperDuty>(keeper).house).hut.reset();
    const entt::entity d = r.create();
    r.emplace<Dung>(d, Dung { std::optional { 0 } });
    r.emplace<Pose>(d, Pose { .position = { 2, 0, 2 }, .was = { 2, 0, 2 } });
    r.get<KeeperDuty>(keeper).busy = { };
    ParkMessages messages;
    for (i32 i = 0; i < 400 && r.valid(d); ++i)
    {
        step_animals(&world, &ground, { 0.25f }, &messages);
        REQUIRE(r.get<KeeperDuty>(keeper).job != KeeperJob::Swapping);
    }
    CHECK_FALSE(r.valid(d));
    CHECK(found(&world, Finding::KeeperCantReachHut, keeper));
}

TEST_CASE("animal care: an untrained keeper takes longer at a job than a trained one")
{
    CHECK(at_training({ 10 }, staff::kMostTraining).value == doctest::Approx(10));
    CHECK(at_training({ 10 }, 0).value > 10);
    CHECK(at_training({ 10 }, 1).value > at_training({ 10 }, 2).value);
}

TEST_CASE("animal care: animals of a species differ a little in appetite and sociability, near their species'")
{
    random::RandomState dice = random::seeded(random::Seed { 7 });
    std::vector<i32> appetites;
    for (i32 i = 0; i < 40; ++i)
    {
        const AnimalCare care = care_for({ .space = 60, .appetite = 8, .sociability = 14 }, "Stable", &dice);
        CHECK(care.space == 60);
        CHECK(care.house == "Stable");
        CHECK(std::abs(care.appetite - 8) <= kAnimalCareRates.spread);
        CHECK(std::abs(care.sociability - 14) <= kAnimalCareRates.spread);
        appetites.push_back(care.appetite);
    }
    CHECK(std::ranges::min(appetites) != std::ranges::max(appetites));
}

TEST_CASE("animal care: an animal is content with a herd of its kind up to a size by its sociability, and a few others")
{
    // Sociability 10 welcomes a herd of 8, itself among them, and 3 of other kinds.
    CHECK(contentment(10, { }).value == doctest::Approx(0.5f));
    CHECK(contentment(10, { .own = 7 }).value == doctest::Approx(1));
    CHECK(contentment(10, { .own = 8 }).value == doctest::Approx(0.95f)); // One beyond the herd
    bool annoyed = true;
    CHECK(contentment(10, { .others = 3 }, &annoyed).value == doctest::Approx(0.5f + 0.1f * std::pow(3.0f, 1.1f)));
    CHECK_FALSE(annoyed);
    CHECK(contentment(10, { .others = 4 }, &annoyed).value == doctest::Approx(0.5f + 0.1f * std::pow(3.0f, 1.1f) - 1.0f / 3));
    CHECK(annoyed);
    // The most sociable wants company most: alone it is not content at all, and its own young cheer it.
    CHECK(contentment(20, { }).value == doctest::Approx(0));
    CHECK(contentment(20, { .own = 1, .family = 1 }).value == doctest::Approx(0.25f + 0.3f));
    CHECK(contentment(20, { .own = 2, .family = 2, .young = true }).value == doctest::Approx(0.25f * std::pow(2.0f, 0.7f) + 0.4f));
    CHECK(contentment(20, { .own = 2, .family = 1, .young = true }).value == doctest::Approx(0.25f * std::pow(2.0f, 0.7f) + 0.3f));
}

TEST_CASE("animal care: hunger grows at the same pace whatever the appetite, and a tenth as fast asleep")
{
    SimWorld world;
    const AnimalGround ground = pen();
    const entt::entity big = animal(&world, "zebu", "", 10, 10, { 2, 0, 2 });
    const entt::entity small = animal(&world, "zebu", "", 10, 10, { 3, 0, 3 });
    auto& r = world.registry;
    r.get<AnimalCare>(big).appetite = 15;
    r.get<AnimalCare>(small).appetite = 5;
    run(&world, &ground, kRoomy, 60);
    CHECK(r.get<Animal>(big).hunger.value == doctest::Approx(60 / kAnimalRates.hungry.value));
    CHECK(r.get<Animal>(small).hunger.value == doctest::Approx(r.get<Animal>(big).hunger.value));
    // Asleep beside the troughs it reached.
    Animal& sleeper = r.get<Animal>(big);
    sleeper.job = AnimalJob::Sleeping;
    sleeper.goal = r.get<Pose>(big).position;
    sleeper.busy = { 1000 };
    const f32 before = sleeper.hunger.value;
    run(&world, &ground, kRoomy, 60);
    CHECK(sleeper.hunger.value - before == doctest::Approx(0.1f * 60 / kAnimalRates.hungry.value).epsilon(0.02));
}
