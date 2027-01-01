// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/guests.hpp"

#include "core/types.hpp"
#include "simulation/coaster.hpp"
#include "simulation/guest_moods.hpp"
#include "simulation/holding.hpp"
#include "simulation/opinion.hpp"
#include "simulation/parties.hpp"
#include "simulation/race.hpp"
#include "simulation/rides.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <doctest/doctest.h>
#include <map>
#include <ranges>
#include <utility>

using namespace rct3::simulation;
namespace units = rct3::units;

TEST_CASE("a thirsty guest walks to the drink stand and buys a drink")
{
    Sandbox park;
    park.path({ 0, 0 }, { 9, 0 });
    const auto stand = park.shop("Drinks", Product::Drink, { 9, 0 }, 150);
    const auto guest = park.guest({ 0, 0 }, { .thirst = 0.9f, .cash = { 1000 } });
    auto& r = park.world().registry;

    CHECK(park.run_until([&] { return r.get<Attraction>(stand).customers == 1; }, 120));
    CHECK(r.all_of<Carried>(guest)); // To drink a bite at a time
    CHECK(r.get<Wallet>(guest).cash.value == 850);
    CHECK(r.get<Attraction>(stand).income.value == 150);
    // On the stand's tile, wherever on it they walked.
    const glm::vec3 off = r.get<Pose>(guest).position - park.world().paths.centre(*r.get<Attraction>(stand).entrance);
    CHECK(std::max(std::abs(off.x), std::abs(off.z)) <= kLaneReach + 0.01f);
    // Nine tiles of four units at an adult's walk, give or take the first thought.
    CHECK(park.world().tick < ticks(40));
}

TEST_CASE("a hungry guest still eating does not go for more")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto food = park.shop("Food", Product::Food, { 4, 0 }, 100);
    const auto guest = park.guest({ 0, 0 }, { .hunger = 0.9f });
    auto& r = park.world().registry;
    r.emplace<Carried>(guest, Carried { .bites = 200 }); // Eating all along
    park.run_seconds(60);
    CHECK(r.get<Attraction>(food).customers == 0);
    r.get<Carried>(guest).bites = 0; // Finished
    CHECK(park.run_until([&] { return r.get<Attraction>(food).customers == 1; }, 60));
}

TEST_CASE("at a stall a guest picks something off its menu they think worth its price")
{
    for (const bool dear : { false, true })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 4, 0 });
        const auto stall = park.shop("Food", Product::Food, { 4, 0 }, 100);
        auto& r = park.world().registry;
        // A dear one, and a cheap one unless the whole menu is dear.
        const units::Money cheap { dear ? kTuning.eating.food_worth.value + 100 : 120 };
        r.get<Shop>(stall).menu = { { Product::Food, Serve::Any, { kTuning.eating.food_worth.value + 200 }, "Big" }, { Product::Food, Serve::Any, cheap, "Small" } };
        const auto guest = park.guest({ 0, 0 }, { .hunger = 0.9f });
        const auto thought = [&](ThoughtKind kind) { return r.all_of<Thoughts>(guest) && std::ranges::any_of(r.get<Thoughts>(guest).recent, [&](const Thought& t) { return t.kind == kind; }); };
        park.run_seconds(30);
        CHECK(r.all_of<Carried>(guest) == !dear);
        CHECK(thought(ThoughtKind::NotPaying) == dear);
        if (!dear)
        {
            CHECK(r.get<Carried>(guest).ware == 1);
            CHECK(r.get<Wallet>(guest).cash.value == 5000 - 120);
            CHECK(r.get<Attraction>(stall).income.value == 120);
            CHECK(thought(ThoughtKind::GoodValue));
        }
    }
}

TEST_CASE("a drink worth more in the cold sells on a cold day and not a mild one, and the park pays for its stock")
{
    for (const bool cold : { false, true })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 4, 0 });
        const auto stall = park.shop("Drinks", Product::Drink, { 4, 0 }, 150);
        auto& r = park.world().registry;
        r.ctx().emplace<Weather>(Weather { .temperature = { cold ? kTuning.weather.cold.value - 1 : kTuning.weather.cold.value + 1 } });
        r.get<Shop>(stall).menu = { { .product = Product::Drink, .price = { 150 }, .symbol = "Cocoa", .cost = { 40 }, .worth = { units::Money { 120 }, units::Money { 160 }, units::Money { 100 } } } };
        const auto guest = park.guest({ 0, 0 }, { .thirst = 0.9f });
        park.run_seconds(30);
        CHECK(r.all_of<Carried>(guest) == cold);
        CHECK((r.ctx().contains<Supplies>() ? r.ctx().get<Supplies>().paid[std::to_underlying(rct3::simulation::park::LedgerLine::FoodDrinkStock)].value : 0) == (cold ? 40 : 0));
    }
}

TEST_CASE("a guest along at a food stall without being hungry says so")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto stall = park.shop("Food", Product::Food, { 4, 0 }, 100);
    const auto parent = park.guest({ 0, 0 }, { .hunger = 0.9f });
    const auto child = park.guest({ 0, 0 });
    const auto members = std::vector<entt::entity> { parent, child };
    park.party(&members);
    auto& r = park.world().registry;
    CHECK(park.run_until([&] { return r.get<Attraction>(stall).customers == 1; }, 60));
    park.run_seconds(1);
    CHECK(std::ranges::any_of(r.get<Thoughts>(child).recent, [](const Thought& t) { return t.kind == ThoughtKind::NotHungry; }));
    // Only who was served was there last.
    CHECK(r.all_of<LastVisit>(parent));
    CHECK(!r.all_of<LastVisit>(child));
}

TEST_CASE("a stall serves four at once, and those who find it full go without and say so")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto stall = park.shop("Drinks", Product::Drink, { 4, 0 }, 100);
    std::vector<entt::entity> members;
    for (i32 i = 0; i < 6; ++i)
        members.push_back(park.guest({ 0, 0 }, { .thirst = 0.9f }));
    park.party(&members);
    auto& r = park.world().registry;
    const auto served = [&] { return std::ranges::count_if(members, [&](entt::entity m) { return r.get<Errand>(m).kind == ErrandKind::Buying; }); };
    CHECK(park.run_until([&] { return served() > 0; }, 60));
    CHECK(served() == kTuning.facilities.places);
    CHECK(r.get<Attraction>(stall).customers == kTuning.facilities.places);
    CHECK(std::ranges::count_if(members, [&](entt::entity m) { return std::ranges::any_of(r.get<Thoughts>(m).recent, [](const Thought& t) { return t.kind == ThoughtKind::TooBusy; }); }) == 6 - kTuning.facilities.places);
    // Another who comes while they are served gets nothing either, and is served once a place is free.
    const auto late = park.guest({ 4, 0 }, { .thirst = 0.9f });
    CHECK(park.run_until([&] { return r.all_of<Thoughts>(late) && std::ranges::any_of(r.get<Thoughts>(late).recent, [](const Thought& t) { return t.kind == ThoughtKind::TooBusy; }); }, kTuning.facilities.served.value));
    CHECK(park.run_until([&] { return r.get<Errand>(late).kind == ErrandKind::Buying; }, 60));
}

TEST_CASE("a guest who finds a stall full makes it no less popular, one who wants nothing there does")
{
    for (const bool full : { true, false })
    {
        CAPTURE(full);
        Sandbox park;
        park.path({ 0, 0 }, { 4, 0 });
        const auto stall = park.shop("Drinks", Product::Drink, { 4, 0 }, 100);
        auto& r = park.world().registry;
        std::vector<entt::entity> members;
        for (i32 i = 0; i < 5; ++i)
            members.push_back(park.guest({ 0, 0 }, { .thirst = full || i > 0 ? 0.9f : 0.0f }));
        park.party(&members);
        r.emplace<Opinion>(stall, Opinion { .popularity = 50 });
        CHECK(park.run_until([&] { return r.get<Attraction>(stall).customers == kTuning.facilities.places; }, 60));
        // Four served in turn, and with one turned away a step back.
        Opinion took_four { .popularity = 50 };
        for (i32 i = 0; i < 4; ++i)
            took(&took_four);
        CHECK((r.get<Opinion>(stall).popularity == took_four.popularity) == full);
    }
}

TEST_CASE("a cash machine serves four at once too, each for a shorter turn")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto machine = park.shop("Cash", Product::CashMachine, { 4, 0 }, 0);
    auto& r = park.world().registry;
    std::vector<entt::entity> members;
    for (i32 i = 0; i < 6; ++i)
    {
        members.push_back(park.guest({ 0, 0 }, { }));
        r.get<Wallet>(members.back()) = { .cash = { 0 }, .bank = { 10'000 } };
    }
    park.party(&members);
    const auto served = [&] { return std::ranges::count_if(members, [&](entt::entity m) { return r.get<Errand>(m).kind == ErrandKind::Buying && r.get<Errand>(m).target == machine; }); };
    CHECK(park.run_until([&] { return served() > 0; }, 60));
    CHECK(served() == kTuning.facilities.places);
    park.run_seconds(kTuning.facilities.withdrawing.value + 1);
    CHECK(served() == 0);
}

TEST_CASE("a guest goes for what they need most")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    const auto drinks = park.shop("Drinks", Product::Drink, { 0, 0 }, 100);
    const auto food = park.shop("Food", Product::Food, { 6, 0 }, 300);
    const auto guest = park.guest({ 3, 0 }, { .thirst = 0.6f, .hunger = 0.95f });
    auto& r = park.world().registry;
    CHECK(park.run_until([&] { return r.get<Attraction>(food).customers == 1; }, 60));
    CHECK(r.get<Attraction>(drinks).customers == 0);
    CHECK(r.get<Carried>(guest).food);
}

TEST_CASE("a guest sets out for food, a drink or a toilet, and says so, once the need is bad enough")
{
    const f32 seek = kTuning.needs.seek.value, toilet = kTuning.needs.seek_toilet.value;
    struct Case
    {
        Product product;
        GuestSetup under;
        GuestSetup over;
        ThoughtKind said;
    };
    // A minute adds at most 0.03 to any of them at the weather here.
    for (const Case& c : {
             Case { Product::Food, { .hunger = seek - 0.05f }, { .hunger = seek + 0.01f }, ThoughtKind::Hungry },
             Case { Product::Drink, { .thirst = seek - 0.05f }, { .thirst = seek + 0.01f }, ThoughtKind::Thirsty },
             Case { Product::Toilet, { .bladder = toilet - 0.05f }, { .bladder = toilet + 0.01f }, ThoughtKind::Toilet },
         })
        for (const bool enough : { false, true })
        {
            CAPTURE(std::to_underlying(c.product));
            CAPTURE(enough);
            Sandbox park;
            park.path({ 0, 0 }, { 4, 0 });
            const auto place = park.shop("Place", c.product, { 4, 0 }, 0);
            const auto guest = park.guest({ 0, 0 }, enough ? c.over : c.under);
            auto& r = park.world().registry;
            park.run_seconds(60);
            CHECK((r.get<Attraction>(place).customers > 0) == enough);
            const auto* thoughts = r.try_get<Thoughts>(guest);
            CHECK((thoughts != nullptr && std::ranges::any_of(thoughts->recent, [&](const Thought& t) { return t.kind == c.said; })) == enough);
        }
}

TEST_CASE("a guest too little hungry to set out for food still goes for what they need less")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    const auto food = park.shop("Food", Product::Food, { 0, 0 }, 100);
    const auto aid = park.shop("First aid", Product::FirstAid, { 6, 0 }, 0);
    park.guest({ 3, 0 }, { .hunger = 0.65f, .nausea = 0.6f });
    auto& r = park.world().registry;
    CHECK(park.run_until([&] { return r.get<Attraction>(aid).customers == 1; }, 60));
    CHECK(r.get<Attraction>(food).customers == 0);
}

TEST_CASE("one of a party too little hungry to set out buys where the others go")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto stall = park.shop("Food", Product::Food, { 4, 0 }, 100);
    const auto members = std::vector<entt::entity> { park.guest({ 0, 0 }, { .hunger = 0.9f }), park.guest({ 0, 0 }, { .hunger = kTuning.needs.want.value + 0.02f }) };
    park.party(&members);
    auto& r = park.world().registry;
    CHECK(park.run_until([&] { return r.get<Attraction>(stall).customers == 2; }, 60));
}

TEST_CASE("guests go to any stand within reach, the nearer the likelier")
{
    Sandbox park;
    park.path({ 0, 0 }, { 18, 0 });
    const auto near = park.shop("Near", Product::Drink, { 0, 0 }, 100);
    const auto far = park.shop("Far", Product::Drink, { 18, 0 }, 100);
    // Where each sets out for first: more than a stall serves at once.
    std::vector<std::pair<entt::entity, entt::entity>> first;
    for (i32 i = 0; i < 100; ++i)
        first.emplace_back(park.guest({ 2, 0 }, { .thirst = 0.9f }), entt::null);
    auto& r = park.world().registry;
    CHECK(park.run_until(
        [&] {
            for (auto& [guest, target] : first)
                if (const auto& errand = r.get<Errand>(guest); target == entt::null && errand.kind == ErrandKind::Heading)
                    target = errand.target;
            return std::ranges::none_of(first, [](const auto& f) { return f.second == entt::null; });
        },
        60));
    // By how near they are, 19 to 5.
    CHECK(std::ranges::count(first, near, &std::pair<entt::entity, entt::entity>::second) > 65);
    CHECK(std::ranges::count(first, far, &std::pair<entt::entity, entt::entity>::second) > 8);
}

TEST_CASE("a guest in need sets out only for a stall or toilet within reach, as the crow flies")
{
    const i32 reach = static_cast<i32>(kTuning.needs.reach.value);
    for (const Product product : { Product::Food, Product::Drink, Product::Toilet })
        for (const bool within : { true, false })
        {
            CAPTURE(std::to_underlying(product));
            CAPTURE(within);
            Sandbox park;
            // Too far for a guest strolling a few seconds to come within reach.
            const i32 end = within ? reach : reach + 8;
            park.path({ 0, 0 }, { end, 0 });
            park.shop("Place", product, { end, 0 }, 0);
            const auto guest = park.guest({ 0, 0 }, { .thirst = 0.9f, .hunger = 0.9f, .bladder = 0.9f });
            park.run_seconds(6);
            CHECK((park.world().registry.get<Errand>(guest).kind == ErrandKind::Heading) == within);
        }
}

TEST_CASE("a party with a map sets out for a stall or toilet however far")
{
    const i32 end = static_cast<i32>(kTuning.needs.reach.value) + 20;
    for (const Product product : { Product::Food, Product::Drink, Product::Toilet })
        for (const bool with_map : { true, false })
        {
            CAPTURE(std::to_underlying(product));
            CAPTURE(with_map);
            Sandbox park;
            park.path({ 0, 0 }, { end, 0 });
            const auto place = park.shop("Place", product, { end, 0 }, 0);
            const auto guest = park.guest({ 0, 0 }, { .thirst = 0.9f, .hunger = 0.9f, .bladder = 0.9f });
            auto& r = park.world().registry;
            if (with_map)
                r.emplace<ParkMap>(guest);
            park.run_seconds(6);
            CHECK((r.get<Errand>(guest).target == place) == with_map);
        }
}

TEST_CASE("a guest with a map passes over far stalls while one is within reach")
{
    const i32 end = static_cast<i32>(kTuning.needs.reach.value) + 20;
    Sandbox park;
    park.path({ 0, 0 }, { end, 0 });
    const auto near = park.shop("Near", Product::Drink, { 10, 0 }, 0);
    for (i32 i = 0; i < 6; ++i)
        park.shop("Far", Product::Drink, { end - i, 0 }, 0);
    auto& r = park.world().registry;
    std::vector<entt::entity> guests;
    for (i32 i = 0; i < 20; ++i)
    {
        guests.push_back(park.guest({ 0, 0 }, { .thirst = 0.9f }));
        r.emplace<ParkMap>(guests.back());
    }
    park.run_seconds(6);
    for (const entt::entity g : guests)
        CHECK(r.get<Errand>(g).target == near);
}

TEST_CASE("a stall near as the crow flies but a long walk away is within reach")
{
    Sandbox park;
    // Out along one side and back along the other: four tiles across, over sixty to walk.
    park.path({ 0, 0 }, { 30, 0 }).path({ 30, 1 }, { 30, 4 }).path({ 0, 4 }, { 29, 4 });
    park.shop("Drinks", Product::Drink, { 0, 4 }, 0);
    const auto guest = park.guest({ 0, 0 }, { .thirst = 0.9f });
    park.run_seconds(6);
    CHECK(park.world().registry.get<Errand>(guest).kind == ErrandKind::Heading);
}

TEST_CASE("a guest passes over a stall in reach with no way to it for one they can walk to")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    // Nearer, but on paths of its own.
    park.path({ 3, 3 }, { 3, 4 });
    park.shop("Cut off", Product::Drink, { 3, 3 }, 0);
    const auto joined = park.shop("Joined", Product::Drink, { 6, 0 }, 0);
    std::vector<entt::entity> guests;
    for (i32 i = 0; i < 20; ++i)
        guests.push_back(park.guest({ 2, 0 }, { .thirst = 0.9f }));
    auto& r = park.world().registry;
    park.run_seconds(6);
    for (const entt::entity g : guests)
    {
        CHECK(r.get<Errand>(g).kind == ErrandKind::Heading);
        CHECK(r.get<Errand>(g).target == joined);
    }
}

TEST_CASE("a guest does not go back to the stall they were at last until they have been somewhere else")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    const auto stand = park.shop("Drinks", Product::Drink, { 6, 0 }, 100);
    const auto toilet = park.shop("Toilet", Product::Toilet, { 0, 0 }, 0);
    const auto guest = park.guest({ 3, 0 }, { .thirst = 0.9f });
    auto& r = park.world().registry;
    REQUIRE(park.run_until([&] { return r.get<Attraction>(stand).customers == 1; }, 60));
    park.run_seconds(60); // Done drinking
    r.get<Needs>(guest).thirst.value = 0.9f;
    park.run_seconds(120);
    CHECK(r.get<Attraction>(stand).customers == 1);
    r.get<Needs>(guest).bladder.value = 0.95f;
    CHECK(park.run_until([&] { return r.get<Attraction>(toilet).customers == 1; }, 60));
    CHECK(park.run_until([&] { return r.get<Attraction>(stand).customers == 2; }, 60));
}

TEST_CASE("a party stays away from the stall one of them was at last")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto stand = park.shop("Drinks", Product::Drink, { 4, 0 }, 100);
    const auto members = std::vector<entt::entity> { park.guest({ 0, 0 }, { .thirst = 0.9f }), park.guest({ 0, 0 }) };
    park.party(&members);
    auto& r = park.world().registry;
    r.emplace<LastVisit>(members[1], LastVisit { stand });
    park.run_seconds(60);
    CHECK(r.get<Attraction>(stand).customers == 0);
    r.remove<LastVisit>(members[1]);
    CHECK(park.run_until([&] { return r.get<Attraction>(stand).customers > 0; }, 60));
}

TEST_CASE("a guest who cannot pay does not go, and stays on the paths")
{
    Sandbox park;
    park.path({ 0, 0 }, { 5, 0 }).path({ 2, 1 }, { 2, 4 });
    const auto stand = park.shop("Drinks", Product::Drink, { 5, 0 }, 500);
    const auto guest = park.guest({ 0, 0 }, { .thirst = 0.9f, .cash = { 100 } });
    auto& r = park.world().registry;
    for (i32 i = 0; i < 600; ++i)
    {
        park.run(1);
        REQUIRE(park.world().paths.nearest(r.get<Pose>(guest).position).has_value());
    }
    CHECK(r.get<Attraction>(stand).customers == 0);
    CHECK(r.get<Wallet>(guest).cash.value == 100);
}

namespace
{
    /// How often `guest` has wished the park had more rides, of the thoughts they keep.
    usize wishes(const entt::registry* r, entt::entity guest)
    {
        const auto* thoughts = r->try_get<Thoughts>(guest);
        return thoughts != nullptr ? static_cast<usize>(std::ranges::count(thoughts->recent, ThoughtKind::MoreRides, &Thought::kind)) : 0;
    }
} // namespace

TEST_CASE("needs grow at the original's pace")
{
    Sandbox park;
    park.path({ 0, 0 }, { 1, 0 });
    const auto guest = park.guest({ 0, 0 }, { .thirst = 0.69f, .happiness = 0.5f, .cash = { 0 } });
    park.run_seconds(600);
    auto& r = park.world().registry;
    // About as fast as guests' needs grow in the original's saves: thirst over 5430 s at 20 degrees, hunger 2130,
    // bladder 4080.
    const Needs& needs = r.get<Needs>(guest);
    CHECK(needs.thirst.value == doctest::Approx(0.69f + 600.0f / 5430).epsilon(0.02));
    CHECK(needs.hunger.value == doctest::Approx(600.0f / 2130).epsilon(0.02));
    CHECK(needs.bladder.value == doctest::Approx(600.0f / 4080).epsilon(0.02));
}

TEST_CASE("each need takes its own happiness by its level, a high one in place of a low, and they add up")
{
    struct Case
    {
        f32 thirst = 0;
        f32 bladder = 0;
    };
    Sandbox park;
    park.path({ 0, 0 }, { 1, 0 });
    const MoodTuning& k = park.world().moods;
    const std::array<Case, 3> cases { Case { .thirst = 0.75f }, Case { .thirst = 0.95f }, Case { .thirst = 0.95f, .bladder = 0.8f } };
    std::array<entt::entity, cases.size()> guests { };
    for (usize i = 0; i < cases.size(); ++i)
        guests[i] = park.guest({ 0, 0 }, { .thirst = cases[i].thirst, .bladder = cases[i].bladder, .happiness = 0.3f, .cash = { 0 } });
    constexpr f32 kSeconds = 160;
    park.run_seconds(kSeconds);
    auto& r = park.world().registry;
    // Below neutral, so drifting back adds `settling` a step all along.
    const std::array<f32, cases.size()> loss { k.thirst.value, k.parched.value, k.parched.value + k.bladder.value };
    for (usize i = 0; i < cases.size(); ++i)
    {
        CAPTURE(i);
        const f32 now = r.get<Mood>(guests[i]).happiness.value + static_cast<f32>(wishes(&r, guests[i])) * kTuning.surroundings.wish_gloom.value;
        CHECK(now == doctest::Approx(0.3f + (k.settling.value - loss[i]) * kSeconds / k.step.value).epsilon(0.02));
    }
}

TEST_CASE("the built-in guest mood values are all set, and a file replaces only those it gives")
{
    const MoodTuning& k = builtin_mood_tuning();
    CHECK(k.step.value > 0);
    CHECK(k.settling.value > 0);
    CHECK(k.starving.value > k.hunger.value);
    CHECK(k.stay_from.value > 0);
    CHECK(k.stay.value > 0);
    CHECK(k.worn_out_leave.value > 0);

    const auto over = parse_mood_tuning(R"({ "stay_every": { "value": 100, "unit": "seconds" } })", &k);
    REQUIRE(over);
    CHECK(over->stay.value == doctest::Approx(0.01));
    CHECK(over->step.value == doctest::Approx(k.step.value));
    CHECK(over->fed_up_leave.value == doctest::Approx(k.fed_up_leave.value));

    // Benches and empties: rates given as the seconds they take.
    CHECK(k.tired.value > 0);
    CHECK(k.sit_chance.value > 0);
    CHECK(k.rest.value > 0);
    CHECK(k.drop.value > 0);
    const auto benches = parse_mood_tuning(R"({ "rest_over": { "value": 40 }, "drop_every": { "value": 500 }, "sit_chance": { "value": 0.2 } })", &k);
    REQUIRE(benches);
    CHECK(benches->rest.value == doctest::Approx(1.0 / 40));
    CHECK(benches->drop.value == doctest::Approx(1.0 / 500));
    CHECK(benches->sit_chance.value == doctest::Approx(0.2));
    CHECK(benches->stand.value == doctest::Approx(k.stand.value));

    CHECK_FALSE(parse_mood_tuning(R"({ "rested": { "value": 5 } })", &k));
    CHECK_FALSE(parse_mood_tuning(R"({ "sit_chance": { "value": -1 } })", &k));
    CHECK_FALSE(parse_mood_tuning(R"({ "step": 3 })", &k));
    CHECK_FALSE(parse_mood_tuning("[1]", &k));
}

TEST_CASE("a calm guest's happiness settles back towards neutral, from above and from below, and stays there")
{
    for (const f32 start : { 0.9f, 0.2f })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 1, 0 });
        const auto guest = park.guest({ 0, 0 }, { .happiness = start, .cash = { 0 } });
        park.run_seconds(400);
        const f32 drift = park.world().moods.settling.value * 400 / park.world().moods.step.value;
        auto& r = park.world().registry;
        // Less for each time they wished the park had a ride, which may have them settle from below for a while.
        const f32 now = r.get<Mood>(guest).happiness.value + static_cast<f32>(wishes(&r, guest)) * kTuning.surroundings.wish_gloom.value;
        CHECK(now == doctest::Approx(start + std::clamp(0.5f - start, -drift, drift)).epsilon(0.02));
    }
}

TEST_CASE("a guest who looks for a ride and finds none to their liking now and then wishes for more, and is the glummer for it")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto guest = park.guest({ 0, 0 }, { .happiness = 0.5f, .cash = { 1000 } });
    auto& r = park.world().registry;
    const auto wished = [&] {
        const auto* thoughts = r.try_get<Thoughts>(guest);
        return thoughts != nullptr && std::ranges::contains(thoughts->recent, ThoughtKind::MoreRides, &Thought::kind);
    };
    f32 before = 0;
    CHECK(park.run_until(
        [&] {
            if (!wished())
                before = r.get<Mood>(guest).happiness.value;
            return wished();
        },
        3000));
    CHECK(r.get<Mood>(guest).happiness.value == doctest::Approx(before - kTuning.surroundings.wish_gloom.value).epsilon(0.01));
}

TEST_CASE("in a party that finds no ride it likes, the wish for more rides comes to a member or two, not all at once")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    std::vector<entt::entity> members;
    for (i32 i = 0; i < 4; ++i)
        members.push_back(park.guest({ 0, 0 }, { .happiness = 0.5f, .cash = { 1000 } }));
    park.party(&members);
    auto& r = park.world().registry;
    const auto wishing = [&] { return std::ranges::count_if(members, [&](entt::entity m) { return wishes(&r, m) > 0; }); };
    REQUIRE(park.run_until([&] { return wishing() > 0; }, 3000));
    CHECK(wishing() < 4);
}

TEST_CASE("a ride near that a guest would take keeps them from wishing for more rides, a chairlift does not")
{
    for (const bool chairlift : { false, true })
    {
        CAPTURE(chairlift);
        Sandbox park;
        park.path({ 0, 0 }, { 4, 0 });
        const auto ride = park.flat_ride("Spinner", { 4, 0 }, 0, { .capacity = 8, .cycle_seconds = 5 });
        auto& r = park.world().registry;
        r.get<CycleRide>(ride).chairlift = chairlift;
        const auto guest = park.guest({ 0, 0 }, { .happiness = 0.5f, .cash = { 1000 } });
        CHECK(park.run_until([&] { return wishes(&r, guest) > 0; }, 1500) == chairlift);
    }
}

TEST_CASE("a flat ride takes its queue a load at a time and cheers its riders")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Spinner", { 4, 0 }, 200, { .capacity = 2, .cycle_seconds = 20, .excitement = 0.6f });
    auto& r = park.world().registry;
    std::vector<entt::entity> guests;
    for (i32 i = 0; i < 3; ++i)
    {
        const auto g = park.guest({ 4, 0 }, { .happiness = 0.4f, .cash = { 1000 } });
        // Sent straight to the ride, as if they had chosen it.
        r.get<Errand>(g) = { ErrandKind::Heading, ride, 0 };
        guests.push_back(g);
    }
    park.run(2);
    const auto& f = r.get<CycleRide>(ride);
    CHECK(f.riders.size() == 2);
    CHECK(f.queue.size() == 1);
    CHECK(r.get<Errand>(guests[0]).kind == ErrandKind::Riding);
    CHECK(r.get<Errand>(guests[2]).kind == ErrandKind::Queueing);

    CHECK(park.run_until([&] { return r.get<Attraction>(ride).customers == 3; }, 30));
    CHECK(r.get<Mood>(guests[0]).happiness.value > 0.5f);
    CHECK(r.get<Mood>(guests[0]).nausea.value > 0);
    CHECK(r.get<Errand>(guests[0]).kind == ErrandKind::Wandering);
    CHECK(r.get<Wallet>(guests[0]).cash.value == 800);
    CHECK(r.get<Attraction>(ride).income.value == 600);
}

TEST_CASE("guests stand a moment at a ride's exit to show how it left them, then walk on")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Spinner", { 4, 0 }, 0, { .capacity = 8, .cycle_seconds = 5, .excitement = 0.9f });
    auto& r = park.world().registry;
    std::vector<entt::entity> guests;
    for (i32 i = 0; i < 8; ++i)
    {
        const auto g = park.guest({ 4, 0 });
        r.get<Errand>(g) = { ErrandKind::Heading, ride, 0 };
        guests.push_back(g);
    }
    REQUIRE(park.run_until([&] { return r.view<Gesture>().size() > 0; }, 30));
    // Loved it: glad gestures only, and those showing it stay put while they do.
    std::vector<std::pair<entt::entity, glm::vec3>> standing;
    for (const auto [g, gesture] : r.view<const Gesture>().each())
    {
        CHECK((gesture.kind == GestureKind::Cheer || gesture.kind == GestureKind::Laugh || gesture.kind == GestureKind::Nod));
        standing.emplace_back(g, r.get<Pose>(g).position);
    }
    park.run_seconds(1);
    for (const auto& [g, at] : standing)
        CHECK(r.get<Pose>(g).position == at);
    park.run_seconds(kTuning.gestures.shown.value);
    CHECK(r.view<Gesture>().size() == 0);
}

TEST_CASE("children walk slower than grown-ups, and every step is counted toward the walk")
{
    Sandbox park;
    park.path({ 0, 0 }, { 9, 0 });
    const auto adult = park.guest({ 0, 0 });
    auto& r = park.world().registry;
    r.get<Visitor>(adult).age = AgeGroup::Adult;
    const auto child = park.guest({ 0, 0 });
    r.get<Visitor>(child).age = AgeGroup::Child;
    start_walking(&park.world(), child, r.get<Stride>(child).from);
    CHECK(r.get<Stride>(child).speed.value < r.get<Stride>(adult).speed.value);
    park.run_seconds(5);
    const Pose& pose = r.get<Pose>(adult);
    CHECK(pose.walked.value > 0);
    // At most running all the way, and stepping clear of the child.
    CHECK(pose.walked.value <= 5 * gait_pace(r.get<Stride>(adult).speed, { 1 }, Gait::Run).value + kTuning.walking.personal_space.value);
}

TEST_CASE("guests walk up a ride's queue line in turn, and the ride waits for them to reach the front")
{
    Sandbox park;
    park.path({ 0, 0 }, { 2, 0 }).path({ 2, 1 }, { 4, 1 }).queue({ 3, 0 }, { 6, 0 });
    // The line runs from the entrance at (6, 0) back to (3, 0), where it meets the path.
    const auto ride = park.flat_ride("Spinner", { 6, 0 }, 100, { .capacity = 1, .cycle_seconds = 10, .line = { { 6, 0 }, { 5, 0 }, { 4, 0 }, { 3, 0 } }, .exit = glm::ivec2 { 4, 1 } });
    auto& r = park.world().registry;
    std::vector<entt::entity> guests;
    for (i32 i = 0; i < 3; ++i)
    {
        const auto g = park.guest({ 0, 0 }, { .cash = { 1000 } });
        r.get<Errand>(g) = { ErrandKind::Heading, ride, 0 };
        guests.push_back(g);
    }
    REQUIRE(park.run_until([&] { return r.get<CycleRide>(ride).queue.size() == 3; }, 30));
    CHECK(r.get<CycleRide>(ride).riders.empty());  // Nobody at the front yet
    CHECK(r.get<Pose>(guests[0]).position.x > 12); // In at the far end, (3, 0)

    REQUIRE(park.run_until([&] { return !r.get<CycleRide>(ride).riders.empty(); }, 30));
    CHECK(r.get<CycleRide>(ride).riders.front() == guests[0]);
    // The rest, who walked in side by side, end up standing behind in order.
    CHECK(park.run_until([&] { return r.get<Stride>(guests[1]).along.value < r.get<Stride>(guests[2]).along.value; }, 5));

    REQUIRE(park.run_until([&] { return r.get<Errand>(guests[0]).kind == ErrandKind::Wandering; }, 30));
    CHECK(r.get<Stride>(guests[0]).from == *park.world().paths.find({ 4, 1, 0 }));
    CHECK(park.run_until([&] { return r.get<Attraction>(ride).customers == 3; }, 120));
}

TEST_CASE("a queue fills two or three abreast, round its turn, and a full one puts newcomers off")
{
    Sandbox park;
    // An L-shaped line: (6, 0) and (5, 0), then round the turn up to (5, 2), where it meets the path.
    park.path({ 0, 3 }, { 5, 3 }).queue({ 5, 0 }, { 5, 2 }).queue({ 6, 0 }, { 6, 0 });
    const auto ride = park.flat_ride("Spinner", { 7, 0 }, 100, { .capacity = 1, .cycle_seconds = 600, .line = { { 6, 0 }, { 5, 0 }, { 5, 1 }, { 5, 2 } } });
    auto& r = park.world().registry;
    std::vector<entt::entity> guests;
    for (i32 i = 0; i < 60; ++i)
    {
        const auto g = park.guest({ i % 5, 3 }, { .cash = { 1000 } });
        r.get<Errand>(g) = { ErrandKind::Heading, ride, 0 };
        guests.push_back(g);
    }
    park.run_seconds(240);
    const auto& queue = r.get<CycleRide>(ride).queue;
    // Three tiles of line hold far more than single file would, but not everyone.
    CHECK(queue.size() > 25);
    CHECK(queue.size() < 50);
    CHECK(std::ranges::any_of(guests, [&](entt::entity g) {
        const auto* thoughts = r.try_get<Thoughts>(g);
        return thoughts != nullptr && std::ranges::count(thoughts->recent, ThoughtKind::QueueTooLong, &Thought::kind) > 0;
    }));
    const PathNetwork& paths = park.world().paths;
    const auto& line = r.get<CycleRide>(ride).line;
    for (usize i = 0; i < queue.size(); ++i)
    {
        const glm::vec3 at = r.get<Pose>(queue[i]).position;
        // Inside the line's tiles, also at the turn.
        CHECK(std::ranges::any_of(line, [&](NodeId n) {
            const glm::vec3 off = at - paths.centre(n);
            return std::max(std::abs(off.x), std::abs(off.z)) <= paths.tile_size / 2;
        }));
        for (usize j = 0; j < i; ++j)
            CHECK(glm::distance(at, r.get<Pose>(queue[j]).position) > 0.05f);
    }
}

TEST_CASE("in a moving queue nobody walks up past the guest ahead, nor into them")
{
    Sandbox park;
    park.path({ 0, 3 }, { 5, 3 }).queue({ 5, 0 }, { 5, 2 });
    const auto ride = park.flat_ride("Spinner", { 6, 0 }, 100, { .capacity = 1, .cycle_seconds = 3, .line = { { 5, 0 }, { 5, 1 }, { 5, 2 } } });
    auto& r = park.world().registry;
    for (i32 i = 0; i < 30; ++i)
        r.get<Errand>(park.guest({ i % 5, 3 }, { .cash = { 1000 } })) = { ErrandKind::Heading, ride, 0 };
    const auto& queue = r.get<CycleRide>(ride).queue;
    f32 closest = 100;
    f32 least_gap = 100;
    for (i32 t = 0; t < 1200; ++t)
    {
        park.run(1);
        // Those just come in at the line's far end are left out: they step up one by one from there.
        for (usize k = 1; k < queue.size() && r.get<Stride>(queue[k]).along.value < 2; ++k)
        {
            least_gap = std::min(least_gap, r.get<Stride>(queue[k]).along.value - r.get<Stride>(queue[k - 1]).along.value);
            for (usize j = k >= 2 ? k - 2 : 0; j < k; ++j)
                closest = std::min(closest, glm::distance(r.get<Pose>(queue[k]).position, r.get<Pose>(queue[j]).position));
        }
    }
    CHECK(least_gap > 0);
    CHECK(closest > 0.3f);
}

TEST_CASE("guests a save put in a queue stand off its middle, to each side in turn")
{
    Sandbox park;
    park.path({ 0, 1 }, { 2, 1 }).queue({ 3, 1 }, { 5, 1 });
    const auto ride = park.flat_ride("Spinner", { 6, 1 }, 100, { .capacity = 1, .cycle_seconds = 600, .line = { { 5, 1 }, { 4, 1 }, { 3, 1 } } });
    auto& r = park.world().registry;
    auto& cycle = r.get<CycleRide>(ride);
    for (i32 i = 0; i < 2; ++i)
    {
        const auto g = park.guest({ 3, 1 }, { .cash = { 1000 } });
        r.get<Errand>(g) = { ErrandKind::Queueing, ride, 0 };
        r.get<Stride>(g).along.value = 2;
        cycle.queue.push_back(g);
    }
    park.run_seconds(1);
    const f32 a = r.get<Stride>(cycle.queue[0]).side.value;
    const f32 b = r.get<Stride>(cycle.queue[1]).side.value;
    CHECK(a != 0);
    CHECK(a * b < 0);
}

TEST_CASE("an unhappy guest who has queued very long gives up and walks off")
{
    Sandbox park;
    park.path({ 0, 0 }, { 2, 0 }).queue({ 3, 0 }, { 5, 0 });
    // Takes nobody, so the line never moves.
    const auto ride = park.flat_ride("Spinner", { 6, 0 }, 100, { .capacity = 0, .cycle_seconds = 10, .line = { { 5, 0 }, { 4, 0 }, { 3, 0 } } });
    auto& r = park.world().registry;
    const auto g = park.guest({ 0, 0 }, { .cash = { 1000 } });
    r.get<Errand>(g) = { ErrandKind::Heading, ride, 0 };
    REQUIRE(park.run_until([&] { return r.get<CycleRide>(ride).queue.size() == 1; }, 30));
    r.get<Errand>(g).queued.value = 1000;
    r.get<Mood>(g).happiness.value = 0.1f;
    CHECK(park.run_until([&] { return r.get<CycleRide>(ride).queue.empty(); }, 600));
    CHECK(std::ranges::count(r.get<Thoughts>(g).recent, ThoughtKind::GaveUpQueue, &Thought::kind) == 1);
    CHECK(r.get<Errand>(g).kind != ErrandKind::Queueing);
}

TEST_CASE("bored guests find the flat ride by themselves")
{
    Sandbox park;
    park.path({ 0, 0 }, { 8, 0 }).path({ 4, 1 }, { 4, 6 });
    const auto ride = park.flat_ride("Spinner", { 4, 6 }, 100);
    for (i32 i = 0; i < 10; ++i)
        park.guest({ i % 8, 0 });
    auto& r = park.world().registry;
    CHECK(park.run_until([&] { return r.get<Attraction>(ride).customers >= 5; }, 600));
}

TEST_CASE("children never pick a ride not for children, while grown-ups still do")
{
    Sandbox park;
    park.path({ 0, 0 }, { 8, 0 }).path({ 4, 1 }, { 4, 6 });
    const auto ride = park.flat_ride("Bikes", { 4, 6 }, 100);
    auto& r = park.world().registry;
    r.get<CycleRide>(ride).no_children = true;
    for (i32 i = 0; i < 10; ++i)
        r.get<Visitor>(park.guest({ i % 8, 0 })).age = AgeGroup::Child;
    park.run_seconds(600);
    CHECK(r.get<Attraction>(ride).customers == 0);
    for (i32 i = 0; i < 10; ++i)
        park.guest({ i % 8, 0 });
    CHECK(park.run_until([&] { return r.get<Attraction>(ride).customers >= 5; }, 600));
    for (const auto [g, visitor, errand] : r.view<const Visitor, const Errand>().each())
        if (visitor.age == AgeGroup::Child)
            CHECK(errand.kind != ErrandKind::Riding);
}

TEST_CASE("at a ride not for children a party's children are turned away and wait while the rest ride")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    const auto ride = park.flat_ride("Bikes", { 6, 0 }, 100, { .capacity = 4, .cycle_seconds = 20, .exit = glm::ivec2 { 3, 0 } });
    const auto parent = park.guest({ 6, 0 });
    const auto child = park.guest({ 6, 0 });
    const auto members = std::vector<entt::entity> { parent, child };
    park.party(&members);
    auto& r = park.world().registry;
    r.get<Visitor>(child).age = AgeGroup::Child;
    r.get<CycleRide>(ride).no_children = true;
    r.get<Errand>(parent) = { ErrandKind::Heading, ride, 0 };
    park.run(2);
    CHECK(r.get<Errand>(parent).kind == ErrandKind::Riding);
    CHECK(r.get<Errand>(child).kind == ErrandKind::Waiting);
    REQUIRE(r.all_of<Thoughts>(child));
    CHECK(std::ranges::contains(r.get<Thoughts>(child).recent, ThoughtKind::Barred, &Thought::kind));
    CHECK(park.run_until([&] { return r.get<Errand>(child).kind == ErrandKind::Following; }, 30));
    CHECK(r.get<Attraction>(ride).customers == 1);
}

TEST_CASE("a park steps the same however many workers share the work")
{
    const auto build = [](u32 threads) {
        auto park = std::make_unique<Sandbox>(rct3::random::Seed { 42 }, threads);
        for (i32 r = 0; r <= 20; r += 4)
            park->path({ 0, r }, { 30, r });
        for (i32 c = 0; c <= 30; c += 10)
            park->path({ c, 0 }, { c, 20 });
        park->shop("Drinks", Product::Drink, { 30, 0 }, 120);
        park->shop("Food", Product::Food, { 0, 20 }, 250);
        park->flat_ride("Spinner", { 20, 20 }, 150, { .capacity = 12 });
        for (i32 i = 0; i < 1000; ++i)
            park->guest({ (i * 7) % 31, ((i / 31) % 6) * 4 }, { .thirst = static_cast<f32>(i % 10) / 10, .hunger = static_cast<f32>(i % 7) / 7 });
        park->run_seconds(300);
        return park;
    };
    const auto one = build(0);
    const auto many = build(3);
    auto& a = one->world().registry;
    auto& b = many->world().registry;
    for (const auto e : a.view<Pose>())
    {
        CHECK(a.get<Pose>(e).position == b.get<Pose>(e).position);
        CHECK(a.get<Wallet>(e).cash.value == b.get<Wallet>(e).cash.value);
        CHECK(a.get<Needs>(e).thirst.value == b.get<Needs>(e).thirst.value);
    }
    i64 income = 0;
    for (const auto [e, at] : a.view<Attraction>().each())
    {
        CHECK(at.income.value == b.get<Attraction>(e).income.value);
        income += at.income.value;
    }
    CHECK(income > 0);
}

TEST_CASE("a guest with no drink stand to go to still goes for food")
{
    Sandbox park;
    park.path({ 0, 0 }, { 5, 0 });
    const auto food = park.shop("Food", Product::Food, { 5, 0 }, 200);
    park.guest({ 0, 0 }, { .thirst = 1.0f, .hunger = 0.8f });
    auto& r = park.world().registry;
    CHECK(park.run_until([&] { return r.get<Attraction>(food).customers == 1; }, 60));
}

TEST_CASE("a coaster's riders get off when its train comes round, not after the ride's time")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Looper", { 4, 0 }, 100, { .capacity = 2, .cycle_seconds = 1000 });
    auto& r = park.world().registry;
    Coaster train;
    train.distance = { 0, 50 };
    train.height = { 0, 0 };
    train.kinds = { Stretch::Plain, Stretch::Plain };
    train.fixed_speed = 5; // Round in 10 s
    r.emplace<Trains>(ride, Trains { { train }, { { } } });
    const auto g = park.guest({ 4, 0 }, { .cash = { 1000 } });
    r.get<Errand>(g) = { ErrandKind::Heading, ride, 0 };
    park.run(2);
    CHECK(r.get<Errand>(g).kind == ErrandKind::Riding);
    CHECK(r.get<Trains>(ride).trains[0].running);
    CHECK(park.run_until([&] { return r.get<Errand>(g).kind != ErrandKind::Riding; }, 15));
    CHECK_FALSE(r.get<Trains>(ride).trains[0].running);
}

TEST_CASE("a coaster's train come into a station with a train on its platform stops behind it, and moves up once it goes")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Looper", { 4, 0 }, 100, { .capacity = 1, .cycle_seconds = 1000 });
    auto& r = park.world().registry;
    r.get<Attraction>(ride).open = false;
    r.get<Attraction>(ride).testing = true;
    // A level circuit, its last 30 m station; its trains stop at its end, which is its start.
    Coaster track;
    track.distance = { 0, 70, 100 };
    track.height = { 0, 0, 0 };
    track.kinds = { Stretch::Plain, Stretch::Station, Stretch::Station };
    track.train_length = 5;
    track.station_speed = 8;
    track.opening = { 4 };
    // One standing at the end of the platform, its doors opening; one come onto the platform behind it.
    Coaster standing = track;
    Coaster coming = track;
    coming.at = 85;
    coming.travelled = 85;
    coming.running = true;
    coming.launched = true;
    r.emplace<Trains>(ride, Trains { { standing, coming }, { { }, { } } });
    const auto& fleet = r.get<Trains>(ride);
    // It stops dead just behind the standing train's back, and waits there.
    park.run_seconds(3);
    CHECK(fleet.trains[1].running);
    CHECK(fleet.trains[1].speed == 0);
    CHECK(fleet.trains[1].at == doctest::Approx(100 - 5 - kBlockGap).epsilon(0.001));
    // The standing train goes once its doors and restraints have opened and closed again.
    CHECK_FALSE(fleet.trains[0].running);
    CHECK(park.run_until([&] { return fleet.trains[0].running; }, 2));
    // The other moves up to the platform's end, taking a few seconds over the last metres.
    CHECK(park.run_until([&] { return !fleet.trains[1].running; }, 6));
    CHECK(fleet.trains[1].travelled == 0);
}

TEST_CASE("a coaster's riders get off once its cars are open, and it leaves once they are shut again")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Looper", { 4, 0 }, 100, { .capacity = 1, .cycle_seconds = 1000 });
    auto& r = park.world().registry;
    Coaster train;
    train.distance = { 0, 50 };
    train.height = { 0, 0 };
    train.kinds = { Stretch::Plain, Stretch::Plain };
    train.fixed_speed = 5; // Round in 10 s
    train.opening = { 2 };
    train.closing = { 3 };
    r.emplace<Trains>(ride, Trains { { train }, { { } } });
    const auto& fleet = r.get<Trains>(ride);
    const auto g = park.guest({ 4, 0 }, { .cash = { 1000 } });
    r.get<Errand>(g) = { ErrandKind::Heading, ride, 0 };
    CHECK(park.run_until([&] { return fleet.trains[0].running; }, 10));
    REQUIRE(r.get<Errand>(g).kind == ErrandKind::Riding);
    // Come round, it opens up with its rider still on, and lets them off once it is open.
    CHECK(park.run_until([&] { return !fleet.trains[0].running; }, 15));
    CHECK(fleet.trains[0].doors == Doors::Opening);
    park.run_seconds(1.5f);
    CHECK(r.get<Errand>(g).kind == ErrandKind::Riding);
    CHECK(park.run_until([&] { return r.get<Errand>(g).kind != ErrandKind::Riding; }, 1));
    CHECK(fleet.trains[0].doors == Doors::Open);
    // Sent off, it stands while it shuts up, then goes.
    r.get<Attraction>(ride).open = false;
    r.get<Attraction>(ride).testing = true;
    CHECK(park.run_until([&] { return fleet.trains[0].doors == Doors::Closing; }, 1));
    park.run_seconds(2.5f);
    CHECK_FALSE(fleet.trains[0].running);
    CHECK(park.run_until([&] { return fleet.trains[0].running; }, 1));
    CHECK(fleet.trains[0].doors == Doors::Shut);
}

TEST_CASE("a coaster's train held up in its station behind another lets its riders off where it stands, shuts up and moves up")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Looper", { 4, 0 }, 100, { .capacity = 1, .cycle_seconds = 1000 });
    auto& r = park.world().registry;
    r.get<Attraction>(ride).open = false;
    // A level circuit, its last 30 m station; one train stands open at its end, the ride closed, with no one to load.
    Coaster track;
    track.distance = { 0, 70, 100 };
    track.height = { 0, 0, 0 };
    track.kinds = { Stretch::Plain, Stretch::Station, Stretch::Station };
    track.train_length = 5;
    track.station_speed = 8;
    track.opening = { 2 };
    track.closing = { 3 };
    Coaster standing = track;
    standing.doors = Doors::Open;
    Coaster coming = track;
    coming.at = 85;
    coming.travelled = 85;
    coming.running = true;
    coming.launched = true;
    const auto g = park.guest({ 4, 0 }, { .cash = { 1000 } });
    r.get<Errand>(g) = { ErrandKind::Riding, ride, 0 };
    r.emplace<Trains>(ride, Trains { { standing, coming }, { { }, { g } } });
    const auto& fleet = r.get<Trains>(ride);
    // Stopped behind the standing train, it opens up, its rider still on.
    CHECK(park.run_until([&] { return fleet.trains[1].at > 90 && fleet.trains[1].speed == 0; }, 3));
    const f32 held_at = fleet.trains[1].at;
    CHECK(fleet.trains[1].doors == Doors::Opening);
    park.run_seconds(1.5f);
    CHECK(r.get<Errand>(g).kind == ErrandKind::Riding);
    // Open, its rider gets off there; it shuts up again without moving, and does not open again.
    CHECK(park.run_until([&] { return r.get<Errand>(g).kind != ErrandKind::Riding; }, 1));
    CHECK(fleet.trains[1].doors == Doors::Closing);
    CHECK(park.run_until([&] { return fleet.trains[1].doors == Doors::Shut; }, 3.5f));
    park.run_seconds(2);
    CHECK(fleet.trains[1].doors == Doors::Shut);
    CHECK(fleet.trains[1].at == held_at);
    // Once the standing train has shut up and gone, it moves up to the platform's end and opens up there.
    r.get<Attraction>(ride).testing = true;
    CHECK(park.run_until([&] { return fleet.trains[0].running; }, 4));
    CHECK(park.run_until([&] { return !fleet.trains[1].running; }, 8));
    CHECK(fleet.trains[1].travelled == 0);
    CHECK(fleet.trains[1].doors != Doors::Shut);
}

TEST_CASE("a coaster's trains run on their own, each waiting behind the one in front")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Looper", { 4, 0 }, 100, { .capacity = 1, .cycle_seconds = 1000 });
    auto& r = park.world().registry;
    Coaster track;
    track.distance = { 0, 100 };
    track.height = { 0, 0 };
    track.kinds = { Stretch::Plain, Stretch::Plain };
    track.fixed_speed = 10;
    track.train_length = 10;
    // One standing at the start, one coming round 30 m behind it.
    Coaster waiting = track;
    Coaster coming = track;
    coming.at = 70;
    coming.travelled = 70;
    coming.running = true;
    r.emplace<Trains>(ride, Trains { { waiting, coming }, { { }, { } } });
    const auto& fleet = r.get<Trains>(ride);
    const auto gap = [&] { return std::fmod(fleet.trains[0].at - fleet.trains[1].at + 100.0f, 100.0f) - track.train_length; };
    // Unasked, the standing train waits for a rider however long the one behind is held.
    park.run(10);
    CHECK_FALSE(fleet.trains[0].running);
    CHECK(gap() >= kBlockGap - 1e-3f);
    // Asked to leave when another comes in, it goes round empty to make way.
    r.emplace_or_replace<Departure>(ride, Departure { .leave_on_arrival = true });
    CHECK(park.run_until(
        [&] {
            CHECK(gap() >= kBlockGap - 1e-3f);
            return fleet.trains[0].running;
        },
        5));
    for (i32 i = 0; i < 80; ++i)
    {
        park.run(1);
        CHECK(gap() >= kBlockGap - 1e-3f); // Never closer than the gap, round and round
    }
    // A rider boards whichever train stands at the start, and gets off when it comes round.
    const auto g = park.guest({ 4, 0 }, { .cash = { 1000 } });
    r.get<Errand>(g) = { ErrandKind::Heading, ride, 0 };
    CHECK(park.run_until([&] { return r.get<Errand>(g).kind == ErrandKind::Riding; }, 30));
    CHECK(park.run_until([&] { return r.get<Errand>(g).kind != ErrandKind::Riding; }, 30));
}

TEST_CASE("with blocks, a train waits at a block brake while the block beyond holds another")
{
    // A 100 m circuit: a station, track, a block brake at 50 to 55, and track home.
    Coaster track;
    track.distance = { 0, 10, 50, 55, 100 };
    track.height = { 0, 0, 0, 0, 0 };
    track.kinds = { Stretch::Station, Stretch::Plain, Stretch::BlockBrake, Stretch::Plain, Stretch::Plain };
    track.fixed_speed = 10;
    track.train_length = 5;
    Coaster stopped = track;
    stopped.at = 70; // In the block past the brake
    Coaster coming = track;
    coming.at = 30;
    coming.running = true;
    std::vector<Coaster> trains { stopped, coming };
    CHECK(room_ahead(trains, 1) == doctest::Approx(70 - 5 - 30 - kBlockGap)); // Without blocks, up to the gap
    for (Coaster& c : trains)
        c.blocks = true;
    CHECK(room_ahead(trains, 1) == doctest::Approx(55 - 30)); // To the brake's end
    trains[1].at = 55;
    CHECK(room_ahead(trains, 1) == doctest::Approx(0)); // Waiting on it
    trains[0].at = 30;                                  // Gone round past the station into the next block: this one is clear
    CHECK(room_ahead(trains, 1) > 0);
}

TEST_CASE("with blocks, a plain brake does not end a block")
{
    // As above, but the piece at 50 to 55 is a plain brake: the next block end ahead is the station.
    Coaster track;
    track.distance = { 0, 10, 50, 55, 100 };
    track.height = { 0, 0, 0, 0, 0 };
    track.kinds = { Stretch::Station, Stretch::Plain, Stretch::Brake, Stretch::Plain, Stretch::Plain };
    track.brake_speeds = { -1, -1, 5, -1, -1 };
    track.fixed_speed = 10;
    track.train_length = 5;
    track.blocks = true;
    Coaster stopped = track;
    stopped.at = 70;
    Coaster coming = track;
    coming.at = 30;
    coming.running = true;
    std::vector<Coaster> trains { stopped, coming };
    CHECK(room_ahead(trains, 1) == doctest::Approx(70 - 5 - 30 - kBlockGap)); // Only the gap to the train ahead
}

TEST_CASE("guests spread over the path but keep on it")
{
    Sandbox park;
    park.path({ 0, 0 }, { 12, 0 });
    const auto guest = park.guest({ 0, 0 });
    auto& r = park.world().registry;
    f32 widest = 0;
    for (i32 i = 0; i < 400; ++i)
    {
        park.run(1);
        const f32 side = std::abs(r.get<Pose>(guest).position.z - park.world().paths.centre(NodeId { 0 }).z);
        CHECK(side <= kLaneReach + 0.001f);
        widest = std::max(widest, side);
    }
    CHECK(widest > 0.5f); // Not along one line
}

TEST_CASE("two strangers walking into each other step aside and pass")
{
    Sandbox park;
    park.path({ 0, 0 }, { 1, 0 });
    const auto a = park.guest({ 0, 0 });
    const auto b = park.guest({ 1, 0 });
    auto& r = park.world().registry;
    // On one line, straight at each other.
    const NodeId west = r.get<Stride>(a).from;
    const NodeId east = r.get<Stride>(b).from;
    r.get<Stride>(a) = Stride { .from = west, .to = east, .progress = { 0 }, .speed = { 1.2f } };
    r.get<Stride>(b) = Stride { .from = east, .to = west, .progress = { 0 }, .speed = { 1.2f } };
    f32 closest = 100;
    for (i32 t = 0; t < 12; ++t)
    {
        park.run(1);
        closest = std::min(closest, glm::distance(r.get<Pose>(a).position, r.get<Pose>(b).position));
    }
    CHECK(closest > 0.3f);
    CHECK(r.get<Pose>(a).position.x > r.get<Pose>(b).position.x); // Past each other
}

TEST_CASE("two people kept close in one cell are pushed apart every second tick")
{
    Sandbox park;
    park.path({ 0, 0 }, { 1, 0 });
    const auto a = park.guest({ 0, 0 });
    const auto b = park.guest({ 1, 0 });
    auto& r = park.world().registry;
    const NodeId west = r.get<Stride>(a).from;
    const NodeId east = r.get<Stride>(b).from;
    // Standing either side of the middle of one cell, nearer than the space each keeps, put back every tick.
    const f32 space = kTuning.walking.personal_space.value;
    const glm::vec3 centre = park.world().paths.centre(west);
    const glm::vec2 middle = (glm::floor(glm::vec2 { centre.x, centre.z } / space) + 0.5f) * space - glm::vec2 { centre.x, centre.z };
    // Both setting off east, side by side across the path, so the push is aside.
    const auto stand = [&](glm::vec2 lane) { return Stride { .from = west, .to = east, .progress = { 0 }, .speed = { 0.01f }, .lane_from = lane, .lane_to = lane }; };
    std::vector<bool> pushed;
    for (i32 t = 0; t < 6; ++t)
    {
        r.get<Stride>(a) = stand(middle - glm::vec2 { 0, 0.2f });
        r.get<Stride>(b) = stand(middle + glm::vec2 { 0, 0.2f });
        r.get<Pose>(a).heading.value = r.get<Pose>(b).heading.value = glm::half_pi<f32>();
        park.run(1);
        pushed.push_back(r.get<Stride>(a).lane_from != middle - glm::vec2 { 0, 0.2f });
        CHECK(pushed.back() == (r.get<Stride>(b).lane_from != middle + glm::vec2 { 0, 0.2f })); // One cell, so the same ticks
    }
    for (usize t = 1; t < pushed.size(); ++t)
        CHECK(pushed[t] != pushed[t - 1]);
}

TEST_CASE("staff on their rounds turn to face the way they walk")
{
    Sandbox park;
    park.path({ 0, 0 }, { 5, 0 });
    const auto e = park.staff(StaffRole::Other, { 0, 0 });
    auto& r = park.world().registry;
    const auto at = [&](i32 c) { return *park.world().paths.find({ c, 0, 0 }); };
    r.get<Stride>(e) = Stride { .from = at(0), .to = at(1), .progress = { 0 }, .route = { at(2), at(3), at(4), at(5) } };
    r.get<Pose>(e).heading.value = -glm::half_pi<f32>(); // Facing -x, back against the way they set off
    const f32 start = r.get<Pose>(e).position.x;
    park.run(4);
    CHECK(r.get<Pose>(e).position.x > start);
    CHECK(std::abs(std::remainder(r.get<Pose>(e).heading.value - glm::half_pi<f32>(), 2 * glm::pi<f32>())) < glm::radians(30.0f));
}

TEST_CASE("a walker turns a corner across its inside, turning no faster than turn_rate")
{
    Sandbox park;
    park.path({ 0, 0 }, { 3, 0 }).path({ 3, 1 }, { 3, 3 });
    const auto g = park.guest({ 1, 0 });
    auto& r = park.world().registry;
    const auto at = [&](i32 c, i32 row) { return *park.world().paths.find({ c, row, 0 }); };
    r.get<Errand>(g) = Errand { .kind = ErrandKind::Wandering, .rest = 1000 };
    r.get<Stride>(g) = Stride { .from = at(1, 0), .to = at(2, 0), .progress = { 0 }, .route = { at(3, 0), at(3, 1), at(3, 2), at(3, 3) } };
    r.get<Pose>(g).heading.value = glm::half_pi<f32>(); // Facing +x, the way they set off
    const glm::vec2 inside = glm::normalize(glm::vec2 { -1.0f, 1.0f });
    bool turned = false;
    for (i32 t = 0; t < 60 && r.get<Stride>(g).to != at(3, 3); ++t)
    {
        const f32 was = r.get<Pose>(g).heading.value;
        park.run(1);
        const auto& s = r.get<Stride>(g);
        CHECK(std::abs(std::remainder(r.get<Pose>(g).heading.value - was, 2 * glm::pi<f32>())) <= kTuning.walking.turn_rate.value * kTickSeconds + 1e-4f);
        if (s.fresh && s.from == at(3, 0))
        {
            CHECK(glm::dot(s.lane_from, inside) > 0.2f);
            turned = true;
        }
    }
    CHECK(turned);
}

TEST_CASE("one walking close behind another is pushed aside, never back against the way they face")
{
    Sandbox park;
    park.path({ 0, 0 }, { 5, 0 });
    const auto a = park.guest({ 0, 0 });
    const auto b = park.guest({ 0, 0 });
    auto& r = park.world().registry;
    const auto at = [&](i32 c) { return *park.world().paths.find({ c, 0, 0 }); };
    for (const auto g : { a, b })
    {
        r.get<Errand>(g) = Errand { .kind = ErrandKind::Wandering, .rest = 1000 };
        r.get<Pose>(g).heading.value = glm::half_pi<f32>();
    }
    r.get<Stride>(a) = Stride { .from = at(0), .to = at(1), .progress = { 0 }, .speed = { 1.3f }, .route = { at(2), at(3), at(4), at(5) } };
    r.get<Stride>(b) = Stride { .from = at(0), .to = at(1), .progress = { 0.05f }, .speed = { 0.6f }, .route = { at(2), at(3), at(4), at(5) } };
    for (i32 t = 0; t < 20; ++t)
    {
        const f32 was = r.get<Pose>(a).position.x;
        park.run(1);
        CHECK(r.get<Pose>(a).position.x >= was - 1e-4f);
        CHECK(std::abs(std::remainder(r.get<Pose>(a).heading.value - glm::half_pi<f32>(), 2 * glm::pi<f32>())) < glm::radians(45.0f));
    }
}

TEST_CASE("between steps a pose is drawn part way, turning the short way round")
{
    const Pose pose { .position = { 4, 0, 0 }, .heading = { 3.0f }, .was = { 0, 0, 0 }, .was_heading = { -3.0f } };
    const Pose half = between_steps(&pose, 0.5f);
    CHECK(half.position.x == doctest::Approx(2));
    CHECK(std::cos(half.heading.value) == doctest::Approx(-1).epsilon(0.01)); // Through pi, not through 0
}

TEST_CASE("a party walks together, goes where its neediest wants, and each buys for themselves")
{
    Sandbox park;
    park.path({ 0, 0 }, { 8, 0 });
    const auto stand = park.shop("Drinks", Product::Drink, { 8, 0 }, 100);
    const auto parent = park.guest({ 0, 0 }, { .cash = { 1000 } });
    const auto child = park.guest({ 0, 0 }, { .thirst = 0.9f, .cash = { 1000 } });
    const auto members = std::vector<entt::entity> { parent, child };
    park.party(&members);
    auto& r = park.world().registry;
    for (i32 i = 0; i < 20; ++i)
    {
        park.run(1);
        // Beside the parent, or a step behind and catching up.
        CHECK((r.get<Stride>(child).to == r.get<Stride>(parent).to || r.get<Stride>(child).to == r.get<Stride>(parent).from));
    }
    CHECK(park.run_until([&] { return r.get<Attraction>(stand).customers == 1; }, 60));
    CHECK(r.all_of<Carried>(child));
    CHECK(r.get<Wallet>(child).cash.value == 900);
    CHECK(r.get<Wallet>(parent).cash.value == 1000); // Not thirsty, so bought nothing
}

TEST_CASE("a follower far from their leader walks back to them rather than jumping")
{
    Sandbox park;
    park.path({ 0, 0 }, { 8, 0 });
    const auto leader = park.guest({ 0, 0 });
    const auto straggler = park.guest({ 8, 0 });
    const auto members = std::vector<entt::entity> { leader, straggler };
    park.party(&members);
    auto& r = park.world().registry;
    const auto in_step = [&] { return r.get<Stride>(straggler).from == r.get<Stride>(leader).from && r.get<Stride>(straggler).to == r.get<Stride>(leader).to; };
    CHECK_FALSE(in_step());
    bool caught = false;
    for (i32 i = 0; i < 400 && !caught; ++i)
    {
        const glm::vec3 was = r.get<Pose>(straggler).position;
        park.run(1);
        // A hurried walk a tick at most, and a little for the lane changing.
        CHECK(glm::distance(was, r.get<Pose>(straggler).position) < 1.5f);
        caught = in_step();
    }
    CHECK(caught);
}

TEST_CASE("party members who stay off a ride wait by its exit, and all go on together after")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    const auto ride = park.flat_ride("Spinner", { 6, 0 }, 100, { .capacity = 4, .cycle_seconds = 20, .exit = glm::ivec2 { 3, 0 } });
    const auto leader = park.guest({ 6, 0 });
    const auto queasy = park.guest({ 6, 0 }, { .nausea = 0.9f }); // Too sick to ride
    const auto members = std::vector<entt::entity> { leader, queasy };
    park.party(&members);
    auto& r = park.world().registry;
    r.get<Errand>(leader) = { ErrandKind::Heading, ride, 0 };
    park.run(2);
    CHECK(r.get<Errand>(leader).kind == ErrandKind::Riding);
    CHECK(r.get<Errand>(queasy).kind == ErrandKind::Waiting);
    park.run_seconds(10);
    // Walked to the tile beside the exit, off the riders' way.
    const NodeId exit = *park.world().paths.nearest({ 12, 0, 0 });
    CHECK(r.get<Stride>(queasy).to != exit);
    CHECK(std::ranges::contains(park.world().paths.nodes()[exit.value].next, r.get<Stride>(queasy).to));
    REQUIRE(r.all_of<Thoughts>(queasy));
    CHECK(std::ranges::contains(r.get<Thoughts>(queasy).recent, ThoughtKind::WaitingForFriends, &Thought::kind));
    CHECK(park.run_until([&] { return r.get<Errand>(queasy).kind == ErrandKind::Following; }, 30));
    CHECK(r.get<Errand>(leader).kind == ErrandKind::Wandering);
    CHECK(r.get<Attraction>(ride).customers == 1);
}

TEST_CASE("a party in line boards as far as the seats go, the rest of it on the next load")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    const auto ride = park.flat_ride("Spinner", { 6, 0 }, 100, { .capacity = 4, .cycle_seconds = 20, .exit = glm::ivec2 { 3, 0 } });
    auto& r = park.world().registry;
    std::vector<entt::entity> strangers;
    for (i32 i = 0; i < 3; ++i)
        strangers.push_back(park.guest({ 6, 0 }));
    const auto a = park.guest({ 6, 0 });
    const auto b = park.guest({ 6, 0 });
    const auto members = std::vector<entt::entity> { a, b };
    park.party(&members);
    for (const auto g : { strangers[0], strangers[1], strangers[2], a, b })
    {
        r.get<CycleRide>(ride).queue.push_back(g);
        r.get<Errand>(g) = { ErrandKind::Queueing, ride, 0 };
    }
    // Three strangers and a seat left: the first of the party takes it, the other rides the next load.
    CHECK(park.run_until([&] { return r.get<Errand>(strangers[0]).kind == ErrandKind::Riding; }, 10));
    CHECK(r.get<Errand>(a).kind == ErrandKind::Riding);
    CHECK(r.get<Errand>(b).kind == ErrandKind::Queueing);
    CHECK(r.ctx().get<PartyBoarding>().split == 1);
    CHECK(park.run_until([&] { return r.get<Errand>(b).kind == ErrandKind::Riding; }, 60));
    // Each rode with none of theirs, so neither is glad of riding together.
    CHECK(park.run_until([&] { return r.get<Errand>(b).kind != ErrandKind::Riding; }, 60));
    for (const auto g : { a, b, strangers[0] })
        CHECK_FALSE((r.all_of<Thoughts>(g) && std::ranges::contains(r.get<Thoughts>(g).recent, ThoughtKind::RodeTogether, &Thought::kind)));
}

TEST_CASE("those waiting for a ride stand in a ring beside its exit, and go on together after")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    const auto ride = park.flat_ride("Spinner", { 6, 0 }, 100, { .capacity = 4, .cycle_seconds = 30, .exit = glm::ivec2 { 3, 0 } });
    const auto leader = park.guest({ 6, 0 });
    std::vector<entt::entity> waiting;
    for (i32 i = 0; i < 3; ++i)
        waiting.push_back(park.guest({ 6, 0 }, { .nausea = 0.9f }));
    std::vector<entt::entity> all { leader };
    all.insert(all.end(), waiting.begin(), waiting.end());
    park.party(&all);
    auto& r = park.world().registry;
    r.get<Errand>(leader) = { ErrandKind::Heading, ride, 0 };
    park.run_seconds(20);
    const NodeId exit = *park.world().paths.nearest({ 12, 0, 0 });
    std::vector<glm::vec3> at;
    for (const auto g : waiting)
    {
        CHECK(r.get<Errand>(g).kind == ErrandKind::Waiting);
        CHECK(r.get<Stride>(g).to != exit);
        at.push_back(r.get<Pose>(g).position);
    }
    for (usize i = 0; i < at.size(); ++i)
        for (usize k = i + 1; k < at.size(); ++k)
            CHECK(glm::distance(at[i], at[k]) > 0.5f); // Apart, not piled up
    // The last one off, all go on together.
    CHECK(park.run_until([&] { return r.get<Errand>(leader).kind == ErrandKind::Wandering; }, 30));
    for (const auto g : waiting)
        CHECK(r.get<Errand>(g).kind == ErrandKind::Following);
}

TEST_CASE("a party waiting by a ride keeps off the ways out of the rides beside it")
{
    Sandbox park;
    park.path({ 0, 0 }, { 8, 0 });
    const auto ride = park.flat_ride("Spinner", { 8, 0 }, 100, { .capacity = 4, .cycle_seconds = 30, .exit = glm::ivec2 { 4, 0 } });
    park.flat_ride("Swing", { 0, 0 }, 100, { .exit = glm::ivec2 { 3, 0 } });
    park.flat_ride("Teacups", { 0, 0 }, 100, { .exit = glm::ivec2 { 5, 0 } });
    const auto leader = park.guest({ 8, 0 });
    const auto queasy = park.guest({ 8, 0 }, { .nausea = 0.9f });
    const auto members = std::vector<entt::entity> { leader, queasy };
    park.party(&members);
    auto& r = park.world().registry;
    r.get<Errand>(leader) = { ErrandKind::Heading, ride, 0 };
    park.run_seconds(15);
    REQUIRE(r.get<Errand>(queasy).kind == ErrandKind::Waiting);
    const auto& paths = park.world().paths;
    for (const f32 x : { 12.0f, 16.0f, 20.0f })
        CHECK(r.get<Stride>(queasy).to != *paths.nearest({ x, 0, 0 }));
}

TEST_CASE("two parties waiting by one exit each stand on a tile of their own")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    const auto ride = park.flat_ride("Spinner", { 6, 0 }, 100, { .capacity = 4, .cycle_seconds = 30, .exit = glm::ivec2 { 3, 0 } });
    auto& r = park.world().registry;
    std::vector<std::vector<entt::entity>> waiting(2);
    for (auto& those : waiting)
    {
        const auto leader = park.guest({ 6, 0 });
        std::vector<entt::entity> all { leader };
        for (i32 i = 0; i < 2; ++i)
            all.push_back(those.emplace_back(park.guest({ 6, 0 }, { .nausea = 0.9f })));
        park.party(&all);
        r.get<Errand>(leader) = { ErrandKind::Heading, ride, 0 };
    }
    park.run_seconds(20);
    for (const auto& those : waiting)
        for (const auto g : those)
        {
            CHECK(r.get<Errand>(g).kind == ErrandKind::Waiting);
            CHECK(r.get<Stride>(g).to == r.get<Stride>(those.front()).to);
        }
    CHECK(r.get<Stride>(waiting[0].front()).to != r.get<Stride>(waiting[1].front()).to);
}

TEST_CASE("more parties waiting by one exit than there are tiles spread over the tiles, none on the exit")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    const auto ride = park.flat_ride("Spinner", { 6, 0 }, 100, { .capacity = 4, .cycle_seconds = 30, .exit = glm::ivec2 { 3, 0 } });
    auto& r = park.world().registry;
    std::vector<entt::entity> parties;
    for (i32 k = 0; k < 9; ++k)
    {
        const auto leader = park.guest({ 6, 0 });
        const auto members = std::vector<entt::entity> { leader, park.guest({ 6, 0 }, { .nausea = 0.9f }) };
        parties.push_back(park.party(&members));
        r.get<Errand>(leader) = { ErrandKind::Heading, ride, 0 };
    }
    park.run_seconds(5);
    std::map<u32, usize> on_tile; // Parties waiting on each tile
    for (const auto p : parties)
    {
        const auto gather = r.get<Party>(p).gather;
        REQUIRE(gather.has_value());
        ++on_tile[gather->value];
    }
    const NodeId exit = *r.get<CycleRide>(ride).exit;
    CHECK_FALSE(on_tile.contains(exit.value));
    // Six tiles beside the exit for nine parties: one or two on each, never three on one.
    CHECK(std::ranges::max(on_tile | std::views::values) <= 2);
}

TEST_CASE("two of a party in a queue stand side by side across the line, level with each other")
{
    Sandbox park;
    park.path({ 0, 3 }, { 5, 3 }).queue({ 5, 0 }, { 5, 2 });
    const auto ride = park.flat_ride("Spinner", { 6, 0 }, 100, { .capacity = 1, .cycle_seconds = 600, .line = { { 5, 0 }, { 5, 1 }, { 5, 2 } } });
    auto& r = park.world().registry;
    const auto stranger = park.guest({ 5, 2 });
    const auto a = park.guest({ 5, 2 });
    const auto b = park.guest({ 5, 2 });
    const auto c = park.guest({ 5, 2 });
    const auto members = std::vector<entt::entity> { a, b, c };
    park.party(&members);
    auto& cycle = r.get<CycleRide>(ride);
    for (const auto g : { stranger, a, b, c })
    {
        r.get<Errand>(g) = { ErrandKind::Queueing, ride, 0 };
        r.get<Stride>(g).along.value = 2;
        cycle.queue.push_back(g);
    }
    park.run_seconds(30);
    REQUIRE(cycle.queue.size() == 3); // The stranger rides
    const auto along = [&](entt::entity g) { return r.get<Stride>(g).along.value; };
    const auto side = [&](entt::entity g) { return r.get<Stride>(g).side.value; };
    CHECK(along(a) == doctest::Approx(along(b)));
    CHECK(std::abs(side(a) - side(b)) >= kTuning.queues.beside.value - 0.001f);
    CHECK(side(a) * side(b) < 0);
    // The third stands behind the pair, not beside them.
    CHECK(along(c) > along(b));
}

TEST_CASE("one of a party following the rest sits on a bench when tired, the others waiting for them")
{
    Sandbox park;
    park.path({ 0, 0 }, { 8, 0 });
    park.item(PathItemKind::Bench, { 4, 0 });
    const auto leader = park.guest({ 0, 0 });
    const auto tired = park.guest({ 0, 0 }, { .energy = 0.1f });
    const auto members = std::vector<entt::entity> { leader, tired };
    park.party(&members);
    auto& r = park.world().registry;
    REQUIRE(park.run_until([&] { return r.all_of<Linger>(tired); }, 120));
    CHECK(r.get<Linger>(tired).at == PathItemKind::Bench);
    park.run_seconds(3);
    CHECK(r.get<Errand>(leader).kind == ErrandKind::Waiting);
}

TEST_CASE("a party waits on a tile away from the queue, the bigger party in a wider ring, all facing in")
{
    Sandbox park;
    // The exit at (3, 0) has a queue alongside the tile at (2, 0), so they wait at (4, 0).
    park.path({ 0, 0 }, { 6, 0 }).queue({ 2, 1 }, { 2, 3 });
    const auto ride = park.flat_ride("Spinner", { 6, 0 }, 100, { .capacity = 4, .cycle_seconds = 60, .exit = glm::ivec2 { 3, 0 } });
    const auto leader = park.guest({ 6, 0 });
    std::vector<entt::entity> waiting;
    for (i32 i = 0; i < 7; ++i)
        waiting.push_back(park.guest({ 6, 0 }, { .nausea = 0.9f }));
    std::vector<entt::entity> all { leader };
    all.insert(all.end(), waiting.begin(), waiting.end());
    park.party(&all);
    auto& r = park.world().registry;
    r.get<Errand>(leader) = { ErrandKind::Heading, ride, 0 };
    park.run_seconds(30);
    const glm::vec3 middle = park.world().paths.centre(*park.world().paths.nearest({ 16, 0, 0 }));
    for (usize i = 0; i < waiting.size(); ++i)
    {
        const auto g = waiting[i];
        REQUIRE(r.get<Errand>(g).kind == ErrandKind::Waiting);
        const glm::vec3 at = r.get<Pose>(g).position;
        // Eight make a wide ring, as wide as saved parties of eight stand.
        CHECK(glm::distance(glm::vec2(at.x, at.z), glm::vec2(middle.x, middle.z)) == doctest::Approx(1.2f).epsilon(0.02));
        const f32 facing = std::atan2(middle.x - at.x, middle.z - at.z) - r.get<Pose>(g).heading.value;
        CHECK(std::cos(facing) > 0.99f);
        for (usize k = i + 1; k < waiting.size(); ++k)
            CHECK(glm::distance(at, r.get<Pose>(waiting[k]).position) > 0.8f);
    }
}

TEST_CASE("at a stall those who buy stay at the counter while the rest of their party waits nearby, then all go on")
{
    Sandbox park;
    park.path({ 0, 0 }, { 8, 0 });
    const auto stand = park.shop("Drinks", Product::Drink, { 8, 0 }, 100);
    const auto leader = park.guest({ 4, 0 }, { .thirst = 0.9f });
    const auto thirsty = park.guest({ 4, 0 }, { .thirst = 0.9f });
    const auto others = std::array { park.guest({ 4, 0 }), park.guest({ 4, 0 }) };
    const auto members = std::vector<entt::entity> { leader, thirsty, others[0], others[1] };
    park.party(&members);
    auto& r = park.world().registry;
    REQUIRE(park.run_until([&] { return r.get<Attraction>(stand).customers == 2; }, 30));
    CHECK(r.get<Errand>(leader).kind == ErrandKind::Buying);
    CHECK(r.get<Errand>(thirsty).kind == ErrandKind::Buying);
    park.run_seconds(kTuning.facilities.served.value / 2);
    const NodeId counter = r.get<Stride>(leader).from;
    for (const auto g : others)
    {
        CHECK(r.get<Errand>(g).kind == ErrandKind::Waiting);
        CHECK(r.get<Stride>(g).to != counter);
    }
    // Served, the buyers join them, and once all stand together they go on behind the leader.
    CHECK(park.run_until([&] { return r.get<Errand>(leader).kind == ErrandKind::Waiting; }, kTuning.facilities.served.value));
    CHECK(park.run_until([&] { return r.get<Errand>(leader).kind == ErrandKind::Wandering; }, 30));
    CHECK(r.get<Stride>(leader).from == r.get<Stride>(others[0]).to);
    for (const auto g : { thirsty, others[0], others[1] })
        CHECK(r.get<Errand>(g).kind == ErrandKind::Following);
    CHECK(r.get<Attraction>(stand).customers == 2);
}

TEST_CASE("a lone buyer stands at the stall's counter facing it while served, then goes on")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    const auto stand = park.shop("Drinks", Product::Drink, { 6, 0 }, 100);
    auto& r = park.world().registry;
    r.get<Shop>(stand).counter = { 0, 1 }; // The stall stands beside the path, towards +z
    const auto guest = park.guest({ 0, 0 }, { .thirst = 0.9f });
    REQUIRE(park.run_until([&] { return r.get<Attraction>(stand).customers == 1; }, 60));
    CHECK(r.get<Errand>(guest).kind == ErrandKind::Buying);
    const glm::vec3 off = r.get<Pose>(guest).position - park.world().paths.centre(*r.get<Attraction>(stand).entrance);
    CHECK(off.z > 1);                                          // At the stall's edge of the tile
    CHECK(std::abs(r.get<Pose>(guest).heading.value) < 0.01f); // Facing the stall
    park.run_seconds(kTuning.facilities.served.value / 2);
    CHECK(r.get<Errand>(guest).kind == ErrandKind::Buying);
    CHECK(park.run_until([&] { return r.get<Errand>(guest).kind == ErrandKind::Wandering; }, kTuning.facilities.served.value));
}

TEST_CASE("while one of a party sits on a bench the others wait nearby, and all go on once they are up")
{
    Sandbox park;
    park.path({ 0, 0 }, { 8, 0 });
    const auto sitter = park.guest({ 4, 0 });
    const auto others = std::array { park.guest({ 4, 0 }), park.guest({ 4, 0 }) };
    const auto members = std::vector<entt::entity> { sitter, others[0], others[1] };
    park.party(&members);
    auto& r = park.world().registry;
    r.emplace<Linger>(sitter, PathItemKind::Bench, units::Seconds { 5 });
    park.run_seconds(3);
    for (const auto g : others)
    {
        CHECK(r.get<Errand>(g).kind == ErrandKind::Waiting);
        CHECK(r.get<Stride>(g).to != r.get<Stride>(sitter).from);
    }
    // Up again, they walk over, stand with the others a moment and lead on.
    CHECK(park.run_until([&] { return r.get<Errand>(others[0]).kind == ErrandKind::Following; }, 30));
    CHECK(r.get<Errand>(others[1]).kind == ErrandKind::Following);
    CHECK(r.get<Errand>(sitter).kind == ErrandKind::Wandering);
    CHECK(r.get<Stride>(sitter).from == r.get<Stride>(others[0]).to);
}

TEST_CASE("worn out guests take a bench's free seats in turn, no more than it has, and get up once rested")
{
    Sandbox park;
    park.path({ 0, 0 }, { 1, 0 });
    const auto bench = park.item(PathItemKind::Bench, { 0, 0 });
    auto& r = park.world().registry;
    r.get<PathItem>(bench).seats = 2;
    for (i32 i = 0; i < 3; ++i)
        park.guest({ 1, 0 }, { .energy = 0.1f });
    usize most = 0;
    const auto sitting = [&] {
        most = std::max<usize>(most, r.view<Linger>().size());
        return r.view<Linger>().size();
    };
    REQUIRE(park.run_until([&] { return sitting() == 2; }, 120));
    std::vector<i32> seats;
    for (const auto [g, linger] : r.view<Linger>().each())
    {
        CHECK(linger.bench == bench);
        seats.push_back(linger.seat);
    }
    std::ranges::sort(seats);
    CHECK(seats == std::vector { 0, 1 });
    // Rested, one gets up, the third sits down in their place, and all are up again in the end.
    bool rose = false;
    CHECK(park.run_until(
        [&] {
            rose = rose || std::ranges::any_of(r.view<Linger>().each(), [](const auto& l) { return std::get<1>(l).rising; });
            return sitting() == 0 && rose;
        },
        900));
    CHECK(most == 2);
}

TEST_CASE("a worn out guest at a passport post beside a bench has their passport stamped first")
{
    Sandbox park;
    park.path({ 0, 0 }, { 1, 0 });
    const auto post = park.item(PathItemKind::PassportPost, { 0, 0 });
    park.item(PathItemKind::Bench, { 0, 0 });
    auto& r = park.world().registry;
    const auto g = park.guest({ 1, 0 }, { .energy = 0.1f });
    REQUIRE(park.run_until([&] { return r.all_of<Passport>(g); }, 120));
    REQUIRE(r.all_of<Linger>(g));
    CHECK(r.get<Linger>(g).at == PathItemKind::PassportPost);
    CHECK(r.get<Linger>(g).bench == post);
    CHECK(r.view<Linger>().size() == 1);
}

TEST_CASE("a rested guest with something to eat sits down to have it on a bench they pass, and gets up once it is gone")
{
    Sandbox park;
    park.path({ 0, 0 }, { 1, 0 });
    park.item(PathItemKind::Bench, { 0, 0 });
    const auto g = park.guest({ 1, 0 });
    auto& r = park.world().registry;
    r.emplace<Carried>(g, Carried { .food = true, .bites = kTuning.eating.bites, .fill = { 0.05f } });
    REQUIRE(park.run_until([&] { return r.all_of<Linger>(g); }, 120));
    CHECK(r.get<Carried>(g).bites > 0);
    // Up only once it is eaten.
    CHECK(park.run_until([&] { return r.all_of<Linger>(g) && r.get<Linger>(g).rising; }, 600));
    CHECK(r.get<Carried>(g).bites == 0);
}

TEST_CASE("a party stops now and then to stand in a ring facing in, then walks on")
{
    Sandbox park;
    park.path({ 0, 0 }, { 8, 0 });
    const auto a = park.guest({ 4, 0 });
    const auto b = park.guest({ 4, 0 });
    const auto c = park.guest({ 4, 0 });
    const auto members = std::vector<entt::entity> { a, b, c };
    const auto party = park.party(&members);
    auto& r = park.world().registry;
    r.get<Party>(party).huddle = ticks(5);
    park.run(6); // Time to step across to their places
    std::vector<glm::vec3> at;
    for (const auto g : { a, b, c })
    {
        CHECK(r.get<Stride>(g).from == r.get<Stride>(g).to); // Standing
        at.push_back(r.get<Pose>(g).position);
    }
    const glm::vec3 centre = (at[0] + at[1] + at[2]) / 3.0f;
    for (usize k = 0; k < 3; ++k)
    {
        CHECK(glm::distance(at[k], centre) == doctest::Approx(0.7f).epsilon(0.05));
        const glm::vec3 in = centre - at[k];
        const f32 facing = std::atan2(in.x, in.z) - r.get<Pose>(std::array { a, b, c }[k]).heading.value;
        CHECK(std::cos(facing) > 0.99f); // Facing the middle
    }
    CHECK(park.run_until([&] { return r.get<Stride>(a).from != r.get<Stride>(a).to; }, 15)); // On their way again
}

TEST_CASE("a train leaves when its wait is over and its load is in, or after its longest wait whatever its load")
{
    const Departure half { .wait_for = LoadWait::Half, .min_wait = units::Seconds { 10 }, .max_wait = units::Seconds { 60 } };
    CHECK_FALSE(departs(&half, 8, 8, 5));  // Full, but not yet waited its least
    CHECK(departs(&half, 4, 8, 10));       // Half full, waited enough
    CHECK_FALSE(departs(&half, 3, 8, 30)); // Not half full
    CHECK(departs(&half, 0, 8, 60));       // Its longest wait: leaves empty
    CHECK(departs(&half, 3, 7, 10));       // Half of 7 seats is 3, the odd seat left over
    const Departure departure { .wait_for = LoadWait::Quarter };
    CHECK(departs(&departure, 1, 3, 0)); // A quarter of 3 seats is none, so one rider
    const Departure backwards_waits { .min_wait = units::Seconds { 20 }, .max_wait = units::Seconds { 10 } };
    CHECK_FALSE(departs(&backwards_waits, 0, 8, 15)); // Its least wait comes first
    const Departure any_load;
    CHECK_FALSE(departs(&any_load, 0, 8, 1000)); // Any load waits for someone, with no longest wait
    CHECK(departs(&any_load, 1, 8, 0));
}

TEST_CASE("a flat ride starts, runs its loops and stops, and its riders get off only once it has stopped")
{
    CycleRide ride { .start = { 2 }, .run = { 3 }, .stop = { 1 }, .loops = 2 };
    CHECK(cycle_seconds(&ride) == 9);
    CHECK_FALSE(advance_cycle(&ride, 5, false)); // Loading stands still
    CHECK(seconds_into_cycle(&ride) == std::nullopt);
    ride.phase = RidePhase::Starting;
    CHECK_FALSE(advance_cycle(&ride, 1, false));
    CHECK(ride.phase == RidePhase::Starting);
    CHECK_FALSE(advance_cycle(&ride, 2.5f, false)); // Half a second into its first loop
    CHECK(ride.phase == RidePhase::Running);
    CHECK(seconds_into_cycle(&ride) == doctest::Approx(3.5));
    CHECK_FALSE(advance_cycle(&ride, 3, false)); // Into its second loop
    CHECK(ride.loop == 1);
    CHECK_FALSE(advance_cycle(&ride, 1.5f, false)); // Done running, stopping
    CHECK(ride.phase == RidePhase::Stopping);
    CHECK_FALSE(advance_cycle(&ride, 5, true)); // Stuck shut: stays stopped
    CHECK(seconds_into_cycle(&ride) == doctest::Approx(9));
    CHECK(advance_cycle(&ride, 0.1f, false));
    CHECK(ride.phase == RidePhase::Loading);
    CHECK(ride.loop == 0);
}

TEST_CASE("a ride far into its run, or before it, runs no more loops than it has")
{
    CycleRide ride { .start = { 2 }, .run = { 3 }, .stop = { 1 }, .loops = 2, .phase = RidePhase::Running, .in_phase = { 1e30f } };
    advance_cycle(&ride, 0.1f, true); // Held, so it stays stopped
    CHECK(ride.loop == 2);
    CHECK(ride.phase == RidePhase::Stopping);
    CycleRide early { .start = { 2 }, .run = { 3 }, .stop = { 1 }, .loops = 2, .phase = RidePhase::Running, .in_phase = { -1e30f } };
    advance_cycle(&early, 0.1f, false);
    CHECK(early.loop == 0);
    CHECK(early.phase == RidePhase::Running);
}

TEST_CASE("a ride waiting for a full load sends a full train when the queue is long, a part-full one after its longest wait when short")
{
    const auto train_ride = [](Sandbox& park, i32 guests) {
        park.path({ 0, 0 }, { 4, 0 });
        const auto ride = park.flat_ride("Looper", { 4, 0 }, 100, { .capacity = 4, .cycle_seconds = 1000 });
        auto& r = park.world().registry;
        Coaster train;
        train.distance = { 0, 500 };
        train.height = { 0, 0 };
        train.kinds = { Stretch::Plain, Stretch::Plain };
        train.fixed_speed = 5;
        r.emplace<Trains>(ride, Trains { { train }, { { } } });
        r.emplace<Departure>(ride, Departure { .wait_for = LoadWait::Full, .max_wait = units::Seconds { 30 } });
        for (i32 i = 0; i < guests; ++i)
            r.get<Errand>(park.guest({ 4, 0 }, { .cash = { 1000 } })) = { ErrandKind::Heading, ride, 0 };
        return ride;
    };
    {
        Sandbox park;
        const auto ride = train_ride(park, 6);
        const auto& fleet = park.world().registry.get<Trains>(ride);
        CHECK(park.run_until([&] { return fleet.trains[0].running; }, 5));
        CHECK(fleet.riders[0].size() == 4);
    }
    {
        Sandbox park;
        const auto ride = train_ride(park, 2);
        const auto& fleet = park.world().registry.get<Trains>(ride);
        park.run_seconds(25);
        CHECK_FALSE(fleet.trains[0].running);
        CHECK(fleet.riders[0].size() == 2);
        CHECK(park.run_until([&] { return fleet.trains[0].running; }, 10));
        CHECK(fleet.riders[0].size() == 2);
    }
}

TEST_CASE("a kart race sets off only once every kart has its driver, however long its longest wait")
{
    const auto kart_ride = [](Sandbox& park, i32 guests) {
        park.path({ 0, 0 }, { 4, 0 });
        const auto ride = park.flat_ride("Karts", { 4, 0 }, 100, { .capacity = 1, .cycle_seconds = 1000 });
        auto& r = park.world().registry;
        // Two karts on a 100 m loop, its first 10 m the station.
        Coaster kart;
        for (f32 d = 0; d <= 100; d += 5)
        {
            kart.distance.push_back(d);
            kart.height.push_back(0);
            kart.kinds.push_back(d < 10 ? Stretch::Station : Stretch::Plain);
        }
        kart.train_length = 1.6f;
        kart.start = 10;
        kart.at = 10;
        std::vector<Coaster> karts(2, kart);
        Race race = race_of(karts, 1);
        grid_karts(&race, karts);
        r.emplace<Trains>(ride, Trains { std::move(karts), { { }, { } } });
        r.emplace<Race>(ride, std::move(race));
        r.emplace<Departure>(ride, Departure { .wait_for = LoadWait::Any, .max_wait = units::Seconds { 5 } });
        for (i32 i = 0; i < guests; ++i)
            r.get<Errand>(park.guest({ 4, 0 }, { .cash = { 1000 } })) = { ErrandKind::Heading, ride, 0 };
        return ride;
    };
    {
        Sandbox park;
        const auto ride = kart_ride(park, 1);
        const auto& fleet = park.world().registry.get<Trains>(ride);
        park.run_seconds(40);
        CHECK(fleet.riders[0].size() + fleet.riders[1].size() == 1);
        CHECK(park.world().registry.get<Race>(ride).stage == RaceStage::Grid);
    }
    {
        Sandbox park;
        const auto ride = kart_ride(park, 2);
        const auto& r = park.world().registry;
        CHECK(park.run_until([&] { return r.get<Race>(ride).stage == RaceStage::Running; }, 40));
        CHECK(r.get<Trains>(ride).riders[0].size() == 1);
        CHECK(r.get<Trains>(ride).riders[1].size() == 1);
    }
}

TEST_CASE("a ride reckons its riders an hour from its departures")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Spinner", { 4, 0 }, 100, { .capacity = 2, .cycle_seconds = 10 });
    auto& r = park.world().registry;
    for (i32 i = 0; i < 12; ++i)
        r.get<Errand>(park.guest({ 4, 0 }, { .cash = { 1000 } })) = { ErrandKind::Heading, ride, 0 };
    const auto& f = r.get<CycleRide>(ride);
    CHECK(f.per_hour == 0);
    park.run_seconds(45);
    // Two riders every 10 s or so, a little over with the step it takes to load.
    CHECK(f.per_hour == doctest::Approx(720).epsilon(0.1));
}

TEST_CASE("walkers keep an even pace and a steady way through tiles, their party with them")
{
    Sandbox park;
    park.path({ 0, 0 }, { 40, 0 });
    park.shop("Drinks", Product::Drink, { 40, 0 }, 150); // Somewhere to head for the whole way, with no stops to think
    const auto lead = park.guest({ 0, 0 }, { .thirst = 0.9f, .cash = { 1000 } });
    const auto follower = park.guest({ 0, 0 });
    const auto members = std::vector<entt::entity> { lead, follower };
    park.party(&members);
    auto& r = park.world().registry;
    park.run(4);
    for (i32 t = 0; t < 300; ++t)
    {
        park.run(1);
        for (const auto g : { lead, follower })
        {
            const auto& pose = r.get<Pose>(g);
            const f32 step = glm::distance(glm::vec2(pose.was.x, pose.was.z), glm::vec2(pose.position.x, pose.position.z));
            CHECK(step > 0.25f); // Never stopping at a tile, nor waiting on the leader
            CHECK(step < 0.4f);
            CHECK(std::abs(std::remainder(pose.heading.value - pose.was_heading.value, 2 * glm::pi<f32>())) < 0.3f);
        }
    }
}

TEST_CASE("party members walk each in a place of their own, not inside one another")
{
    Sandbox park;
    park.path({ 0, 0 }, { 60, 0 });
    park.shop("Drinks", Product::Drink, { 60, 0 }, 150); // Somewhere to head for the whole way, with no stops to think
    std::vector<entt::entity> members;
    for (i32 i = 0; i < 6; ++i)
        members.push_back(park.guest({ 0, 0 }, { .thirst = i == 0 ? 0.9f : 0.0f, .cash = { 1000 } }));
    park.party(&members);
    auto& r = park.world().registry;
    park.run_seconds(15); // Time to spread out from where they all came in
    f32 closest = 100;
    for (i32 t = 0; t < 400; ++t)
    {
        park.run(1);
        for (usize i = 0; i < members.size(); ++i)
            for (usize k = i + 1; k < members.size(); ++k)
                closest = std::min(closest, glm::distance(r.get<Pose>(members[i]).position, r.get<Pose>(members[k]).position));
    }
    CHECK(closest > 0.45f);
}

TEST_CASE("a ride being tested runs empty, and guests are let on only once it is open")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Twister", { 4, 0 }, 0, { .capacity = 4, .cycle_seconds = 10 });
    auto& r = park.world().registry;
    r.get<Attraction>(ride).open = false;
    CHECK_FALSE(park.run_until([&] { return r.get<CycleRide>(ride).phase != RidePhase::Loading; }, 30)); // Closed: stands still
    r.get<Attraction>(ride).testing = true;
    CHECK(park.run_until([&] { return r.get<CycleRide>(ride).phase != RidePhase::Loading; }, 5));
    CHECK(r.get<CycleRide>(ride).riders.empty());
}

TEST_CASE("of two rides as near, guests do not always take the same one")
{
    Sandbox park;
    park.path({ 0, 0 }, { 8, 0 });
    // Both entered from the same path tile.
    const auto one = park.flat_ride("One", { 4, 0 }, 0, { .capacity = 4, .cycle_seconds = 20 });
    const auto other = park.flat_ride("Other", { 4, 0 }, 0, { .capacity = 4, .cycle_seconds = 20 });
    for (i32 i = 0; i < 12; ++i)
        park.guest({ 0, 0 }, { .cash = { 1000 } });
    park.run_seconds(900);
    const auto& r = park.world().registry;
    CHECK(r.get<Attraction>(one).customers > 0);
    CHECK(r.get<Attraction>(other).customers > 0);
}

TEST_CASE("pulling a ride down sends its riders and its queue off on the paths")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Spinner", { 4, 0 }, 200, { .capacity = 2, .cycle_seconds = 600 });
    auto& r = park.world().registry;
    std::vector<entt::entity> guests;
    for (i32 i = 0; i < 3; ++i)
    {
        const auto g = park.guest({ 4, 0 }, { .cash = { 1000 } });
        r.get<Errand>(g) = { ErrandKind::Heading, ride, 0 };
        guests.push_back(g);
    }
    park.run(2);
    REQUIRE(r.get<Errand>(guests[0]).kind == ErrandKind::Riding);
    REQUIRE(r.get<Errand>(guests[2]).kind == ErrandKind::Queueing);

    pull_down(&park.world(), ride);
    CHECK_FALSE(r.valid(ride));
    for (const auto g : guests)
    {
        CHECK(r.get<Errand>(g).kind == ErrandKind::Wandering);
        CHECK(park.world().paths.nearest(r.get<Pose>(g).position).has_value());
    }
    park.run_seconds(30);
    for (const auto g : guests)
        CHECK(park.world().paths.nearest(r.get<Pose>(g).position).has_value());
}

TEST_CASE("on a ride with two stations, riders get on at either and off at the other")
{
    Sandbox park;
    park.path({ 0, 0 }, { 9, 0 });
    const auto ride = park.flat_ride("Railway", { 1, 0 }, 100, { .capacity = 4, .cycle_seconds = 1000, .exit = glm::ivec2 { 2, 0 } });
    auto& r = park.world().registry;
    const auto& paths = park.world().paths;
    const NodeId far_in = *paths.find({ 8, 0, 0 });
    const NodeId far_out = *paths.find({ 7, 0, 0 });
    r.get<CycleRide>(ride).stops.push_back({ .entrance = far_in, .exit = far_out, .saved = std::optional<usize> { 1 } });
    Coaster track;
    track.distance = { 0, 100 };
    track.height = { 0, 0 };
    track.kinds = { Stretch::Plain, Stretch::Plain };
    track.fixed_speed = 10;
    track.stops = { 40 };
    r.emplace<Trains>(ride, Trains { { track }, { { } } });
    const auto near = park.guest({ 1, 0 }, { .cash = { 1000 } });
    const auto far = park.guest({ 8, 0 }, { .cash = { 1000 } });
    r.get<Errand>(near) = { ErrandKind::Heading, ride, 0 };
    r.get<Errand>(far) = { ErrandKind::Heading, ride, 0 };
    park.run(2);
    CHECK(r.get<Errand>(near).kind == ErrandKind::Riding);
    CHECK(r.get<Errand>(near).off == 1);
    CHECK(r.get<Errand>(far).kind == ErrandKind::Queueing);
    CHECK(r.get<Errand>(far).station == 1);
    CHECK(r.get<Errand>(far).off == 0);
    // At the other station the first gets off at its exit, and the second gets on.
    CHECK(park.run_until([&] { return r.get<Errand>(near).kind != ErrandKind::Riding; }, 10));
    CHECK(r.get<Stride>(near).from == far_out);
    CHECK(r.get<Errand>(far).kind == ErrandKind::Riding);
    CHECK(park.run_until([&] { return r.get<Errand>(far).kind != ErrandKind::Riding; }, 15));
    CHECK(r.get<Stride>(far).from == *paths.find({ 2, 0, 0 }));
    CHECK(r.get<Attraction>(ride).customers == 2);
}

TEST_CASE("a test of a ride with two stations runs round to its start, its results the average of the runs between them")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Railway", { 4, 0 }, 100, { .capacity = 4, .cycle_seconds = 1000 });
    auto& r = park.world().registry;
    r.get<Attraction>(ride).open = false;
    r.get<Attraction>(ride).testing = true;
    r.get<CycleRide>(ride).untested = true;
    r.get<CycleRide>(ride).stops.emplace_back();
    Coaster track;
    track.distance = { 0, 100 };
    track.height = { 0, 0 };
    track.kinds = { Stretch::Plain, Stretch::Plain };
    track.fixed_speed = 10;
    track.stops = { 40 };
    r.emplace<Trains>(ride, Trains { { track }, { { } } });
    // Not done at the second station: it stops there, and goes on round.
    CHECK(park.run_until([&] { return r.get<Trains>(ride).trains[0].travelled > 50; }, 10));
    CHECK_FALSE(r.get<Trains>(ride).lap_done.has_value());
    CHECK(park.run_until([&] { return r.get<Trains>(ride).lap_done.has_value(); }, 15));
    CHECK_FALSE(r.get<CycleRide>(ride).untested);
    const Trains& fleet = r.get<Trains>(ride);
    CHECK(fleet.trains[0].travelled == 0);
    // 40 m there and 60 m back at 10 m/s: runs of 4 s and 6 s, 5 s and 50 m on average, to within a step.
    CHECK(fleet.lap_time.value == doctest::Approx(5).epsilon(0.06));
    REQUIRE(fleet.lap_results);
    CHECK(fleet.lap_results->ride_length.value == doctest::Approx(50).epsilon(0.07));
    CHECK(fleet.lap_results->max_speed == doctest::Approx(10).epsilon(0.02));
}

TEST_CASE("an open ride's run counts only from a station riders get on at to one they get off at")
{
    Sandbox park;
    park.path({ 0, 0 }, { 9, 0 });
    const auto ride = park.flat_ride("Railway", { 1, 0 }, 100, { .capacity = 4, .cycle_seconds = 1000, .exit = glm::ivec2 { 2, 0 } });
    auto& r = park.world().registry;
    r.get<CycleRide>(ride).stops.emplace_back(); // A second station with no doors
    Coaster track;
    track.distance = { 0, 100 };
    track.height = { 0, 0 };
    track.kinds = { Stretch::Plain, Stretch::Plain };
    track.fixed_speed = 10;
    track.stops = { 40 };
    r.emplace<Trains>(ride, Trains { { track }, { { } } });
    const auto rider = park.guest({ 1, 0 }, { .cash = { 1000 } });
    r.get<Errand>(rider) = { ErrandKind::Heading, ride, 0 };
    REQUIRE(park.run_until([&] { return r.get<Trains>(ride).lap_done.has_value(); }, 40));
    // It stops at the second station but the run goes on through it: one run, the whole way round.
    const Trains& fleet = r.get<Trains>(ride);
    CHECK(fleet.lap_time.value == doctest::Approx(10).epsilon(0.05));
    REQUIRE(fleet.lap_results);
    CHECK(fleet.lap_results->ride_length.value == doctest::Approx(100).epsilon(0.05));
}

TEST_CASE("an open ride whose start has no exit runs on through it, averaging every run since it opened")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Railway", { 4, 0 }, 100, { .capacity = 4, .cycle_seconds = 1000 });
    auto& r = park.world().registry;
    CycleRide& cycle = r.get<CycleRide>(ride);
    cycle.entrance_placed = true;
    cycle.exit = std::nullopt;
    cycle.stops.push_back({ .entrance_placed = true, .exit_placed = true });               // Doors with no path to them yet
    r.emplace_or_replace<Departure>(ride, Departure { .max_wait = units::Seconds { 1 } }); // Runs empty
    Coaster track;
    track.distance = { 0, 100 };
    track.height = { 0, 0 };
    track.kinds = { Stretch::Plain, Stretch::Plain };
    track.fixed_speed = 10;
    track.stops = { 40 };
    r.emplace<Trains>(ride, Trains { { track }, { { } } });
    // The first run, 40 m to the second station, is told at once; to within the steps it sets off and stops in.
    REQUIRE(park.run_until([&] { return r.get<Trains>(ride).lap_done.has_value(); }, 15));
    Trains& fleet = r.get<Trains>(ride);
    CHECK(fleet.lap_time.value == doctest::Approx(4).epsilon(0.07));
    REQUIRE(fleet.lap_results);
    CHECK(fleet.lap_results->ride_length.value == doctest::Approx(40).epsilon(0.1));
    // The next runs on through the start, 100 m back to the second station: 70 m on average.
    fleet.lap_done.reset();
    REQUIRE(park.run_until([&] { return r.get<Trains>(ride).lap_done.has_value(); }, 30));
    REQUIRE(fleet.lap_results);
    CHECK(fleet.lap_results->ride_length.value == doctest::Approx(70).epsilon(0.07));
}

TEST_CASE("on a ride whose first station has no way to the paths, riders get off where they got on")
{
    Sandbox park;
    park.path({ 0, 0 }, { 9, 0 });
    const auto ride = park.flat_ride("Railway", { 1, 0 }, 100, { .capacity = 4, .cycle_seconds = 1000, .exit = glm::ivec2 { 2, 0 } });
    auto& r = park.world().registry;
    const auto& paths = park.world().paths;
    const NodeId far_in = *paths.find({ 8, 0, 0 });
    const NodeId far_out = *paths.find({ 7, 0, 0 });
    r.get<CycleRide>(ride).stops.push_back({ .entrance = far_in, .exit = far_out, .saved = std::optional<usize> { 1 } });
    Coaster track;
    track.distance = { 0, 100 };
    track.height = { 0, 0 };
    track.kinds = { Stretch::Plain, Stretch::Plain };
    track.fixed_speed = 10;
    track.stops = { 40 };
    r.emplace<Trains>(ride, Trains { { track }, { { } } });
    // One gets on at the first station; then it loses its way to the paths.
    const auto first = park.guest({ 1, 0 }, { .cash = { 1000 } });
    r.get<Errand>(first) = { ErrandKind::Heading, ride, 0 };
    REQUIRE(park.run_until([&] { return r.get<Errand>(first).kind == ErrandKind::Riding; }, 10));
    r.get<CycleRide>(ride).exit = std::nullopt;
    r.get<Attraction>(ride).entrance = std::nullopt;
    const auto guest = park.guest({ 8, 0 }, { .cash = { 1000 } });
    r.get<Errand>(guest) = { ErrandKind::Heading, ride, 0 };
    REQUIRE(park.run_until([&] { return r.get<Errand>(guest).kind == ErrandKind::Queueing; }, 10));
    CHECK(r.get<Errand>(guest).off == 1);
    CHECK(park.run_until([&] { return r.get<Errand>(guest).kind == ErrandKind::Riding; }, 30));
    CHECK(park.run_until([&] { return r.get<Errand>(guest).kind != ErrandKind::Riding; }, 60));
    CHECK(r.get<Stride>(guest).from == far_out);
}

TEST_CASE("a guest going far rides from one station of a ride to another when that is sooner, and walks on")
{
    // There and back round a bend: a long walk to a stand within reach.
    Sandbox park;
    park.path({ 0, 0 }, { 20, 0 }).path({ 20, 1 }, { 20, 2 }).path({ 19, 2 }, { 0, 2 });
    const auto stand = park.shop("Drinks", Product::Drink, { 0, 2 }, 100);
    const auto ride = park.flat_ride("Railway", { 1, 0 }, 100, { .capacity = 4, .cycle_seconds = 30, .exit = glm::ivec2 { 2, 0 } });
    auto& r = park.world().registry;
    const auto& paths = park.world().paths;
    r.get<CycleRide>(ride).stops.push_back({ .entrance = *paths.find({ 2, 2, 0 }), .exit = *paths.find({ 1, 2, 0 }), .saved = std::optional<usize> { 1 } });
    Coaster track;
    track.distance = { 0, 100 };
    track.height = { 0, 0 };
    track.kinds = { Stretch::Plain, Stretch::Plain };
    track.fixed_speed = 10;
    track.stops = { 50 };
    r.emplace<Trains>(ride, Trains { { track }, { { } } });
    const auto guest = park.guest({ 0, 0 }, { .thirst = 0.9f, .cash = { 1000 } });
    bool crossed = false;
    CHECK(park.run_until(
        [&] {
            crossed = crossed || r.all_of<Crossing>(guest);
            return r.get<Attraction>(stand).customers == 1;
        },
        90));
    CHECK(crossed);
    CHECK(r.get<Attraction>(ride).customers == 1);
    CHECK(r.get<Wallet>(guest).cash.value == 800);
    CHECK_FALSE(r.all_of<Crossing>(guest));
}

TEST_CASE("a party waits on a tile every member can walk to, not behind a no-entry sign at the ride's exit")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 }).path({ 3, 1 }, { 3, 2 });
    // The exit comes out at the end of a spur whose mouth bars guests coming in from the main path.
    const auto ride = park.flat_ride("Spinner", { 6, 0 }, 0, { .capacity = 4, .cycle_seconds = 30, .exit = glm::ivec2 { 3, 2 } });
    auto& paths = park.world().paths;
    const NodeId mouth = *paths.find({ 3, 1, 0 });
    const NodeId main = *paths.find({ 3, 0, 0 });
    paths.set_no_entry(mouth, rct3::park::Side::kRowBefore, true);
    const auto leader = park.guest({ 6, 0 });
    const auto queasy = park.guest({ 6, 0 }, { .nausea = 0.9f }); // Too sick to ride
    const auto members = std::vector<entt::entity> { leader, queasy };
    const auto party = park.party(&members);
    auto& r = park.world().registry;
    r.get<Errand>(leader) = { ErrandKind::Heading, ride, 0 };
    REQUIRE(park.run_until([&] { return r.get<Errand>(queasy).kind == ErrandKind::Waiting && r.get<Party>(party).gather && r.get<Party>(party).gather->value < paths.nodes().size(); }, 10));
    CHECK(r.get<Party>(party).gather == main);
    CHECK(park.run_until(
        [&] {
            const auto& s = r.get<Stride>(queasy);
            return s.route.empty() && s.from == main && s.to == main;
        },
        30));
}

TEST_CASE("one let go where they find no way to their party is lost a while, then put with it; one it can reach it walks to")
{
    for (const bool one_way : { false, true })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 6, 0 }).path({ 3, 1 }, { 3, 2 }).path({ 10, 0 }, { 12, 0 });
        // A spur whose mouth bars guests coming in from the main path, and a stretch of path joined to nothing.
        auto& paths = park.world().paths;
        paths.set_no_entry(*paths.find({ 3, 1, 0 }), rct3::park::Side::kRowBefore, true);
        const auto a = park.guest({ 3, 2 });
        const auto b = park.guest({ 3, 2 });
        const auto c = park.guest({ 3, 2 });
        const auto members = std::vector<entt::entity> { a, b, c };
        const auto party = park.party(&members);
        auto& r = park.world().registry;
        REQUIRE(pick_up(&park.world(), c));
        const NodeId drop = *paths.find({ one_way ? 6 : 11, 0, 0 });
        REQUIRE(let_go(&park.world(), c, paths.centre(drop)));
        const auto together = [&] { return std::ranges::all_of(r.get<Party>(party).members, [&](entt::entity m) { return r.get<Stride>(m).to == r.get<Stride>(a).to; }) && r.get<Party>(party).members.size() == 3; };
        if (one_way)
        {
            // They can walk down to the main path but not back up: the others come to them.
            CHECK(park.run_until([&] { return together() && r.get<Stride>(a).to == drop; }, 60));
            CHECK_FALSE(r.all_of<Lost>(c));
        }
        else
        {
            CHECK(park.run_until([&] { return r.all_of<Lost>(c); }, 30));
            CHECK(std::ranges::any_of(r.get<Thoughts>(c).recent, [](const Thought& t) { return t.kind == ThoughtKind::Lost; }));
            park.run_seconds(5);
            CHECK(r.all_of<Lost>(c)); // Standing lost a while, the others waiting
            CHECK(r.get<Errand>(a).kind == ErrandKind::Waiting);
            CHECK(park.run_until([&] { return !r.all_of<Lost>(c) && together(); }, 30));
        }
        // Then on together behind the leader.
        CHECK(park.run_until([&] { return r.get<Errand>(c).kind == ErrandKind::Following; }, 30));
    }
}
