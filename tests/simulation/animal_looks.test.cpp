// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/animal_looks.hpp"

#include "core/types.hpp"
#include "random/generator.hpp"
#include "simulation/animal_care.hpp"
#include "simulation/animals.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/parties.hpp"

#include <algorithm>
#include <doctest/doctest.h>
#include <format>
#include <set>
#include <string>

using namespace rct3;
using namespace rct3::simulation;

namespace
{
    /// An animal standing about in enclosure 0, grown unless `young`, with `health` and `appeal`.
    entt::entity animal(SimWorld* world, f32 health, i32 appeal = 10, bool young = false)
    {
        const Animal animal_2 { .species = "Zebra", .name = "Zed", .adult = !young, .enclosure = 0 };
        const entt::entity e = add_animal(world, &animal_2, { 5, 0, 5 });
        Animal& a = world->registry.get<Animal>(e);
        a.job = AnimalJob::Idle;
        a.health = { health };
        world->registry.emplace<AnimalCare>(e, AnimalCare { .appeal = appeal, .rarity = 1 });
        return e;
    }

    /// A guest called `name`, of middling happiness, generous as `generosity` says.
    entt::entity guest(SimWorld* world, std::string name, f32 generosity = 1)
    {
        auto& r = world->registry;
        const entt::entity g = r.create();
        r.emplace<Visitor>(g, Visitor { .name = std::move(name) });
        r.emplace<Mood>(g, Mood { .happiness = { 0.5f } });
        r.emplace<Dice>(g, Dice { random::seeded({ entt::to_integral(g) + 1u }) });
        r.emplace<Wallet>(g, Wallet { .generosity = generosity });
        return g;
    }

    /// The thoughts a thousand looks at `animal` give, each with its own dice.
    std::set<ThoughtKind> thoughts(const SimWorld* world, entt::entity animal, AnimalSight sight = { })
    {
        std::set<ThoughtKind> out;
        for (u64 i = 0; i < 1000; ++i)
        {
            random::RandomState dice = random::seeded({ i });
            if (const auto kind = animal_thought(&world->registry, animal, sight, &dice))
                out.insert(*kind);
        }
        return out;
    }
} // namespace

TEST_CASE("guests think of an animal by how it is, what it is doing, its enclosure and how it looks to them")
{
    SimWorld world;
    SUBCASE("a healthy grown one looks healthy, funny or to their taste, never unwell, young or expecting")
    {
        const auto seen = thoughts(&world, animal(&world, 0.9f));
        CHECK(seen.contains(ThoughtKind::AnimalLooksHealthy));
        CHECK(seen.contains(ThoughtKind::AnimalFunny));
        CHECK(seen.contains(ThoughtKind::AnimalPreference));
        CHECK(seen.contains(ThoughtKind::AnimalUgly)); // Its kind appeals only middling
        for (const ThoughtKind never : { ThoughtKind::AnimalLooksUnhealthy, ThoughtKind::AnimalCute, ThoughtKind::AnimalCuddly, ThoughtKind::AnimalPregnant, ThoughtKind::AnimalLooksLike, ThoughtKind::AnimalLooksHungry })
            CHECK_FALSE(seen.contains(never));
    }
    SUBCASE("a starving sick one looks hungry and unwell")
    {
        const entt::entity e = animal(&world, 0.2f);
        world.registry.get<Animal>(e).hunger = { 0.9f };
        const auto seen = thoughts(&world, e);
        CHECK(seen.contains(ThoughtKind::AnimalLooksHungry));
        CHECK(seen.contains(ThoughtKind::AnimalLooksUnhealthy));
        CHECK_FALSE(seen.contains(ThoughtKind::AnimalLooksHealthy));
    }
    SUBCASE("a young one is cute or cuddly, a pregnant panda a pregnant panda, and one may look like someone in a party")
    {
        const auto young = thoughts(&world, animal(&world, 0.5f, 10, true));
        CHECK(young.contains(ThoughtKind::AnimalCute));
        CHECK(young.contains(ThoughtKind::AnimalCuddly));
        CHECK_FALSE(young.contains(ThoughtKind::AnimalUgly)); // Only a grown one looks ugly
        const entt::entity panda = animal(&world, 0.5f);
        world.registry.get<Animal>(panda).species = "GiantPanda";
        world.registry.get<Animal>(panda).due = units::Seconds { 100 };
        CHECK(thoughts(&world, panda).contains(ThoughtKind::PandaPregnant));
        CHECK(thoughts(&world, panda, { .party = 3 }).contains(ThoughtKind::AnimalLooksLike));
    }
    SUBCASE("its enclosure looks dirty or clean, and it lonely or put out by a crowd")
    {
        const entt::entity e = animal(&world, 0.5f);
        CHECK(thoughts(&world, e, { .cleanliness = { 0.1f } }).contains(ThoughtKind::AnimalDirty));
        CHECK(thoughts(&world, e, { .cleanliness = { 1 } }).contains(ThoughtKind::AnimalClean));
        world.registry.get<Animal>(e).loneliness = { 0.9f };
        CHECK(thoughts(&world, e).contains(ThoughtKind::AnimalLonely));
        world.registry.get<AnimalCare>(e).annoyed = true;
        const auto crowded = thoughts(&world, e);
        CHECK(crowded.contains(ThoughtKind::AnimalAntiSocial));
        CHECK_FALSE(crowded.contains(ThoughtKind::AnimalLonely));
    }
}

TEST_CASE("an animal keeps the latest six thoughts about it, newest first, and a healthy one cheers those who see it")
{
    SimWorld world;
    const entt::entity zebra = animal(&world, 1);
    const Look always { .think = { 1 }, .mood = { 1 } };
    for (i32 i = 0; i < 10; ++i)
        (void)look_at_animal(&world.registry, guest(&world, std::format("Guest {}", i)), zebra, &always, static_cast<f32>(i));
    const auto& kept = world.registry.get<AnimalThoughts>(zebra).recent;
    REQUIRE(kept.size() == kAnimalLookRates.kept);
    CHECK(kept.front().guest == "Guest 9");
    CHECK(std::ranges::is_sorted(kept, std::ranges::greater { }, [](const AnimalThought& t) { return t.time.value; }));
    // A grown one of full rarity in full health: the mood's scale, by the share grown ones give.
    const entt::entity watcher = guest(&world, "Watcher");
    const Look look { .mood = { 1 } };
    (void)look_at_animal(&world.registry, watcher, zebra, &look, 20);
    CHECK(world.registry.get<Mood>(watcher).happiness.value == doctest::Approx(0.5f + kAnimalLookRates.mood_scale * kAnimalLookRates.adult_mood));
    // One in a party of two may think it looks like the other, by name.
    const entt::entity ann = guest(&world, "Ann");
    const entt::entity bob = guest(&world, "Bob");
    const entt::entity party = world.registry.create();
    world.registry.emplace<Party>(party, Party { .leader = ann, .members = { ann, bob } });
    world.registry.emplace<Member>(ann, Member { .party = party });
    bool liked = false;
    for (i32 i = 0; i < 200 && !liked; ++i)
    {
        world.registry.remove<Thoughts>(ann);
        (void)look_at_animal(&world.registry, ann, zebra, &always, static_cast<f32>(100 + i));
        const AnimalThought& t = world.registry.get<AnimalThoughts>(zebra).recent.front();
        liked = t.kind == ThoughtKind::AnimalLooksLike;
        CHECK(t.like == (liked ? "Bob" : ""));
    }
    CHECK(liked);
    // A dying one never cheers.
    const entt::entity sick = animal(&world, 0);
    for (i32 i = 0; i < 20; ++i)
    {
        const entt::entity g = guest(&world, "Sad");
        (void)look_at_animal(&world.registry, g, sick, &look, 30);
        CHECK(world.registry.get<Mood>(g).happiness.value <= 0.5f);
    }
}

TEST_CASE("a guest taken with an animal may adopt it, the likelier the more generous and the lower its fee")
{
    SimWorld world;
    const entt::entity loved = animal(&world, 1, 20);
    const Look gallery = kAnimalLookRates.gallery;
    usize generous = 0;
    for (i32 i = 0; i < 400; ++i)
        generous += look_at_animal(&world.registry, guest(&world, "G", 2), loved, &gallery, 0) ? 1 : 0;
    usize plain = 0;
    const entt::entity other = animal(&world, 1, 20);
    for (i32 i = 0; i < 400; ++i)
        plain += look_at_animal(&world.registry, guest(&world, "P", 1), other, &gallery, 0) ? 1 : 0;
    CHECK(generous > plain);
    CHECK(generous > 0);
    CHECK(world.registry.get<Adoption>(loved).adopters.size() == generous);
    CHECK(world.registry.get<Adoption>(loved).adopters.front().signed_at == units::Money { 100 });
    // Nobody adopts at the highest fee, a walk past never adopts, and an animal has 21 adopters at most.
    const entt::entity dear = animal(&world, 1, 20);
    world.registry.emplace<Adoption>(dear, Adoption { .fee = kAnimalLookRates.fee_most });
    const entt::entity passed = animal(&world, 1, 20);
    for (i32 i = 0; i < 2000; ++i)
    {
        CHECK_FALSE(look_at_animal(&world.registry, guest(&world, "D", 3), dear, &gallery, 0));
        CHECK_FALSE(look_at_animal(&world.registry, guest(&world, "W", 3), passed, &kAnimalLookRates.walking, 0));
        (void)look_at_animal(&world.registry, guest(&world, "L", 3), loved, &gallery, 0);
    }
    CHECK(world.registry.get<Adoption>(dear).adopters.empty());
    CHECK_FALSE(world.registry.all_of<Adoption>(passed));
    CHECK(world.registry.get<Adoption>(loved).adopters.size() == kAnimalLookRates.adopters);
}

TEST_CASE("adopters pay the fee each month, cheered while in the park, and may quit when it is raised over theirs")
{
    SimWorld world;
    const entt::entity zebra = animal(&world, 0.1f); // Poorly: adopters stay all the same
    const entt::entity here = guest(&world, "Here");
    Adoption& adoption = world.registry.emplace<Adoption>(zebra, Adoption { .due = kAnimalMonth });
    adoption.adopters.push_back({ .guest = here, .name = "Here", .signed_at = { 100 } });
    adoption.adopters.push_back({ .guest = entt::null, .name = "Gone home", .signed_at = { 100 } });
    step_adoptions(&world, { kAnimalMonth.value / 2 });
    CHECK_FALSE(world.registry.ctx().contains<AdoptionIncome>());
    step_adoptions(&world, { kAnimalMonth.value / 2 });
    const auto& paid = world.registry.ctx().get<AdoptionIncome>().paid;
    REQUIRE(paid.size() == 1);
    CHECK(paid[0].species == "Zebra");
    CHECK(paid[0].fee == units::Money { 200 });
    CHECK(world.registry.get<Mood>(here).happiness.value == doctest::Approx(0.5f + kAnimalLookRates.adopter_cheer.value));
    // Raised to the most, nearly all of a hundred signed up at the least quit within a few months; none signed up at
    // it does.
    auto& raised = world.registry.get<Adoption>(zebra);
    raised.adopters.clear();
    for (i32 i = 0; i < 100; ++i)
        raised.adopters.push_back({ .name = "Cheap", .signed_at = { 100 } });
    raised.adopters.push_back({ .name = "Dear", .signed_at = kAnimalLookRates.fee_most });
    raised.fee = kAnimalLookRates.fee_most;
    for (i32 month = 0; month < 3; ++month)
        step_adoptions(&world, kAnimalMonth);
    REQUIRE_FALSE(raised.adopters.empty());
    CHECK(raised.adopters.size() < 5);
    CHECK(raised.adopters.back().name == "Dear");
}
