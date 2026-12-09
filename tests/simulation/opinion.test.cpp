// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/opinion.hpp"

#include "core/types.hpp"
#include "parkfile/park_file.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/sandbox.hpp"

#include <doctest/doctest.h>

using namespace rct3::simulation;

TEST_CASE("popularity rises with each guest who takes an attraction and falls with each turned away, in whole percents")
{
    Opinion o { .popularity = 50 };
    took(&o);
    CHECK(o.popularity == 52);
    for (i32 i = 0; i < 300; ++i)
        took(&o);
    // Rounded down, a step from 76 no longer reaches 77.
    CHECK(o.popularity == 76);
    turned_away(&o);
    CHECK(o.popularity == 72);
    for (i32 i = 0; i < 300; ++i)
        turned_away(&o);
    CHECK(o.popularity == 0);
}

TEST_CASE("satisfaction follows the latest riders' liking, twice their points held to 0..100, in whole percents")
{
    Opinion o { .satisfaction = 60 };
    rode(&o, 20); // Liked at 40
    CHECK(o.satisfaction == 59);
    rode(&o, 125); // As much as a ride can be liked: 100
    CHECK(o.satisfaction == 61);
    for (i32 i = 0; i < 300; ++i)
        rode(&o, 125);
    CHECK(o.satisfaction == 81);
    for (i32 i = 0; i < 300; ++i)
        rode(&o, -60); // Nothing at all
    CHECK(o.satisfaction == 0);
}

TEST_CASE("each use of a toilet, first aid or cash machine satisfies fully, and a sale does not")
{
    Opinion o { .satisfaction = 60 };
    used(&o);
    CHECK(o.satisfaction == 62);
    took(&o);
    CHECK(o.satisfaction == 62);

    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    const auto toilet = park.shop("Toilet", Product::Toilet, { 6, 0 }, 20);
    auto& r = park.world().registry;
    r.emplace<Opinion>(toilet, Opinion { .popularity = 10, .satisfaction = 10 });
    park.guest({ 0, 0 }, { .bladder = 0.9f });
    CHECK(park.run_until([&] { return r.get<Attraction>(toilet).customers == 1; }, 60));
    CHECK(r.get<Opinion>(toilet).popularity == 13);
    CHECK(r.get<Opinion>(toilet).satisfaction == 14);
}

TEST_CASE("a stall grows more popular with each sale, and a ride as guests pay and get off it pleased")
{
    Sandbox park;
    park.path({ 0, 0 }, { 9, 0 });
    const auto stand = park.shop("Drinks", Product::Drink, { 9, 0 }, 150);
    const auto ride = park.flat_ride("Spinner", { 0, 0 }, 200, { .capacity = 2, .cycle_seconds = 20, .excitement = 0.6f });
    auto& r = park.world().registry;
    r.emplace<Opinion>(stand, Opinion { .popularity = 10 });
    r.emplace<Opinion>(ride, Opinion { .popularity = 10 });
    park.guest({ 0, 0 }, { .thirst = 0.9f, .cash = { 1000 } });
    CHECK(park.run_until([&] { return r.get<Attraction>(stand).customers == 1; }, 120));
    CHECK(r.get<Opinion>(stand).popularity > 10);

    const auto rider = park.guest({ 0, 0 }, { .happiness = 0.4f, .cash = { 1000 } });
    r.get<Errand>(rider) = { ErrandKind::Heading, ride, 0 };
    CHECK(park.run_until([&] { return r.get<Wallet>(rider).cash.value < 1000 && r.get<Errand>(rider).kind != ErrandKind::Riding; }, 60));
    CHECK(r.get<Opinion>(ride).popularity > 10);
    CHECK(r.get<Opinion>(ride).satisfaction > 0);
}

TEST_CASE("a ride turning away a guest who cannot pay grows less popular")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Spinner", { 4, 0 }, 500, { .capacity = 2, .cycle_seconds = 20 });
    auto& r = park.world().registry;
    r.emplace<Opinion>(ride, Opinion { .popularity = 50 });
    const auto g = park.guest({ 4, 0 }, { .cash = { 100 } });
    r.get<Errand>(g) = { ErrandKind::Heading, ride, 0 };
    park.run(20);
    CHECK(r.get<Attraction>(ride).customers == 0);
    CHECK(r.get<Opinion>(ride).popularity < 50);
}

TEST_CASE("an attraction's popularity and satisfaction are read back from the park file")
{
    SimWorld world;
    const auto ride = world.registry.create();
    world.registry.emplace<Opinion>(ride, Opinion { .popularity = 73.5f, .satisfaction = 41.25f });
    const auto read = rct3::parkfile::read_park_file(rct3::parkfile::write_park_file(&world));
    REQUIRE_MESSAGE(read, read.error());
    CHECK(read->registry.get<Opinion>(ride).popularity == 73.5f);
    CHECK(read->registry.get<Opinion>(ride).satisfaction == 41.25f);
}
