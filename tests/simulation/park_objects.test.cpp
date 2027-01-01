// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "simulation/boat.hpp"
#include "simulation/coaster.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/import_park.hpp"
#include "simulation/rides.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/stalls.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"
#include "simulation/vip.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <doctest/doctest.h>
#include <tuple>
#include <utility>
#include <vector>

using namespace rct3::simulation;
namespace units = rct3::units;

TEST_CASE("guests use toilets, cash machines and first aid when they need them")
{
    {
        Sandbox park;
        park.path({ 0, 0 }, { 6, 0 });
        const auto toilet = park.shop("Toilet", Product::Toilet, { 6, 0 }, 20);
        const auto g = park.guest({ 0, 0 }, { .bladder = 0.9f });
        auto& r = park.world().registry;
        CHECK(park.run_until([&] { return r.get<Needs>(g).bladder.value < 0.1f; }, 60));
        CHECK(r.get<Attraction>(toilet).customers == 1);
        CHECK(r.get<Wallet>(g).cash.value == 5000 - 20);
        CHECK_FALSE(r.all_of<Carried>(g)); // Nothing to carry away
    }
    {
        Sandbox park;
        park.path({ 0, 0 }, { 6, 0 });
        park.shop("Cash", Product::CashMachine, { 6, 0 }, 0);
        const auto g = park.guest({ 0, 0 }, { .cash = { 100 } });
        CHECK(park.run_until([&] { return park.world().registry.get<Wallet>(g).cash.value > 100; }, 60));
    }
    {
        Sandbox park;
        park.path({ 0, 0 }, { 6, 0 });
        park.shop("First aid", Product::FirstAid, { 6, 0 }, 0);
        const auto g = park.guest({ 0, 0 }, { .nausea = 0.9f });
        CHECK(park.run_until([&] { return park.world().registry.get<Mood>(g).nausea.value == 0; }, 60));
    }
}

TEST_CASE("a guest will not pay more for a toilet than their need makes it worth")
{
    for (const bool dear : { false, true })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 6, 0 });
        // Just over what a guest needing it this much pays, or well under.
        const auto toilet = park.shop("Toilet", Product::Toilet, { 6, 0 }, dear ? kTuning.facilities.toilet_worth.value * 9 / 10 + 10 : kTuning.facilities.toilet_worth.value / 2);
        const auto g = park.guest({ 0, 0 }, { .bladder = 0.9f });
        auto& r = park.world().registry;
        const auto thought = [&](ThoughtKind kind) { return r.all_of<Thoughts>(g) && std::ranges::any_of(r.get<Thoughts>(g).recent, [&](const Thought& t) { return t.kind == kind; }); };
        park.run_seconds(30);
        CHECK(r.get<Attraction>(toilet).customers == (dear ? 0 : 1));
        CHECK(thought(ThoughtKind::NotPayingToilet) == dear);
    }
}

TEST_CASE("a guest stays at a toilet or first aid the longer the more they needed it")
{
    // How long the guest stands at the facility, from paying to walking on.
    const auto stay = [](Product product, f32 need) {
        Sandbox park;
        park.path({ 0, 0 }, { 6, 0 });
        park.shop("Facility", product, { 6, 0 }, 0);
        const auto g = park.guest({ 0, 0 }, { .bladder = product == Product::Toilet ? need : 0.0f, .nausea = product == Product::FirstAid ? need : 0.0f });
        auto& r = park.world().registry;
        const auto buying = [&] { return r.get<Errand>(g).kind == ErrandKind::Buying; };
        REQUIRE(park.run_until(buying, 60));
        f32 seconds = 0;
        while (buying() && seconds < 60)
        {
            park.run_seconds(0.5f);
            seconds += 0.5f;
        }
        return seconds;
    };
    // Just enough to go there, and not quite sick enough to throw up on the way.
    for (const auto [product, least, most] : { std::tuple { Product::Toilet, 0.65f, 1.0f }, std::tuple { Product::FirstAid, 0.6f, 0.75f } })
    {
        const f32 longest = stay(product, most);
        CHECK(longest >= kTuning.facilities.relief.value * most - 1);
        CHECK(stay(product, least) < longest - 1);
        CHECK(stay(product, least) >= kTuning.facilities.served.value);
    }
}

TEST_CASE("a guest who cannot afford what they want draws cash, though they have more than a little")
{
    {
        // Only dearer food than they have money for.
        Sandbox park;
        park.path({ 0, 0 }, { 6, 0 });
        park.shop("Food", Product::Food, { 6, 0 }, 3000);
        park.shop("Cash", Product::CashMachine, { 0, 0 }, 0);
        const auto g = park.guest({ 3, 0 }, { .hunger = 0.9f, .cash = { 2000 } });
        CHECK(park.run_until([&] { return park.world().registry.get<Wallet>(g).withdrawn.value > 0; }, 60));
    }
    {
        // Turned away for want of money where they could not see the price first.
        Sandbox park;
        park.path({ 0, 0 }, { 6, 0 });
        park.shop("Cash", Product::CashMachine, { 6, 0 }, 0);
        const auto g = park.guest({ 0, 0 }, { .cash = { 2000 } });
        auto& r = park.world().registry;
        r.get<Wallet>(g).needs_cash = true;
        CHECK(park.run_until([&] { return r.get<Wallet>(g).withdrawn.value > 0; }, 60));
        CHECK_FALSE(r.get<Wallet>(g).needs_cash);
    }
}

TEST_CASE("tired guests sit on the benches they pass, as many as there are seats, and rest")
{
    Sandbox park;
    park.path({ 0, 0 }, { 1, 0 });
    park.item(PathItemKind::Bench, { 0, 0 });
    std::vector<entt::entity> guests;
    for (i32 i = 0; i < 6; ++i)
        guests.push_back(park.guest({ 1, 0 }, { .energy = 0.1f }));
    auto& r = park.world().registry;
    usize most = 0;
    for (i32 t = 0; t < 400; ++t)
    {
        park.run(1);
        most = std::max<usize>(most, r.view<Linger>().size());
    }
    CHECK(most > 0);
    CHECK(most <= 3);
    CHECK(std::ranges::any_of(guests, [&](entt::entity g) { return r.get<Mood>(g).energy.value > 0.2f; }));
}

TEST_CASE("a guest walking about keeps their energy, and one resting on a bench gets it back to that and no further")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    park.item(PathItemKind::Bench, { 4, 0 });
    const f32 rested = park.world().moods.rested.value;
    const auto walker = park.guest({ 0, 0 }, { .energy = rested });
    const auto tired = park.guest({ 4, 0 }, { .energy = 0.1f });
    auto& r = park.world().registry;
    f32 most = 0;
    for (i32 t = 0; t < 120; ++t)
    {
        park.run_seconds(1);
        most = std::max(most, r.get<Mood>(tired).energy.value);
    }
    CHECK(r.get<Mood>(walker).energy.value == doctest::Approx(rested));
    CHECK(most == doctest::Approx(rested));
}

TEST_CASE("a worn-out guest with nowhere to go walks to a free bench not far off, but not to a far one")
{
    for (const i32 far : { 5, 20 })
    {
        Sandbox park;
        // A side path off the main one, the bench at its end, so wandering alone seldom finds it.
        park.path({ 0, 0 }, { 24, 0 }).path({ 2, 1 }, { 2, far });
        const auto bench = park.item(PathItemKind::Bench, { 2, far });
        const auto g = park.guest({ 0, 0 }, { .energy = 0.1f });
        auto& r = park.world().registry;
        const NodeId bench_node = r.get<PathItem>(bench).node;
        const bool headed = park.run_until(
            [&] {
                const auto& route = r.get<Stride>(g).route;
                return !route.empty() && route.back() == bench_node;
            },
            10);
        CHECK(headed == (far == 5));
        if (far == 5)
        {
            CHECK(park.run_until([&] { return r.all_of<Linger>(g); }, 60));
            CHECK(r.get<Linger>(g).bench == bench);
        }
    }
}

TEST_CASE("guests stop at a view, cheered by it, and vandals leave it be")
{
    Sandbox park;
    park.path({ 0, 0 }, { 1, 0 });
    const auto view = park.item(PathItemKind::PhotoSpot, { 0, 0 });
    const auto g = park.guest({ 1, 0 }, { .happiness = 0.3f });
    auto& r = park.world().registry;
    CHECK(park.run_until([&] { return r.all_of<Linger>(g); }, 120));
    CHECK(r.get<Linger>(g).at == PathItemKind::PhotoSpot);
    const f32 before = r.get<Mood>(g).happiness.value;
    park.run_seconds(10);
    CHECK(r.get<Mood>(g).happiness.value > before);
    r.get<Mood>(g).happiness.value = 0;
    park.run_seconds(600);
    CHECK_FALSE(r.get<PathItem>(view).broken);
}

TEST_CASE("guests seldom stop at an effect or animatronic, far less than at a view")
{
    std::array<usize, 2> stopped { };
    for (const PathItemKind kind : { PathItemKind::Sight, PathItemKind::PhotoSpot })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 1, 0 });
        park.item(kind, { 0, 0 });
        for (i32 i = 0; i < 10; ++i)
            park.guest({ 1, 0 });
        auto& r = park.world().registry;
        for (i32 t = 0; t < 2000; ++t)
        {
            park.run(1);
            stopped[kind == PathItemKind::PhotoSpot] += r.view<Linger>().size();
        }
    }
    CHECK(stopped[1] > 0);
    CHECK(stopped[0] * 4 < stopped[1]);
}

TEST_CASE("guests think the scenery round them great, or else the paths tidy")
{
    for (const bool planted : { true, false })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 3, 0 });
        std::vector<rct3::save::model::PlacedObject> trees;
        for (i32 i = 0; i < 30; ++i)
            trees.push_back({ .id = static_cast<u64>(i + 1), .col = i % 4, .row = 1 });
        import_scenery(&park.world(), trees, [&](const rct3::save::model::PlacedObject&) { return planted ? 1.0f : 0.0f; });
        const auto g = park.guest({ 0, 0 });
        auto& r = park.world().registry;
        const auto thought = [&](ThoughtKind kind) {
            const auto* thoughts = r.try_get<Thoughts>(g);
            return thoughts != nullptr && std::ranges::contains(thoughts->recent, kind, &Thought::kind);
        };
        CHECK(park.run_until([&] { return thought(planted ? ThoughtKind::GreatScenery : ThoughtKind::ReallyTidy); }, 3000));
        CHECK_FALSE(thought(planted ? ThoughtKind::ReallyTidy : ThoughtKind::GreatScenery));
    }
}

TEST_CASE("scenery taken away stops counting round the paths at once, never below none")
{
    Sandbox park;
    park.path({ 0, 0 }, { 3, 0 });
    const rct3::save::model::PlacedObject tree { .id = 1, .col = 0, .row = 1 };
    import_scenery(&park.world(), std::span(&tree, 1), [](const rct3::save::model::PlacedObject&) { return 2.0f; });
    const auto& near = park.world().registry.ctx().get<SceneryNear>().by_node;
    REQUIRE(std::ranges::any_of(near, [](f32 w) { return w > 0; }));
    add_scenery(&park.world(), &tree, -2.0f);
    CHECK(std::ranges::all_of(near, [](f32 w) { return w == 0; }));
    add_scenery(&park.world(), &tree, -2.0f);
    CHECK(std::ranges::all_of(near, [](f32 w) { return w == 0; }));
}

TEST_CASE("a party with the player's guest in it has its photo taken at a photo spot, others do not")
{
    for (const bool avatar : { true, false })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 1, 0 });
        park.item(PathItemKind::PhotoSpot, { 0, 0 });
        const auto leader = park.guest({ 1, 0 });
        const auto friend_ = park.guest({ 1, 0 });
        const auto members = std::vector<entt::entity> { leader, friend_ };
        park.party(&members);
        auto& r = park.world().registry;
        r.get<Visitor>(friend_).avatar = avatar;
        CHECK(park.run_until([&] { return r.all_of<Linger>(leader); }, 120));
        CHECK(r.get<Linger>(leader).at == PathItemKind::PhotoSpot);
        const auto* photos = r.ctx().find<Photos>();
        if (avatar)
        {
            REQUIRE(photos != nullptr);
            REQUIRE(photos->taken.size() == 1);
            CHECK(photos->taken[0].guest == friend_);
            CHECK(std::ranges::contains(r.get<Thoughts>(friend_).recent, ThoughtKind::Photographee, &Thought::kind));
            CHECK(std::ranges::contains(r.get<Thoughts>(leader).recent, ThoughtKind::Photographer, &Thought::kind));
            // The party stops at that view, the photographer filming.
            CHECK(r.get<Linger>(leader).camera);
            CHECK(!r.get<Linger>(friend_).camera);
            CHECK(r.get<Linger>(friend_).bench == r.get<Linger>(leader).bench);
        }
        else
            CHECK((photos == nullptr || photos->taken.empty()));
    }
}

TEST_CASE("special attractions are told apart by the kind their item stores")
{
    CHECK(facility_of(11) == Product::Toilet);
    CHECK(facility_of(12) == Product::CashMachine);
    CHECK(facility_of(13) == Product::FirstAid);
    CHECK(facility_of(14) == std::nullopt);
}

TEST_CASE("path items are told apart by the setting their item's data names")
{
    using rct3::park::ItemCategory;
    using rct3::park::PathFeature;
    const auto feature = std::to_underlying(ItemCategory::PathFeature);
    CHECK(sight_of(feature, PathFeature::Vista) == PathItemKind::PhotoSpot);
    CHECK(sight_of(feature, PathFeature::Speaker) == PathItemKind::Speaker);
    CHECK(sight_of(feature, PathFeature::PassportPost) == PathItemKind::PassportPost);
    CHECK(sight_of(feature, PathFeature::Fountain) == PathItemKind::Fountain);
    CHECK(sight_of(feature, PathFeature::WaterCannon) == PathItemKind::WaterCannon);
    CHECK(sight_of(feature, PathFeature::None) == std::nullopt);
    CHECK(sight_of(std::to_underlying(ItemCategory::Effect), PathFeature::None) == PathItemKind::Sight);
    CHECK(sight_of(std::to_underlying(ItemCategory::Animatronic), PathFeature::None) == PathItemKind::Sight);
    CHECK(sight_of(std::to_underlying(ItemCategory::Bench), PathFeature::None) == std::nullopt);
}

TEST_CASE("guests passing jumping fountains turn to look, and some like them, without stopping to watch")
{
    Sandbox park;
    park.path({ 0, 0 }, { 1, 0 });
    park.item(PathItemKind::Fountain, { 0, 0 });
    std::vector<entt::entity> guests;
    for (i32 i = 0; i < 6; ++i)
        guests.push_back(park.guest({ 1, 0 }));
    auto& r = park.world().registry;
    bool glanced = false;
    bool walked_on = false; // A glancer still going, from one tick to the next
    for (i32 t = 0; t < 600; ++t)
    {
        std::vector<glm::vec3> was;
        for (const entt::entity g : guests)
            was.push_back(r.get<Pose>(g).position);
        park.run(1);
        for (usize i = 0; i < guests.size(); ++i)
            if (const auto* glance = r.try_get<Glance>(guests[i]))
            {
                glanced = glanced || r.all_of<PathItem>(glance->at);
                walked_on = walked_on || r.get<Pose>(guests[i]).position != was[i];
            }
        CHECK(r.view<Linger>().empty());
    }
    CHECK(glanced);
    CHECK(walked_on);
    CHECK(std::ranges::any_of(guests, [&](entt::entity g) {
        const auto* thoughts = r.try_get<Thoughts>(g);
        return thoughts != nullptr && std::ranges::contains(thoughts->recent, ThoughtKind::JumpingFountainsGood, &Thought::kind);
    }));
}

TEST_CASE("a guest passing a free water cannon may fire it a while, one at a time")
{
    Sandbox park;
    park.path({ 0, 0 }, { 1, 0 });
    park.item(PathItemKind::WaterCannon, { 0, 0 });
    for (i32 i = 0; i < 8; ++i)
        park.guest({ 1, 0 });
    auto& r = park.world().registry;
    usize most = 0;
    entt::entity firing = entt::null;
    for (i32 t = 0; t < 3000; ++t)
    {
        park.run(1);
        usize now = 0;
        for (const auto [g, linger] : r.view<const Linger>().each())
            if (linger.at == PathItemKind::WaterCannon)
            {
                CHECK(r.valid(linger.bench)); // They fire that cannon, from where it has them stand
                ++now;
                firing = g;
            }
        most = std::max(most, now);
    }
    CHECK(most == 1);
    CHECK(firing != entt::null);
}

TEST_CASE("a water cannon's firer sprays another guest in reach, who gets wet")
{
    Sandbox park;
    park.path({ 0, 0 }, { 1, 0 });
    const auto cannon = park.item(PathItemKind::WaterCannon, { 0, 0 });
    const auto firer = park.guest({ 0, 0 });
    const auto passer = park.guest({ 1, 0 });
    auto& r = park.world().registry;
    const glm::vec3 way = r.get<Pose>(passer).position - r.get<Pose>(firer).position;
    r.get<PathItem>(cannon).heading = std::atan2(way.x, way.z);
    r.emplace_or_replace<Linger>(firer, Linger { .at = PathItemKind::WaterCannon, .left = units::Seconds { 20 }, .bench = cannon });
    park.run_seconds(3);
    REQUIRE(r.all_of<Linger>(firer));
    CHECK(r.get<Linger>(firer).target == passer);
    CHECK(r.get<Mood>(passer).wet.value > 0.2f);
    CHECK(r.get<Mood>(firer).wet.value == 0);
}

TEST_CASE("a water cannon's firer sprays riders where their train or boat passes, not where they boarded")
{
    for (const bool boat : { false, true })
        for (const bool passing : { false, true })
        {
            Sandbox park;
            park.path({ 0, 0 }, { 1, 0 });
            const auto cannon = park.item(PathItemKind::WaterCannon, { 0, 0 });
            const auto firer = park.guest({ 0, 0 });
            const auto rider = park.guest({ 1, 0 });
            auto& r = park.world().registry;
            const glm::vec3 boarded = r.get<Pose>(rider).position;
            const glm::vec3 way = boarded - r.get<Pose>(firer).position;
            r.get<PathItem>(cannon).heading = std::atan2(way.x, way.z);
            // The car is in front of the cannon, or far off along the same line.
            const glm::vec3 car = r.get<Pose>(firer).position + way * (passing ? 1.0f : 50.0f);
            const entt::entity ride = r.create();
            if (boat)
            {
                r.emplace<Attraction>(ride);
                r.emplace<CycleRide>(ride, CycleRide { .capacity = 2, .run = units::Seconds { 60 }, .phase = RidePhase::Running, .riders = { rider } });
                r.emplace<Boats>(ride, Boats { .boats = { Boat { .at = { car.x, car.z }, .state = Sailing::Out } } });
            }
            else
            {
                Coaster train { .distance = { 0, 20 }, .height = { car.y, car.y }, .points = { car, car } };
                train.at = 5;
                r.emplace<Trains>(ride, Trains { .trains = { train }, .riders = { { rider } } });
            }
            r.get<Errand>(rider) = { .kind = ErrandKind::Riding, .target = ride };
            r.emplace_or_replace<Linger>(firer, Linger { .at = PathItemKind::WaterCannon, .left = units::Seconds { 20 }, .bench = cannon });
            park.run_seconds(3);
            CAPTURE(boat);
            CAPTURE(passing);
            REQUIRE(r.all_of<Linger>(firer));
            CHECK((r.get<Linger>(firer).target == rider) == passing);
            CHECK((r.get<Mood>(rider).wet.value > 0) == passing);
        }
}

TEST_CASE("a water cannon's firer sprays a rider where their own car is, and one hit drenches them")
{
    Sandbox park;
    park.path({ 0, 0 }, { 1, 0 });
    const auto cannon = park.item(PathItemKind::WaterCannon, { 0, 0 });
    const auto firer = park.guest({ 0, 0 });
    const auto front = park.guest({ 1, 0 });
    const auto rider = park.guest({ 1, 0 });
    auto& r = park.world().registry;
    const glm::vec3 from = r.get<Pose>(firer).position;
    const glm::vec3 way = glm::normalize(r.get<Pose>(rider).position - from);
    r.get<PathItem>(cannon).heading = std::atan2(way.x, way.z);
    // Two cars of one seat each going straight away from the cannon: the back one within its reach, the front one past it.
    const f32 reach = kTuning.surroundings.cannon_reach.value;
    Coaster train { .distance = { 0, 4 * reach }, .height = { from.y, from.y }, .points = { from, from + way * 4.0f * reach }, .train_length = reach, .cars = 2 };
    train.at = 1.5f * reach;
    const entt::entity ride = r.create();
    r.emplace<Trains>(ride, Trains { .trains = { train }, .riders = { { front, rider } } });
    for (const entt::entity t : { front, rider })
        r.get<Errand>(t) = { .kind = ErrandKind::Riding, .target = ride };
    r.emplace_or_replace<Linger>(firer, Linger { .at = PathItemKind::WaterCannon, .left = units::Seconds { 20 }, .bench = cannon });
    park.run(2);
    REQUIRE(r.all_of<Linger>(firer));
    CHECK(r.get<Linger>(firer).target == rider);
    CHECK(r.get<Mood>(rider).wet.value == doctest::Approx(1));
    CHECK(r.get<Mood>(front).wet.value == 0);
}

TEST_CASE("a water cannon's firer keeps on whom they spray a while before swinging on to another")
{
    bool swung = false;
    for (u64 seed = 1; seed <= 20; ++seed)
    {
        Sandbox park(rct3::random::Seed { seed });
        park.path({ 0, 0 }, { 1, 0 });
        const auto cannon = park.item(PathItemKind::WaterCannon, { 0, 0 });
        const auto firer = park.guest({ 0, 0 });
        const auto one = park.guest({ 1, 0 });
        park.guest({ 1, 0 });
        auto& r = park.world().registry;
        const glm::vec3 way = r.get<Pose>(one).position - r.get<Pose>(firer).position;
        r.get<PathItem>(cannon).heading = std::atan2(way.x, way.z);
        r.emplace_or_replace<Linger>(firer, Linger { .at = PathItemKind::WaterCannon, .left = units::Seconds { 30 }, .bench = cannon });
        park.run(1);
        const entt::entity first = r.get<Linger>(firer).target;
        REQUIRE(first != entt::entity { entt::null });
        // Neither walks off: both stand in reach the whole time.
        const auto held = static_cast<u32>((kTuning.surroundings.cannon_hold.value - 0.1f) / kTickSeconds);
        for (u32 t = 0; t < held; ++t)
        {
            park.run(1);
            CHECK(r.get<Linger>(firer).target == first);
        }
        park.run_seconds(10);
        swung = swung || (r.all_of<Linger>(firer) && r.get<Linger>(firer).target != first);
    }
    CHECK(swung);
}

TEST_CASE("a water cannon's firer sprays no one behind it, but aims about in front")
{
    Sandbox park;
    park.path({ 0, 0 }, { 1, 0 });
    const auto cannon = park.item(PathItemKind::WaterCannon, { 0, 0 });
    const auto firer = park.guest({ 0, 0 });
    const auto passer = park.guest({ 1, 0 });
    auto& r = park.world().registry;
    const glm::vec3 way = r.get<Pose>(passer).position - r.get<Pose>(firer).position;
    r.get<PathItem>(cannon).heading = std::atan2(-way.x, -way.z);
    r.emplace_or_replace<Linger>(firer, Linger { .at = PathItemKind::WaterCannon, .left = units::Seconds { 20 }, .bench = cannon });
    park.run_seconds(3);
    REQUIRE(r.all_of<Linger>(firer));
    CHECK(r.get<Linger>(firer).target == entt::entity { entt::null });
    CHECK(r.get<Mood>(passer).wet.value == 0);
}

TEST_CASE("a water cannon turns only so far to either side of where it points at rest")
{
    CHECK(cannon_turn(0, { 0, 1 }, 1).value() == doctest::Approx(0));
    CHECK(cannon_turn(0, { 1, 1 }, 1).value() == doctest::Approx(glm::pi<f32>() / 4));
    CHECK(cannon_turn(0, { -1, 1 }, 1).value() == doctest::Approx(-glm::pi<f32>() / 4));
    CHECK_FALSE(cannon_turn(0, { 1, 0 }, 1).has_value());
    CHECK_FALSE(cannon_turn(0, { 0, -1 }, 1).has_value());
    // Across the half turn: pointing nearly backwards round the circle, a little turn reaches it.
    CHECK(cannon_turn(3, { std::sin(-3.0f), std::cos(-3.0f) }, 1).value() == doctest::Approx(2 * glm::pi<f32>() - 6));
}

TEST_CASE("a party stops together at a view and likes it with scenery round it, or folds its arms at a bare one")
{
    for (const bool planted : { true, false })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 1, 0 });
        park.item(PathItemKind::PhotoSpot, { 0, 0 });
        std::vector<rct3::save::model::PlacedObject> trees;
        for (i32 i = 0; i < 30; ++i)
            trees.push_back({ .id = static_cast<u64>(i + 1), .col = i % 2, .row = 1 });
        import_scenery(&park.world(), trees, [&](const rct3::save::model::PlacedObject&) { return planted ? 1.0f : 0.0f; });
        const auto leader = park.guest({ 1, 0 });
        const auto friend_ = park.guest({ 1, 0 });
        const auto members = std::vector<entt::entity> { leader, friend_ };
        park.party(&members);
        auto& r = park.world().registry;
        REQUIRE(park.run_until([&] { return r.all_of<Linger>(leader); }, 120));
        for (const auto g : { leader, friend_ })
        {
            CHECK(r.all_of<Linger>(g));
            const auto* thoughts = r.try_get<Thoughts>(g);
            CHECK((thoughts != nullptr && std::ranges::contains(thoughts->recent, ThoughtKind::PhotoSpotGood, &Thought::kind)) == planted);
            CHECK((r.all_of<Gesture>(g) && r.get<Gesture>(g).kind == GestureKind::Disapproval) == !planted);
        }
    }
}

TEST_CASE("every guest at a passport post they have no stamp from has it stamped there, once, and is cheered")
{
    Sandbox park;
    park.path({ 0, 0 }, { 1, 0 });
    const auto post = park.item(PathItemKind::PassportPost, { 0, 0 });
    auto& r = park.world().registry;
    r.get<PathItem>(post).object = 7;
    r.emplace<StampColour>(post, 5);
    const auto g = park.guest({ 1, 0 }, { .happiness = 0.3f });
    const auto vip = park.guest({ 1, 0 });
    r.emplace<Vip>(vip);
    CHECK(park.run_until([&] { return r.all_of<Passport>(g); }, 240));
    const auto& stamps = r.get<Passport>(g).stamps;
    REQUIRE(stamps.size() == 1);
    CHECK(stamps[0].post == 7);
    CHECK(stamps[0].colour == 5);
    // Less for any wish for more rides on this park with none.
    const auto* thoughts = r.try_get<Thoughts>(g);
    const auto wishes = thoughts != nullptr ? std::ranges::count(thoughts->recent, ThoughtKind::MoreRides, &Thought::kind) : 0;
    CHECK(r.get<Mood>(g).happiness.value + static_cast<f32>(wishes) * kTuning.surroundings.wish_gloom.value > 0.35f);
    park.run_seconds(300);
    CHECK(r.get<Passport>(g).stamps.size() == 1);
    CHECK_FALSE(r.get<Passport>(g).gift); // The park gives none
    CHECK_FALSE(r.all_of<Passport>(vip));
}

TEST_CASE("a guest stops at a passport post while it stamps their passport, their party waiting for them")
{
    Sandbox park;
    park.path({ 0, 0 }, { 3, 0 });
    const auto post = park.item(PathItemKind::PassportPost, { 1, 0 });
    auto& r = park.world().registry;
    r.get<PathItem>(post).object = 7;
    const auto g = park.guest({ 2, 0 });
    const auto mate = park.guest({ 2, 0 });
    r.emplace<Passport>(mate, Passport { .stamps = { { .post = 7 } } }); // Stamped there before
    const auto members = std::vector<entt::entity> { g, mate };
    park.party(&members);
    CHECK(park.run_until([&] { return r.all_of<Passport>(g); }, 600));
    REQUIRE(r.all_of<Linger>(g));
    CHECK(r.get<Linger>(g).at == PathItemKind::PassportPost);
    CHECK(r.get<Linger>(g).bench == post);
    const glm::vec3 stood = r.get<Pose>(g).position;
    const f32 happy = r.get<Mood>(g).happiness.value;
    park.run_seconds(kTuning.surroundings.stamping.value / 2);
    CHECK(glm::distance(r.get<Pose>(g).position, stood) < 0.01f); // Standing there
    CHECK(r.get<Mood>(g).happiness.value <= happy + 0.001f);      // Not a sight to enjoy
    CHECK(r.get<Errand>(mate).kind == ErrandKind::Waiting);
    CHECK(park.run_until([&] { return !r.all_of<Linger>(g); }, kTuning.surroundings.stamping.value));
}

TEST_CASE("with enough stamps a guest is given the park's passport gift, paid for by the park, unless it cannot pay")
{
    for (const i64 cash : { 1000, 100 })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 1, 0 });
        auto& r = park.world().registry;
        for (const i32 col : { 0, 1 })
            r.get<PathItem>(park.item(PathItemKind::PassportPost, { col, 0 })).object = static_cast<u64>(col + 1);
        r.ctx().emplace<PassportRules>(PassportRules { .stamps_for_gift = 2, .gift_cost = { 150 }, .park_cash = units::Money { cash } });
        const auto g = park.guest({ 1, 0 }, { .happiness = 0.5f });
        CHECK(park.run_until([&] { return r.all_of<Passport>(g) && r.get<Passport>(g).stamps.size() == 2; }, 600));
        const auto* supplies = r.ctx().find<Supplies>();
        const i64 paid = supplies != nullptr ? supplies->paid[std::to_underlying(park::LedgerLine::ShopStock)].value : 0;
        CHECK(r.get<Passport>(g).gift == (cash == 1000));
        // Posts with no colour of their own ink in one, opaque.
        CHECK((static_cast<u32>(r.get<Passport>(g).stamps[0].colour) >> 24U) == 255);
        CHECK(paid == (cash == 1000 ? 150 : 0));
    }
}

TEST_CASE("a guest with no map buys one where maps are sold, and looks at it on picking a ride")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    auto& r = park.world().registry;
    const auto kiosk = park.shop("Kiosk", Product::Umbrella, { 0, 0 }, 300);
    r.get<Shop>(kiosk).menu = { { .product = Product::Umbrella, .price = { 300 } }, { .product = Product::Map, .price = { 100 }, .cost = { 40 } } };
    const auto g = park.guest({ 3, 0 });
    CHECK(park.run_until([&] { return r.all_of<ParkMap>(g); }, 3600));
    CHECK(r.get<Wallet>(g).cash.value == 5000 - 100);
    CHECK(r.get<Attraction>(kiosk).customers == 1);
    CHECK(r.ctx().get<Supplies>().paid[std::to_underlying(park::LedgerLine::ShopStock)].value == 40);
    CHECK_FALSE(r.all_of<Umbrella>(g)); // Dry, so no umbrella with it

    // A ride to go to now: they stop to look at their map on the way.
    park.flat_ride("Twister", { 6, 0 }, 0, { .cycle_seconds = 10 });
    CHECK(park.run_until([&] { return r.all_of<Gesture>(g) && r.get<Gesture>(g).kind == GestureKind::LookMap; }, 600));
    park.run_seconds(600);
    CHECK(r.get<Attraction>(kiosk).customers == 1); // One map is enough
}

TEST_CASE("guests near a loudspeaker like its music now and then, about that speaker, once in a while")
{
    Sandbox park;
    park.path({ 0, 0 }, { 3, 0 });
    const auto speaker = park.item(PathItemKind::Speaker, { 0, 0 });
    const auto g = park.guest({ 3, 0 });
    auto& r = park.world().registry;
    const auto liked = [&] {
        const auto* thoughts = r.try_get<Thoughts>(g);
        return thoughts == nullptr ? 0 : std::ranges::count_if(thoughts->recent, [&](const Thought& t) { return t.kind == ThoughtKind::NiceMusic && t.about == speaker; });
    };
    REQUIRE(park.run_until([&] { return liked() > 0; }, 600));
    park.run_seconds(kTuning.thoughts.rethink.value / 2);
    CHECK(liked() == 1);
}
