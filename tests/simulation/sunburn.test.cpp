// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "park/carried_goods.hpp"
#include "random/generator.hpp"
#include "save/model/rides.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/import_park.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/stalls.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"

#include <algorithm>
#include <cstdint>
#include <doctest/doctest.h>
#include <ranges>
#include <vector>

using namespace rct3;
using namespace rct3::simulation;

TEST_CASE("the warm sun burns guests out in it, not those in the shade or on a cool day, and the burn eases out of it")
{
    Sandbox park;
    park.path({ 0, 0 }, { 0, 0 }).path({ 4, 0 }, { 4, 0 });
    auto& paths = park.world().paths;
    paths.cover(*paths.find({ 4, 0, 0 }), Cover::Shade);
    auto& r = park.world().registry;
    r.ctx().emplace<Weather>(Weather { .sunny = true, .temperature = units::Degrees { 27 } });
    const auto out = park.guest({ 0, 0 });
    const auto shaded = park.guest({ 4, 0 });
    park.run_seconds(600);
    // Seven degrees past where burning starts: about 0.4 in ten minutes.
    CHECK(r.get<Mood>(out).sunburn.value == doctest::Approx(0.42f).epsilon(0.05));
    CHECK(r.get<Mood>(shaded).sunburn.value == 0);
    // A cool day, sun or not, and it eases off.
    const f32 burnt = r.get<Mood>(out).sunburn.value;
    r.ctx().get<Weather>().temperature = units::Degrees { 18 };
    park.run_seconds(600);
    CHECK(r.get<Mood>(out).sunburn.value < burnt);
    CHECK(r.get<Mood>(out).sunburn.value > 0);
}

TEST_CASE("sun cream slows burning by its protection factor")
{
    Sandbox park;
    park.path({ 0, 0 }, { 0, 0 });
    auto& r = park.world().registry;
    r.ctx().emplace<Weather>(Weather { .sunny = true, .temperature = units::Degrees { 30 } });
    const auto bare = park.guest({ 0, 0 });
    const auto creamed = park.guest({ 0, 0 });
    r.emplace<SunCream>(creamed, SunCream { 15 });
    park.run_seconds(300);
    CHECK(r.get<Mood>(creamed).sunburn.value == doctest::Approx(r.get<Mood>(bare).sunburn.value / 15).epsilon(0.01));
}

TEST_CASE("a guest burning in the sun buys sun cream, one already wearing some does not, and one burning says they need shade")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto stall = park.shop("Sun Cream", Product::SunCream, { 4, 0 }, 240);
    auto& r = park.world().registry;
    r.get<Shop>(stall).menu = { Ware { .product = Product::SunCream, .price = { 240 }, .worth = { units::Money { 280 }, units::Money { 280 }, units::Money { 280 } }, .spf = 50 } };
    r.ctx().emplace<Weather>(Weather { .sunny = true, .temperature = units::Degrees { 28 } });
    const auto g = park.guest({ 0, 0 }, { .cash = { 1000 } });
    r.get<Mood>(g).sunburn.value = 0.7f;
    REQUIRE(park.run_until([&] { return r.all_of<SunCream>(g); }, 60));
    CHECK(r.get<SunCream>(g).spf == 50);
    CHECK(r.get<Wallet>(g).cash.value == 760);
    CHECK(r.get<Attraction>(stall).customers == 1);
    const auto* thoughts = r.try_get<Thoughts>(g);
    REQUIRE(thoughts != nullptr);
    CHECK(std::ranges::any_of(thoughts->recent, [](const Thought& t) { return t.kind == ThoughtKind::Hot && t.variant == 4; }));
    // Wearing it, they want no more.
    park.run_seconds(120);
    CHECK(r.get<Attraction>(stall).customers == 1);
}

TEST_CASE("a stall's sun cream is told by its kind, and protects by the factor the kind holds")
{
    SimWorld world;
    world.paths.add({ 0, 0, 0 });
    const rct3::park::CarriedKinds kinds { .items = { { .symbol = "Lotion15:cid", .effects = { 0, 0, 15 }, .worth = { 240, 240, 240 }, .sun_cream = true } } };
    save::model::RideModel rides;
    save::model::Stall& s = rides.stalls.emplace_back();
    s.base.symbol = "LotionStall:sta";
    s.base.spot = save::model::PlacementSpot { .col = 0, .row = 1 };
    s.items.push_back({ .kind_symbol = "Lotion15:cid", .price = { 200 }, .name = "%ME%" });
    REQUIRE(import_stalls(&world, &rides, &kinds) == 1);
    const auto view = world.registry.view<const Shop>();
    const Shop& shop = view.get<const Shop>(view.front());
    CHECK(shop.product == Product::SunCream);
    REQUIRE(shop.menu.size() == 1);
    CHECK(shop.menu[0].spf == 15);
}

TEST_CASE("guests come in with a little sunburn already, more on a warmer day")
{
    for (const f32 degrees : { 15.0f, 30.0f })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 0, 0 });
        auto& r = park.world().registry;
        r.ctx().emplace<Weather>(Weather { .temperature = units::Degrees { degrees } });
        random::RandomState dice = random::seeded(random::Seed { 7 });
        const std::vector<Newcomer> who(40, Newcomer { AgeGroup::Adult, false });
        const auto guests = admit_guests(&park.world(), &dice, *park.world().paths.find({ 0, 0, 0 }), who, &kTuning.parties.middle);
        const auto burns = guests | std::views::transform([&](entt::entity g) { return r.get<Mood>(g).sunburn.value; }) | std::ranges::to<std::vector>();
        CHECK(std::ranges::max(burns) <= degrees / 150);
        CHECK(std::ranges::max(burns) > degrees / 150 * 0.8f);
        CHECK(std::ranges::min(burns) >= 0);
    }
}
