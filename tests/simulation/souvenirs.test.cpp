// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/souvenirs.hpp"

#include "core/types.hpp"
#include "parkfile/park_file.hpp"
#include "simulation/components.hpp"
#include "simulation/enjoyment.hpp"
#include "simulation/guests.hpp"
#include "simulation/import_park.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/stalls.hpp"

#include <doctest/doctest.h>
#include <vector>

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
    REQUIRE(import_stalls(&world, &rides, &kinds) == 1);
    for (const auto [_, shop] : world.registry.view<const Shop>().each())
    {
        CHECK(shop.product == Product::Souvenir);
        REQUIRE(shop.menu.size() == 1);
        CHECK(shop.menu[0].price.value == 400);
    }
}

TEST_CASE("a guest who came for a souvenir buys one; their party now and then buy one too, if worth its price")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto stall = park.shop("Hats", Product::Souvenir, { 4, 0 }, 400);
    auto& r = park.world().registry;
    // Parties of six led to the stall, happy and with a few rides behind them, so keen enough that some buy.
    const auto send = [&](i64 cash) {
        std::vector<entt::entity> guests;
        for (i32 p = 0; p < 2; ++p)
        {
            std::vector<entt::entity> members;
            for (i32 i = 0; i < 6; ++i)
            {
                const auto g = park.guest({ 0, 0 }, { .happiness = 0.9f, .cash = { cash } });
                r.emplace<Ridden>(g, Ridden { .rides = { r.create(), r.create(), r.create() } });
                members.push_back(g);
            }
            park.party(&members);
            r.get<Errand>(members.front()) = { ErrandKind::Heading, stall, 0 };
            guests.insert(guests.end(), members.begin(), members.end());
        }
        return guests;
    };
    const auto guests = send(2000);
    park.run(60);
    const auto customers = r.get<Attraction>(stall).customers;
    CHECK(customers > 2);
    CHECK(customers < 12);
    for (const auto g : guests)
    {
        const bool bought = r.all_of<Souvenirs>(g);
        CHECK(r.get<Wallet>(g).cash.value == (bought ? 1600 : 2000));
        CHECK(r.get<Wallet>(g).spent_souvenirs.value == (bought ? 400 : 0));
    }
    CHECK(r.all_of<Souvenirs>(guests.front()));
    CHECK(r.get<Attraction>(stall).income.value == 400 * customers);

    SUBCASE("but none dearer than a souvenir is worth to them")
    {
        r.get<Attraction>(stall).price = units::Money { kSouvenirWorth.value + 100 };
        send(5000);
        park.run(60);
        CHECK(r.get<Attraction>(stall).customers == customers);
    }
}

TEST_CASE("a guest is keenest on a souvenir young, happy, after a few rides and with none yet")
{
    const units::Share happy { 0.9f }, glum { 0.5f };
    CHECK(souvenir_keenness(false, happy, 3, 0) == doctest::Approx(1));
    CHECK(souvenir_keenness(true, happy, 3, 0) == doctest::Approx(0.8));
    CHECK(souvenir_keenness(false, glum, 3, 0) == doctest::Approx(0.7));
    CHECK(souvenir_keenness(false, happy, 2, 0) == doctest::Approx(0.5));
    CHECK(souvenir_keenness(false, happy, 3, 1) == doctest::Approx(0.6));
    CHECK(souvenir_keenness(false, happy, 3, 2) == doctest::Approx(0.4));
    CHECK(souvenir_keenness(false, happy, 3, 3) == doctest::Approx(0.2));
    CHECK(souvenir_keenness(false, happy, 3, 4) == doctest::Approx(0.1));
    CHECK(souvenir_keenness(false, happy, 3, 200) == doctest::Approx(0.1));
    CHECK(souvenir_keenness(true, glum, 0, 1) == doctest::Approx(0.8 * 0.7 * 0.5 * 0.6));
}

TEST_CASE("at a counter a guest weighs each souvenir against buying nothing, which weighs more the more is on offer")
{
    CHECK(souvenir_chance(1, 1, 1).value == doctest::Approx(0.5));
    CHECK(souvenir_chance(0.5f, 1, 1).value == doctest::Approx(1.0 / 3));
    CHECK(souvenir_chance(1, 2, 3).value == doctest::Approx(0.5));
    CHECK(souvenir_chance(1, 1, 3).value == doctest::Approx(1.0 / 3));
    CHECK(souvenir_chance(1, 0, 2).value == 0);
}

TEST_CASE("the souvenirs a guest bought are read back from the park file")
{
    SimWorld world;
    const auto g = world.registry.create();
    world.registry.emplace<Souvenirs>(g, Souvenirs { .bought = 3 });
    const auto read = parkfile::read_park_file(parkfile::write_park_file(&world));
    REQUIRE_MESSAGE(read, read.error());
    CHECK(read->registry.get<Souvenirs>(g).bought == 3);
}
