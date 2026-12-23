// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "random/generator.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/parties.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"

#include <algorithm>
#include <array>
#include <doctest/doctest.h>
#include <utility>

using namespace rct3::simulation;
namespace units = rct3::units;

TEST_CASE("the park has room for guests on its working rides and in its pools")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    const auto spinner = park.flat_ride("Spinner", { 1, 0 }, 100, { .capacity = 10 });
    const auto swing = park.flat_ride("Swing", { 3, 0 }, 100, { .capacity = 10 });
    auto& r = park.world().registry;
    const u32 both = ideal_guests(&park.world());
    CHECK(both > 0);
    r.emplace_or_replace<Upkeep>(swing, Upkeep { .broken = true });
    CHECK(ideal_guests(&park.world()) == both / 2);
    r.get<Attraction>(spinner).open = false;
    CHECK(ideal_guests(&park.world()) == 0);
    r.ctx().emplace<Draw>(Draw { .pool_squares = 25 });
    CHECK(ideal_guests(&park.world()) > 25);
    const u32 pools = ideal_guests(&park.world());
    r.ctx().emplace<RoomElsewhere>(RoomElsewhere { 40 }); // Rides not simulated
    CHECK(ideal_guests(&park.world()) > pools + 40);
}

TEST_CASE("cheaper rides make a higher entrance fee fair")
{
    Sandbox park;
    park.path({ 0, 0 }, { 3, 0 });
    const auto ride = park.flat_ride("Spinner", { 1, 0 }, 300, { .excitement = 0.8f });
    const units::Money dear = fair_entrance_fee(&park.world());
    park.world().registry.get<Attraction>(ride).price.value = 0;
    CHECK(fair_entrance_fee(&park.world()) > dear);
}

TEST_CASE("a well rated park with room draws more guests; a full or overpriced one fewer")
{
    const Draw plain { };
    CHECK(drawn(&plain, 0, 100, units::Money { 0 }) == doctest::Approx(1));
    const Draw draw { .rating = 0.9f };
    CHECK(drawn(&draw, 0, 100, units::Money { 0 }) > 1);
    const Draw better_rated { .rating = 0.4f };
    const Draw rated { .rating = 0.2f };
    CHECK(drawn(&rated, 0, 100, units::Money { 0 }) < drawn(&better_rated, 0, 100, units::Money { 0 }));
    CHECK(drawn(&rated, 0, 100, units::Money { 0 }) > 0); // A few still come to a park nobody rates
    CHECK(drawn(&plain, 100, 100, units::Money { 0 }) < 1);
    const Draw fair_fee { .entrance_fee = units::Money { 1000 } };
    const f64 fair = drawn(&fair_fee, 0, 100, units::Money { 1000 });
    const Draw dear_fee { .entrance_fee = units::Money { 1500 } };
    CHECK(drawn(&dear_fee, 0, 100, units::Money { 1000 }) < fair);
    const Draw dearer_fee { .entrance_fee = units::Money { 2500 } };
    CHECK(drawn(&dearer_fee, 0, 100, units::Money { 1000 }) < drawn(&dear_fee, 0, 100, units::Money { 1000 }));
}

TEST_CASE("a park's own generation rate scales how many guests it draws")
{
    const Draw plain { .rating = 0.7f };
    const Draw slow { .rating = 0.7f, .generation_rate = 0.65f };
    CHECK(drawn(&slow, 0, 100, units::Money { 0 }) == doctest::Approx(0.65 * drawn(&plain, 0, 100, units::Money { 0 })));
    CHECK(drawn(&slow, 100, 100, units::Money { 0 }) == doctest::Approx(0.65 * drawn(&plain, 100, 100, units::Money { 0 })));
}

TEST_CASE("a park with room for many guests draws them in faster")
{
    const auto came = [](u32 pool_squares) {
        Sandbox park;
        park.path({ 0, 0 }, { 3, 0 });
        auto& r = park.world().registry;
        r.emplace<ParkGate>(r.create(), ParkGate { park.world().paths.find({ 0, 0, 0 }).value() });
        r.ctx().emplace<Draw>(Draw { .pool_squares = pool_squares });
        park.run_seconds(120);
        const auto& in = r.ctx().emplace<Turnstile>().in;
        return in[0] + in[1] + in[2];
    };
    CHECK(came(1000) > 3 * came(10));
}

TEST_CASE("guests come in parties: children only ever with an adult, each party led by its first member")
{
    Sandbox park;
    park.path({ 0, 0 }, { 3, 0 });
    auto& r = park.world().registry;
    r.emplace<ParkGate>(r.create(), ParkGate { park.world().paths.find({ 0, 0, 0 }).value() });
    park.run_seconds(1800);
    usize children = 0;
    for (const auto [e, visitor] : r.view<const Visitor>(entt::exclude<Left>).each())
    {
        if (visitor.age != AgeGroup::Child)
            continue;
        ++children;
        const auto* member = r.try_get<Member>(e);
        REQUIRE(member != nullptr);
        const Party& party = r.get<Party>(member->party);
        CHECK(std::ranges::any_of(party.members, [&](entt::entity m) { return r.get<Visitor>(m).age == AgeGroup::Adult; }));
        CHECK(r.get<Visitor>(party.leader).age == AgeGroup::Adult);
    }
    CHECK(children > 0);
    CHECK(r.view<const Party>().size() > 3);
}

TEST_CASE("wild rides draw teens' parties, gentle ones families; a park's own mix is followed")
{
    const auto weights = [](f32 intensity) {
        Sandbox park;
        park.path({ 0, 0 }, { 3, 0 });
        park.flat_ride("Ride", { 1, 0 }, 100, { .intensity = intensity });
        return party_weights(&park.world(), false);
    };
    const auto wild = weights(1);
    const auto gentle = weights(0);
    const auto teens = std::to_underlying(PartyKind::TeenGang);
    const auto families = std::to_underlying(PartyKind::Family);
    CHECK(wild[teens] > gentle[teens]);
    CHECK(wild[families] < gentle[families]);

    Sandbox park;
    park.path({ 0, 0 }, { 3, 0 });
    auto& r = park.world().registry;
    r.emplace<ParkGate>(r.create(), ParkGate { park.world().paths.find({ 0, 0, 0 }).value() });
    PartyMix mix;
    mix.weights[std::to_underlying(PartyKind::DayTrip)] = 1;
    r.ctx().emplace<PartyMix>(mix);
    park.run_seconds(600);
    const auto& in = r.ctx().emplace<Turnstile>().in;
    CHECK(in[std::to_underlying(AgeGroup::Child)] > 0);
    CHECK(in[std::to_underlying(AgeGroup::Teen)] == 0);
    for (const auto [e, party] : r.view<const Party>().each())
        CHECK(r.get<Visitor>(party.leader).age == AgeGroup::Adult);
}

TEST_CASE("nobody comes in while the park is closed")
{
    Sandbox park;
    park.path({ 0, 0 }, { 3, 0 });
    auto& r = park.world().registry;
    r.emplace<ParkGate>(r.create(), ParkGate { .node = park.world().paths.find({ 0, 0, 0 }).value(), .closed = true });
    park.run_seconds(600);
    CHECK(r.view<const Visitor>().empty());
}

TEST_CASE("guests come in a little over the park's own happiness, hunger and thirst settings, else as the tuning has them")
{
    Sandbox park;
    park.path({ 0, 0 }, { 1, 0 });
    auto& r = park.world().registry;
    auto dice = rct3::random::seeded(rct3::random::Seed { 7 });
    const std::array<Newcomer, 1> one { { { .age = AgeGroup::Adult } } };
    const auto come = [&] { return admit_guests(&park.world(), &dice, park.world().paths.find({ 0, 0, 0 }).value(), one, &kTuning.parties.middle).front(); };

    const entt::entity plain = come();
    CHECK(r.get<Mood>(plain).happiness.value == kTuning.arrivals.mood.value);
    CHECK(r.get<Needs>(plain).hunger.value == 0);
    CHECK(r.get<Needs>(plain).thirst.value == 0);

    // A glum, hungry, thirsty park: every setting 0.25, so arrivals lie 0.1 to 0.3 over it for happiness and
    // 0.15 to 0.45 over it for how full of food and drink they are.
    r.ctx().emplace<Draw>(Draw { .start_happiness = 0.25f, .start_food = 0.25f, .start_drink = 0.25f });
    f32 least = 1;
    f32 most = 0;
    for (i32 i = 0; i < 500; ++i)
    {
        const entt::entity g = come();
        const f32 happiness = r.get<Mood>(g).happiness.value;
        least = std::min(least, happiness);
        most = std::max(most, happiness);
        CHECK(happiness >= 0.35f - 1e-6f);
        CHECK(happiness <= 0.55f + 1e-6f);
        const Needs& needs = r.get<Needs>(g);
        CHECK(needs.hunger.value >= 0.3f - 1e-6f); // Full 0.4 to 0.7
        CHECK(needs.hunger.value <= 0.6f + 1e-6f);
        CHECK(needs.thirst.value >= 0.3f - 1e-6f);
        CHECK(needs.thirst.value <= 0.6f + 1e-6f);
    }
    CHECK(least < 0.4f); // Spread over the whole range, not one value
    CHECK(most > 0.5f);

    // A cheerful, well-fed park: every setting 0.8, so arrivals come in at 0.9 or more and nobody over 1.
    r.ctx().get<Draw>() = Draw { .start_happiness = 0.8f, .start_food = 0.8f, .start_drink = 0.8f };
    i32 capped = 0;
    for (i32 i = 0; i < 500; ++i)
    {
        const entt::entity g = come();
        const f32 happiness = r.get<Mood>(g).happiness.value;
        CHECK(happiness >= 0.9f - 1e-6f);
        CHECK(happiness <= 1);
        capped += happiness == 1 ? 1 : 0;
        const Needs& needs = r.get<Needs>(g);
        CHECK(needs.hunger.value >= 0);
        CHECK(needs.hunger.value <= 0.05f + 1e-6f); // Full 0.95 and up, never past 1
        CHECK(needs.thirst.value >= 0);
        CHECK(needs.thirst.value <= 0.05f + 1e-6f);
    }
    CHECK(capped > 200); // 0.8 and 0.2 or more over it is full: about half of arrivals
}
