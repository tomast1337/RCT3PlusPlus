// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/parties.hpp"
#include "simulation/rides.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/systems.hpp"

#include <doctest/doctest.h>

using namespace rct3::simulation;

TEST_CASE("after dark a coaster thrills teens more and families less; other rides and daytime are as rated")
{
    CHECK(felt_excitement(0.6f, true, AgeGroup::Teen, true) > 0.6f);
    CHECK(felt_excitement(0.6f, true, AgeGroup::Adult, true) < 0.6f);
    CHECK(felt_excitement(0.6f, true, AgeGroup::Child, true) < 0.6f);
    CHECK(felt_excitement(0.6f, true, AgeGroup::Teen, false) == 0.6f);
    CHECK(felt_excitement(0.6f, false, AgeGroup::Teen, true) == 0.6f);
    CHECK(is_night(22.0f / 24));
    CHECK(is_night(2.0f / 24));
    CHECK_FALSE(is_night(12.0f / 24));
}

TEST_CASE("guests come in at the gate: families by day, mostly teens at night")
{
    for (const f32 time : { 0.5f, 23.0f / 24 })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 3, 0 });
        auto& r = park.world().registry;
        r.emplace<ParkGate>(r.create(), ParkGate { park.world().paths.find({ 0, 0, 0 }).value() });
        r.ctx().emplace<Daylight>(Daylight { time });
        park.run_seconds(1800);
        const auto& turnstile = r.ctx().get<Turnstile>();
        const u32 teens = turnstile.in[std::to_underlying(AgeGroup::Teen)];
        const u32 all = turnstile.in[0] + turnstile.in[1] + turnstile.in[2];
        CHECK(all > 20);
        if (is_night(time))
            CHECK(teens * 2 > all);
        else
            CHECK(teens * 2 < all);
    }
}

TEST_CASE("the dark sends no content family home; one fed-up member takes the whole party")
{
    Sandbox park;
    park.path({ 0, 0 }, { 5, 0 });
    auto& r = park.world().registry;
    const auto gate = r.create();
    r.emplace<ParkGate>(gate, ParkGate { park.world().paths.find({ 0, 0, 0 }).value() });
    r.ctx().emplace<Daylight>(Daylight { 22.0f / 24 });
    const auto parent = park.guest({ 5, 0 });
    const auto child = park.guest({ 5, 0 });
    r.get<Visitor>(child).age = AgeGroup::Child;
    const auto members = std::vector<entt::entity> { parent, child };
    park.party(&members);
    park.run_seconds(1200);
    CHECK_FALSE(r.all_of<Left>(parent));
    // Held fed up, as needs and moods would keep them, the child alone takes their parent home.
    CHECK(park.run_until(
        [&] {
            if (r.all_of<Mood>(child))
                r.get<Mood>(child).happiness.value = 0.1f;
            return r.all_of<Left>(parent);
        },
        3600));
    CHECK(r.all_of<Left>(child));
    CHECK_FALSE(r.all_of<Errand>(child));
}

TEST_CASE("a party member held up as the others walk out of the gate stays on alone")
{
    Sandbox park;
    park.path({ 0, 0 }, { 5, 0 });
    auto& r = park.world().registry;
    r.emplace<ParkGate>(r.create(), ParkGate { park.world().paths.find({ 0, 0, 0 }).value() });
    const auto parent = park.guest({ 5, 0 });
    const auto child = park.guest({ 5, 0 });
    const auto members = std::vector<entt::entity> { parent, child };
    park.party(&members);
    r.get<Visitor>(parent).leaving = true;
    // The child stops following just as the parent heads out, as one back from a fall would.
    CHECK(park.run_until(
        [&] {
            if (r.all_of<Left>(parent))
                return true;
            if (r.get<Errand>(parent).kind == ErrandKind::Heading && r.all_of<Errand>(child))
                r.get<Errand>(child).kind = ErrandKind::Waiting;
            return false;
        },
        3600));
    park.run_seconds(5);
    CHECK_FALSE(r.all_of<Left>(child));
    CHECK_FALSE(r.all_of<Member>(child));
}

TEST_CASE("guests done with the park go home: the broke with no cash machine, the miserable, the worn out however happy; content ones stay")
{
    Sandbox park;
    park.path({ 0, 0 }, { 5, 0 });
    auto& r = park.world().registry;
    r.emplace<ParkGate>(r.create(), ParkGate { park.world().paths.find({ 0, 0, 0 }).value() });
    const auto content = park.guest({ 5, 0 });
    const auto broke = park.guest({ 5, 0 });
    r.get<Wallet>(broke).cash.value = 0;
    const auto miserable = park.guest({ 5, 0 });
    const auto worn_out = park.guest({ 5, 0 }, { .happiness = 0.9f, .energy = 0.1f });
    CHECK(park.run_until([&] { return r.all_of<Left>(broke); }, 120));
    // Held where they are, as needs and moods would keep them.
    CHECK(park.run_until(
        [&] {
            if (r.all_of<Mood>(miserable))
                r.get<Mood>(miserable).happiness.value = 0.05f;
            return r.all_of<Left>(miserable);
        },
        3600));
    CHECK(park.run_until([&] { return r.all_of<Left>(worn_out); }, 3600 * 3));
    CHECK_FALSE(r.all_of<Left>(content));
}

TEST_CASE("a content guest goes home only after about an hour in the park, then now and then")
{
    Sandbox park;
    park.path({ 0, 0 }, { 5, 0 });
    auto& r = park.world().registry;
    r.emplace<ParkGate>(r.create(), ParkGate { park.world().paths.find({ 0, 0, 0 }).value() });
    const auto guest = park.guest({ 5, 0 }, { .cash = { 100000 } });
    // Kept content and rested, as a park with all they need would.
    const auto content = [&] {
        if (auto* mood = r.try_get<Mood>(guest))
        {
            mood->happiness.value = 0.7f;
            mood->energy.value = 1;
        }
        return r.all_of<Left>(guest);
    };
    CHECK_FALSE(park.run_until(content, park.world().moods.stay_from.value - 60));
    CHECK(park.run_until(content, 3600 * 4));
}

TEST_CASE("a content guest who had decided to leave when the park was saved goes home at once, with their party")
{
    Sandbox park;
    park.path({ 0, 0 }, { 5, 0 });
    auto& r = park.world().registry;
    r.emplace<ParkGate>(r.create(), ParkGate { park.world().paths.find({ 0, 0, 0 }).value() });
    const auto staying = park.guest({ 5, 0 });
    const auto leaving = park.guest({ 5, 0 });
    const auto friend_of = park.guest({ 5, 0 });
    const auto members = std::vector<entt::entity> { friend_of, leaving };
    park.party(&members);
    r.get<Visitor>(leaving).leaving = true;
    CHECK(park.run_until([&] { return r.all_of<Left>(leaving) && r.all_of<Left>(friend_of); }, 120));
    CHECK_FALSE(r.all_of<Left>(staying));
}
