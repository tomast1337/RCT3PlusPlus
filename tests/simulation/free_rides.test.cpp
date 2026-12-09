// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "simulation/guests.hpp"
#include "simulation/rides.hpp"
#include "simulation/sandbox.hpp"

#include <doctest/doctest.h>
#include <vector>

using namespace rct3::simulation;

TEST_CASE("in a park with free rides a ride lets everyone on without paying, even those short of its price")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Spinner", { 4, 0 }, 200, { .capacity = 2, .cycle_seconds = 20, .excitement = 0.6f });
    auto& r = park.world().registry;
    r.ctx().emplace<Draw>(Draw { .free_rides = true });
    CHECK(ride_price(&r, &r.get<Attraction>(ride)).value == 0);
    std::vector<entt::entity> guests;
    for (const i64 cash : { 1000, 50 })
    {
        const auto g = park.guest({ 4, 0 }, { .happiness = 0.4f, .cash = { cash } });
        r.get<Errand>(g) = { ErrandKind::Heading, ride, 0 };
        guests.push_back(g);
    }
    CHECK(park.run_until([&] { return r.get<Attraction>(ride).customers == 2; }, 30));
    CHECK(r.get<Wallet>(guests[0]).cash.value == 1000);
    CHECK(r.get<Wallet>(guests[1]).cash.value == 50);
    CHECK(r.get<Attraction>(ride).income.value == 0);
    // Its ticket price stays as saved.
    CHECK(r.get<Attraction>(ride).price.value == 200);
}
