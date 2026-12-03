// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/souvenirs.hpp"

#include "core/types.hpp"
#include "parkfile/park_file.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/import_park.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/stalls.hpp"

#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::simulation;

TEST_CASE("a stall's item that is kept, neither eaten nor drunk nor a map, and has a worth, is a souvenir")
{
    SimWorld world;
    world.paths.add({ 0, 0, 0 });
    const rct3::park::CarriedKinds kinds { .items = { { .symbol = "Cap:cid", .worth = { 500, 500, 500 } } } };
    save::model::RideModel rides;
    save::model::Stall& s = rides.stalls.emplace_back();
    s.base.symbol = "Odd:sta";
    s.base.spot = save::model::PlacementSpot { .col = 0, .row = 1 };
    s.items.push_back({ .kind_symbol = "Cap:cid", .price = { 400 }, .name = "%ME%" });
    REQUIRE(import_stalls(world, rides, kinds) == 1);
    for (const auto [_, shop] : world.registry.view<const Shop>().each())
    {
        CHECK(shop.product == Product::Souvenir);
        REQUIRE(shop.menu.size() == 1);
        CHECK(shop.menu[0].price.value == 400);
    }
}

TEST_CASE("a guest with cash to spare buys a souvenir they think worth its price, and keeps it")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto stall = park.shop("Hats", Product::Souvenir, { 4, 0 }, 400);
    auto& r = park.world().registry;
    const auto g = park.guest({ 0, 0 }, { .cash = { 2000 } });
    r.get<Errand>(g) = { ErrandKind::Heading, stall, 0 };
    REQUIRE(park.run_until([&] { return r.get<Attraction>(stall).customers == 1; }, 60));
    CHECK(r.get<Souvenirs>(g).bought == 1);
    CHECK(r.get<Wallet>(g).cash.value == 1600);
    CHECK(r.get<Wallet>(g).spent_souvenirs.value == 400);
    CHECK(r.get<Attraction>(stall).income.value == 400);

    SUBCASE("but not one dearer than a souvenir is worth to them")
    {
        r.get<Attraction>(stall).price = units::Money { kSouvenirWorth.value + 100 };
        const auto h = park.guest({ 0, 0 }, { .cash = { 5000 } });
        r.get<Errand>(h) = { ErrandKind::Heading, stall, 0 };
        park.run(30);
        CHECK(r.get<Attraction>(stall).customers == 1);
        CHECK_FALSE(r.all_of<Souvenirs>(h));
    }
}

TEST_CASE("the more souvenirs a guest has, the less often they want another, and never short of cash")
{
    random::RandomState dice = random::seeded(random::Seed { 7 });
    usize none = 0, two = 0;
    for (i32 i = 0; i < 3000; ++i)
    {
        none += wants_souvenir(dice, units::Chance { 0.3 }, units::Money { 5000 }, 0) ? 1 : 0;
        two += wants_souvenir(dice, units::Chance { 0.3 }, units::Money { 5000 }, 2) ? 1 : 0;
    }
    CHECK(none > 2 * two);
    CHECK(two > 0);
    CHECK_FALSE(wants_souvenir(dice, units::Chance { 1 }, units::Money { 0 }, 0));
}

TEST_CASE("the souvenirs a guest bought are read back from the park file")
{
    SimWorld world;
    const auto g = world.registry.create();
    world.registry.emplace<Souvenirs>(g, Souvenirs { .bought = 3 });
    const auto read = parkfile::read_park_file(parkfile::write_park_file(world));
    REQUIRE_MESSAGE(read, read.error());
    CHECK(read->registry.get<Souvenirs>(g).bought == 3);
}
