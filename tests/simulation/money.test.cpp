// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/stalls.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"

#include <algorithm>
#include <cstdint>
#include <doctest/doctest.h>
#include <utility>

using namespace rct3::simulation;
namespace units = rct3::units;
using rct3::simulation::park::LedgerLine;

TEST_CASE("a ride ticket, a food or drink sale and the stock it took each land on their own ledger line")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    const auto stand = park.shop("Drinks", Product::Drink, { 0, 0 }, 150);
    park.world().registry.get<Shop>(stand).menu = { { .product = Product::Drink, .price = { 150 }, .symbol = "Cola", .cost = { 40 } } };
    const auto ride = park.flat_ride("Spinner", { 6, 0 }, 200, { .capacity = 2, .cycle_seconds = 5 });
    auto& r = park.world().registry;
    park.guest({ 3, 0 }, { .thirst = 0.9f });
    const auto rider = park.guest({ 6, 0 });
    r.get<Errand>(rider) = { ErrandKind::Heading, ride, 0 };
    CHECK(park.run_until([&] { return r.get<Attraction>(stand).customers >= 1 && r.get<Attraction>(ride).customers >= 1; }, 60));
    const auto* receipts = r.ctx().find<Receipts>();
    REQUIRE(receipts != nullptr);
    const auto on = [](const auto& lines, LedgerLine line) { return lines.paid[std::to_underlying(line)].value; };
    CHECK(on(*receipts, LedgerLine::FoodDrinkSales) == r.get<Attraction>(stand).income.value);
    CHECK(on(*receipts, LedgerLine::RideTickets) == r.get<Attraction>(ride).income.value);
    CHECK(std::ranges::fold_left(receipts->paid, i64 { 0 }, [](i64 sum, units::Money m) { return sum + m.value; }) == r.get<Attraction>(stand).income.value + r.get<Attraction>(ride).income.value);
    const auto* supplies = r.ctx().find<Supplies>();
    REQUIRE(supplies != nullptr);
    CHECK(on(*supplies, LedgerLine::FoodDrinkStock) == 40 * r.get<Attraction>(stand).customers);
    CHECK(std::ranges::fold_left(supplies->paid, i64 { 0 }, [](i64 sum, units::Money m) { return sum + m.value; }) == on(*supplies, LedgerLine::FoodDrinkStock));
}

TEST_CASE("guests bring cash and bank around the park's averages, or the tuning's where it sets none")
{
    for (const bool averages : { true, false })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 1, 0 });
        auto& r = park.world().registry;
        if (averages)
            r.ctx().emplace<Draw>(Draw { .guest_cash = { 10000 }, .guest_bank = { 30000 } });
        const units::Money cash = averages ? units::Money { 10000 } : kTuning.arrivals.cash;
        const units::Money bank = averages ? units::Money { 30000 } : kTuning.arrivals.bank;
        rct3::random::RandomState dice = rct3::random::seeded({ 7 });
        f64 sum = 0;
        usize count = 0;
        for (i32 i = 0; i < 100; ++i)
            for (const entt::entity g : admit_party(&park.world(), &dice, NodeId { 0 }))
            {
                const Wallet& w = r.get<Wallet>(g);
                const f64 spread = kTuning.arrivals.cash_spread.value;
                CHECK(std::abs(static_cast<f64>(w.cash.value - cash.value)) <= static_cast<f64>(cash.value) * spread + 1);
                CHECK(std::abs(static_cast<f64>(w.bank.value - bank.value)) <= static_cast<f64>(bank.value) * spread + 1);
                sum += static_cast<f64>(w.cash.value);
                ++count;
            }
        CHECK(sum / static_cast<f64>(count) == doctest::Approx(static_cast<f64>(cash.value)).epsilon(0.05));
    }
}

TEST_CASE("a cash machine gives a guest no more than their bank has left, and nothing once it is empty")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    const auto machine = park.shop("Cash", Product::CashMachine, { 6, 0 }, 0);
    const auto g = park.guest({ 0, 0 }, { .cash = { 100 }, .bank = { 2000 } });
    auto& r = park.world().registry;
    CHECK(park.run_until([&] { return r.get<Wallet>(g).cash.value > 100; }, 60));
    const Wallet& w = r.get<Wallet>(g);
    CHECK(w.cash.value == 2100);
    CHECK(w.bank.value == 0);
    CHECK(w.withdrawn.value == 2000);
    // Spent down again, they have nothing more to draw.
    r.get<Wallet>(g).cash.value = 100;
    park.run_seconds(120);
    CHECK(r.get<Attraction>(machine).customers == 1);
    CHECK(r.get<Wallet>(g).cash.value == 100);
}

TEST_CASE("guests pay the entrance fee at the gate, and a party that cannot is turned away")
{
    for (const i64 fee : { 1000, 100000 })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 3, 0 });
        auto& r = park.world().registry;
        r.emplace<ParkGate>(r.create(), *park.world().paths.nearest({ 0, 0, 0 }));
        r.ctx().emplace<Draw>(Draw { .entrance_fee = { fee } });
        const auto turned_away = [&] { return r.ctx().contains<Turnstile>() ? r.ctx().get<Turnstile>().turned_away : 0; };
        CHECK(park.run_until([&] { return !r.view<Visitor>().empty() || turned_away() > 0; }, 20000));
        const auto* receipts = r.ctx().find<Receipts>();
        if (fee == 1000)
        {
            REQUIRE_FALSE(r.view<Visitor>().empty());
            i64 entry = 0;
            for (const auto [g, wallet] : r.view<const Wallet>().each())
            {
                CHECK(wallet.spent.value == wallet.spent_entry.value);
                entry += wallet.spent_entry.value;
            }
            REQUIRE(receipts != nullptr);
            const i64 gate = receipts->paid[std::to_underlying(LedgerLine::ParkEntranceTickets)].value;
            CHECK(gate == fee * static_cast<i64>(r.view<Visitor>().size()));
            CHECK(entry == gate);
        }
        else
        {
            CHECK(r.view<Visitor>().empty());
            CHECK(turned_away() == 1);
            CHECK(receipts == nullptr);
        }
    }
}

TEST_CASE("a guest short of a ride's price is helped out by their party")
{
    Sandbox park;
    park.path({ 0, 0 }, { 8, 0 });
    const auto ride = park.flat_ride("Spinner", { 8, 0 }, 300, { .capacity = 8, .cycle_seconds = 5, .excitement = 0.6f });
    const auto child = park.guest({ 0, 0 }, { .cash = { 100 } });
    const auto parent = park.guest({ 0, 0 }, { .cash = { 1000 } });
    const auto vector_2 = std::vector<entt::entity> { child, parent };
    park.party(&vector_2);
    auto& r = park.world().registry;
    r.get<Errand>(child) = { ErrandKind::Heading, ride, 0 };
    CHECK(park.run_until([&] { return r.get<Attraction>(ride).customers >= 1; }, 60));
    CHECK(r.get<Wallet>(child).cash.value == 0);
    CHECK(r.get<Wallet>(parent).spent_rides.value >= 200); // Their share, and their own fare if they came along
    CHECK(r.get<Wallet>(parent).cash.value == 1000 - r.get<Wallet>(parent).spent_rides.value);
}

TEST_CASE("at a stall each member of a party pays for their own, and one short of the price goes without")
{
    Sandbox park;
    park.path({ 0, 0 }, { 8, 0 });
    const auto stand = park.shop("Drinks", Product::Drink, { 8, 0 }, 300);
    const auto parent = park.guest({ 0, 0 }, { .cash = { 1000 } });
    const auto child = park.guest({ 0, 0 }, { .thirst = 0.9f, .cash = { 100 } });
    const auto teen = park.guest({ 0, 0 }, { .thirst = 0.9f, .cash = { 350 } });
    const auto vector_2 = std::vector<entt::entity> { parent, child, teen };
    park.party(&vector_2);
    auto& r = park.world().registry;
    CHECK(park.run_until([&] { return r.get<Attraction>(stand).customers >= 1; }, 60));
    park.run(1);
    CHECK(r.get<Attraction>(stand).customers == 1); // Only the teen
    CHECK(r.get<Wallet>(parent).cash.value == 1000);
    CHECK(r.get<Wallet>(teen).cash.value == 50);
    CHECK(r.get<Wallet>(child).cash.value == 100);
    CHECK(r.get<Needs>(child).thirst.value > 0.8f);
}
