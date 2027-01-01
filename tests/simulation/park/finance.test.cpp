// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/park/finance.hpp"

#include "core/types.hpp"
#include "simulation/components.hpp"
#include "simulation/day_clock.hpp"
#include "simulation/park/state.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <doctest/doctest.h>
#include <limits>

using namespace rct3;
using namespace rct3::simulation;
namespace units = rct3::units;
using namespace rct3::simulation::park;

TEST_CASE("a park whose money never runs out books nothing")
{
    ParkState park;
    save::model::Finance money;
    std::optional<i64> kept;
    CHECK(book(&park, &money, &kept, units::Money { 5000 }, LedgerLine::StaffTraining, Charge::IfAffordable));
    CHECK_FALSE(park.cash.has_value());
    CHECK(money.ledger.empty());
}

TEST_CASE("a spend the park cannot afford is refused and changes nothing")
{
    ParkState park;
    park.cash = units::Money { 4000 };
    save::model::Finance money;
    std::optional<i64> kept;
    CHECK_FALSE(book(&park, &money, &kept, units::Money { 5000 }, LedgerLine::StaffTraining, Charge::IfAffordable));
    CHECK(park.cash == units::Money { 4000 });
    CHECK(money.ledger.empty());
    CHECK(book(&park, &money, &kept, units::Money { 4000 }, LedgerLine::StaffTraining, Charge::IfAffordable));
    CHECK(park.cash == units::Money { 0 });
    CHECK(money.ledger[0].staff_training == 4000);
}

TEST_CASE("a refused spend tells the player, once in a while however often it is tried")
{
    ParkState park;
    park.cash = units::Money { 100 };
    save::model::Finance money;
    std::optional<i64> kept;
    const auto told = [&] { return std::ranges::count(park.messages.list, kCannotPayKey, &ParkMessage::text_key); };
    for (i32 i = 0; i < 10; ++i)
        CHECK_FALSE(book(&park, &money, &kept, units::Money { 300 }, LedgerLine::Landscaping, Charge::IfAffordable));
    CHECK(told() == 1);
    age(&park.messages, kCannotPayGap.value / 2);
    CHECK_FALSE(book(&park, &money, &kept, units::Money { 300 }, LedgerLine::Landscaping, Charge::IfAffordable));
    CHECK(told() == 1);
    age(&park.messages, kCannotPayGap.value);
    CHECK_FALSE(book(&park, &money, &kept, units::Money { 300 }, LedgerLine::Landscaping, Charge::IfAffordable));
    CHECK(told() == 2);
    // Forced or paid for, nothing is said.
    CHECK(book(&park, &money, &kept, units::Money { 300 }, LedgerLine::StaffWages, Charge::Always));
    age(&park.messages, kCannotPayGap.value);
    CHECK(book(&park, &money, &kept, units::Money { -50 }, LedgerLine::RideTickets, Charge::IfAffordable));
    CHECK(told() == 2);
}

TEST_CASE("a forced spend may take the cash below nought")
{
    ParkState park;
    park.cash = units::Money { 100 };
    save::model::Finance money;
    std::optional<i64> kept;
    CHECK(book(&park, &money, &kept, units::Money { 300 }, LedgerLine::StaffWages, Charge::Always));
    CHECK(park.cash == units::Money { -200 });
    CHECK(money.ledger[0].staff_wages == 300);
}

TEST_CASE("money coming in adds to the cash and books negative")
{
    ParkState park;
    park.cash = units::Money { -200 };
    save::model::Finance money;
    std::optional<i64> kept;
    CHECK(book(&park, &money, &kept, units::Money { -250 }, LedgerLine::RideTickets, Charge::IfAffordable));
    CHECK(park.cash == units::Money { 50 });
    CHECK(money.ledger[0].ride_tickets == -250);
    // A line only some parks have starts when first booked.
    CHECK(book(&park, &money, &kept, units::Money { -30 }, LedgerLine::PoolTickets, Charge::IfAffordable));
    CHECK(money.ledger[0].pool_tickets == -30);
}

TEST_CASE("the ledger books into this month's period and starts a new one as each month begins")
{
    save::model::Finance money;
    // This month so far, as the park file left it, and the month before.
    money.ledger = { { .staff_wages = 700, .pool_tickets = -50 }, { .staff_wages = 900 } };
    std::optional<i64> kept;
    const save::model::CalendarDate calendar_date { .year = 1, .month = 3 };
    ledger_month(&money, &kept, &calendar_date).staff_wages += 100;
    CHECK(money.ledger[0].staff_wages == 800);
    CHECK(money.ledger.size() == 2);
    // The next month: the older ones move back a place.
    const save::model::CalendarDate fifth_month { .year = 1, .month = 4 };
    ledger_month(&money, &kept, &fifth_month).staff_training += 5000;
    CHECK(money.ledger[0].staff_wages == 0);
    CHECK(money.ledger[0].staff_training == 5000);
    CHECK(money.ledger[0].pool_tickets == 0); // A counter the park has stays shown
    CHECK_FALSE(money.ledger[0].billboards.has_value());
    CHECK(money.ledger[1].staff_wages == 800);
    CHECK(money.ledger[2].staff_wages == 900);
    CHECK(money.ledger.size() == 3);
    // Across the year's end, each month passed a period of its own, more than a park file keeps.
    const save::model::CalendarDate third_year { .year = 2, .month = 0 };
    ledger_month(&money, &kept, &third_year).staff_wages += 1;
    CHECK(money.ledger[4].staff_training == 5000);
    CHECK(money.ledger.size() == 7);
    CHECK(money.ledger.size() > save::model::kLedgerPeriods);
    // Months passed in one go keep only as many as the ledger holds.
    const save::model::CalendarDate far_year { .year = 90, .month = 0 };
    (void)ledger_month(&money, &kept, &far_year);
    CHECK(money.ledger.size() == save::model::kKeptMonths);
    CHECK(std::ranges::all_of(money.ledger, [](const save::model::LedgerPeriod& p) { return p.staff_wages == 0; }));
}

TEST_CASE("an animal bought books on the purchase line, for the park and for its species")
{
    ParkState park;
    park.cash = units::Money { 100'000 };
    save::model::Finance money;
    money.ledger = { { .animal_spending = save::model::AnimalSpending { } } };
    std::optional<i64> kept;
    CHECK(book(&park, &money, &kept, units::Money { 30'000 }, LedgerLine::AnimalPurchaseSale, Charge::IfAffordable, "zebra"));
    CHECK(book(&park, &money, &kept, units::Money { 20'000 }, LedgerLine::AnimalPurchaseSale, Charge::IfAffordable, "lion"));
    CHECK(book(&park, &money, &kept, units::Money { 5'000 }, LedgerLine::AnimalPurchaseSale, Charge::IfAffordable, "zebra"));
    CHECK(park.cash == units::Money { 45'000 });
    const save::model::LedgerPeriod& month = money.ledger[0];
    CHECK(month.animal_spending->purchase_sale == 55'000);
    CHECK(month.animal_spending->food == 0);
    CHECK(month.ride_construction == 0);
    CHECK(month.raw_sum() == 55'000);
    REQUIRE(month.species_spending.size() == 2);
    CHECK(month.species_spending[0].species == "zebra");
    CHECK(month.species_spending[0].spending.purchase_sale == 35'000);
    CHECK(month.species_spending[1].spending.purchase_sale == 20'000);
    // The next month the park keeps its animal lines, at nought, and no species has spent yet.
    const save::model::CalendarDate calendar_date { .year = 0, .month = 1 };
    ledger_month(&money, &kept, &calendar_date).staff_wages += 1;
    CHECK(money.ledger[0].animal_spending.has_value());
    CHECK(money.ledger[0].animal_spending->purchase_sale == 0);
    CHECK(money.ledger[0].species_spending.empty());
    CHECK(money.ledger[1].animal_spending->purchase_sale == 55'000);
    // The month ended joins the all-time total, for the park and each species.
    REQUIRE(money.cumulative);
    CHECK(money.cumulative->animal_spending->purchase_sale == 55'000);
    REQUIRE(money.cumulative->species_spending.size() == 2);
    CHECK(money.cumulative->species_spending[0].spending.purchase_sale == 35'000);
    CHECK(book(&park, &money, &kept, units::Money { -8'000 }, LedgerLine::AnimalPurchaseSale, Charge::IfAffordable, "lion"));
    const save::model::CalendarDate third_month { .year = 0, .month = 2 };
    ledger_month(&money, &kept, &third_month).staff_wages += 1;
    CHECK(money.cumulative->species_spending[1].spending.purchase_sale == 12'000);
}

TEST_CASE("a park whose file kept no ledger starts one at its first booking")
{
    save::model::Finance money;
    std::optional<i64> kept;
    const save::model::CalendarDate calendar_date;
    ledger_month(&money, &kept, &calendar_date).staff_wages += 875;
    CHECK(money.ledger.size() == 1);
    CHECK(money.ledger[0].staff_wages == 875);
}

TEST_CASE("the loan moves a step at a time between nought and the maximum, cash and loan together")
{
    ParkState park { .cash = units::Money { 50'000 }, .loan = units::Money { 0 } };
    CHECK_FALSE(change_loan(&park, units::Money { 250'000 }, LoanMove::Repay)); // Nothing to repay
    CHECK(change_loan(&park, units::Money { 250'000 }, LoanMove::Borrow));
    CHECK(park.cash == units::Money { 150'000 });
    CHECK(park.loan == kLoanStep);
    CHECK(change_loan(&park, units::Money { 250'000 }, LoanMove::Borrow));
    CHECK(change_loan(&park, units::Money { 250'000 }, LoanMove::Borrow)); // The last step is cut short at the maximum
    CHECK(park.loan == units::Money { 250'000 });
    CHECK(park.cash == units::Money { 300'000 });
    CHECK(loan_step(&park, units::Money { 250'000 }, LoanMove::Borrow) == units::Money { 0 });
    CHECK_FALSE(change_loan(&park, units::Money { 250'000 }, LoanMove::Borrow));
    CHECK(park.loan == units::Money { 250'000 });
    CHECK(change_loan(&park, units::Money { 250'000 }, LoanMove::Repay));
    CHECK(park.loan == units::Money { 150'000 });
    CHECK(park.cash == units::Money { 200'000 });
}

TEST_CASE("repaying the loan needs the cash in hand")
{
    ParkState park { .cash = kLoanStep - units::Money { 1 }, .loan = units::Money { 300'000 } };
    CHECK(loan_step(&park, units::Money { 500'000 }, LoanMove::Repay) == units::Money { 0 });
    CHECK_FALSE(change_loan(&park, units::Money { 500'000 }, LoanMove::Repay));
    CHECK(park.cash == kLoanStep - units::Money { 1 });
    CHECK(park.loan == units::Money { 300'000 });
    park.loan = units::Money { 40'000 }; // Less than a step left: only that is repaid
    CHECK(change_loan(&park, units::Money { 500'000 }, LoanMove::Repay));
    CHECK(park.loan == units::Money { 0 });
    CHECK(park.cash == kLoanStep - units::Money { 1 + 40'000 });
}

TEST_CASE("a park whose money never runs out has no loan to change")
{
    ParkState park { .loan = { 0 } };
    CHECK(loan_step(&park, units::Money { 500'000 }, LoanMove::Borrow) == units::Money { 0 });
    CHECK_FALSE(change_loan(&park, units::Money { 500'000 }, LoanMove::Borrow));
    CHECK(park.loan == units::Money { 0 });
}

TEST_CASE("a park is worth its guests and its open rides by their excitement")
{
    const auto ride = [](save::model::RideKind kind, save::model::AttractionState state, f32 excitement) {
        save::model::Ride r { .kind = kind };
        r.base.state = state;
        r.assessment = { .valid = true, .excitement = excitement };
        return r;
    };
    save::model::RideModel rides;
    const auto guest = kTuning.park_value.per_guest.value;
    const auto point = kTuning.park_value.per_excitement.value;
    CHECK(park_value(10, &rides) == units::Money { 10 * guest });
    rides.rides.push_back(ride(save::model::RideKind::Tracked, save::model::AttractionState::Open, 2));
    CHECK(park_value(10, &rides) == units::Money { 10 * guest + 4 * point });
    // Twice as exciting, four times the worth.
    rides.rides.push_back(ride(save::model::RideKind::Flat, save::model::AttractionState::Open, 4));
    CHECK(park_value(0, &rides) == units::Money { 20 * point });
    // Closed, untested, pulled down, and facilities: nothing.
    rides.rides.push_back(ride(save::model::RideKind::Tracked, save::model::AttractionState::Closed, 5));
    rides.rides.push_back(ride(save::model::RideKind::Special, save::model::AttractionState::Open, 5));
    rides.rides.push_back(ride(save::model::RideKind::Flat, save::model::AttractionState::Open, 5));
    rides.rides.back().assessment.valid = false;
    rides.rides.push_back(ride(save::model::RideKind::Flat, save::model::AttractionState::Open, 5));
    rides.rides.back().base.demolished = true;
    CHECK(park_value(0, &rides) == units::Money { 20 * point });
}

namespace
{
    constexpr f32 kWeek = kSecondsPerHour * save::model::GameClock::kUnitsPerWeek / kCalendarUnitsPerHour;
} // namespace

TEST_CASE("a loan is charged a week's interest as each week ends, and no loan none")
{
    CHECK(weekly_interest(units::Money { 1'000'000 }, 6) == units::Money { std::llround(1'000'000 * 0.06 / kTuning.charges.interest_weeks) });
    CHECK(weekly_interest(units::Money { 0 }, 6) == units::Money { 0 });
    Sandbox park;
    auto& charges = park.world().registry.ctx().emplace<Charges>(Charges { .loan = { 1'000'000 }, .rate = 6 });
    park.run_seconds(kWeek * 0.9f);
    CHECK(charges.interest.value == 0);
    park.run_seconds(kWeek * 0.2f);
    CHECK(charges.interest == weekly_interest(units::Money { 1'000'000 }, 6));
    CHECK(charges.interest.value > 0);
    charges.loan = units::Money { 0 };
    park.run_seconds(kWeek);
    CHECK(charges.interest == weekly_interest(units::Money { 1'000'000 }, 6));
}

TEST_CASE("a charges week far past its end, as a broken park file holds, charges one week and goes on")
{
    Sandbox park;
    for (const f32 far : { 1e30f, std::numeric_limits<f32>::infinity() })
    {
        auto& charges = park.world().registry.ctx().insert_or_assign(Charges { .loan = { 1'000'000 }, .rate = 6, .week = { far } });
        park.run(2);
        CHECK(charges.interest == weekly_interest(units::Money { 1'000'000 }, 6));
        CHECK(charges.week.value < kWeek);
    }
}

TEST_CASE("an open ride costs its running cost each week; a closed ride nothing")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    auto& r = park.world().registry;
    r.get<Attraction>(park.flat_ride("Twister", { 1, 0 }, 0)).running_cost = { 500 };
    const auto closed = park.flat_ride("Swinger", { 2, 0 }, 0);
    r.get<Attraction>(closed).running_cost = { 700 };
    r.get<Attraction>(closed).open = false;
    (void)park.shop("Burgers", Product::Food, { 3, 0 }, 100);
    park.run_seconds(kWeek * 2.1f);
    CHECK(r.ctx().get<Charges>().running.value == 2 * 500);
    // Broken down, it is shut to guests but still costs.
    const auto broken = park.flat_ride("Breaker", { 4, 0 }, 0);
    r.get<Attraction>(broken).running_cost = { 300 };
    r.get<Attraction>(broken).open = false;
    r.emplace<Upkeep>(broken, Upkeep { .broken = true, .inspect_every = std::nullopt });
    park.run_seconds(kWeek);
    CHECK(r.ctx().get<Charges>().running.value == 3 * 500 + 300);
}

TEST_CASE("an open facility costs its running cost each week; a closed one and a stall nothing")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    auto& r = park.world().registry;
    // A facility is an attraction guests use like a shop, carrying a running cost; a stall carries none.
    const auto toilet = park.shop("Toilet", Product::Toilet, { 1, 0 }, 0);
    r.get<Attraction>(toilet).running_cost = kTuning.charges.facility_running_cost;
    const auto shut = park.shop("Toilet", Product::Toilet, { 2, 0 }, 0);
    r.get<Attraction>(shut).running_cost = kTuning.charges.facility_running_cost;
    r.get<Attraction>(shut).open = false;
    (void)park.shop("Burgers", Product::Food, { 3, 0 }, 100);
    park.run_seconds(kWeek * 1.1f);
    CHECK(r.ctx().get<Charges>().running.value == kTuning.charges.facility_running_cost.value);
}

TEST_CASE("a ride built here costs a share of its build cost to run")
{
    CHECK(running_cost(units::Money { 0 }, true) == units::Money { 0 });
    CHECK(running_cost(units::Money { 1'000'000 }, true) == units::Money { std::llround(1'000'000 * kTuning.charges.tracked_running_share) });
    CHECK(running_cost(units::Money { 1'000'000 }, false) == units::Money { std::llround(1'000'000 * kTuning.charges.flat_running_share) });
    CHECK(running_cost(units::Money { 1'000'000 }, false) > units::Money { 0 });
    CHECK(running_cost(units::Money { 2'000'000 }, true) == units::Money { 2 * running_cost(units::Money { 1'000'000 }, true).value });
}

TEST_CASE("a park whose money never runs out pays no interest or running costs")
{
    ParkState park;
    save::model::Finance money;
    std::optional<i64> kept;
    CHECK(book(&park, &money, &kept, weekly_interest(units::Money { 1'000'000 }, 6), LedgerLine::LoanInterest, Charge::Always));
    CHECK(book(&park, &money, &kept, units::Money { 500 }, LedgerLine::RideRunningCosts, Charge::Always));
    CHECK(money.ledger.empty());
}

TEST_CASE("an attraction's takings an hour follow what it takes, and fall away once it stops")
{
    Sandbox park;
    park.path({ 0, 0 }, { 2, 0 });
    auto& r = park.world().registry;
    const auto shop = park.shop("Burgers", Product::Food, { 1, 0 }, 100);
    auto& a = r.get<Attraction>(shop);
    a.income = { };
    a.customers = 0;
    // A customer a second at 1.00, for twice the time it is smoothed over.
    const auto steps_per_second = static_cast<i32>(std::lround(1 / kTickSeconds));
    const auto seconds = static_cast<i32>(2 * kTakingsSmoothing.value);
    for (i32 i = 0; i < seconds * steps_per_second; ++i)
    {
        if (i % steps_per_second == 0)
        {
            a.income.value += 100;
            ++a.customers;
        }
        step_charges(&park.world());
    }
    const auto& rate = r.get<TakingsRate>(shop);
    CHECK(rate.customers == doctest::Approx(units::kHour.value).epsilon(0.02));
    CHECK(rate.income == doctest::Approx(100 * units::kHour.value).epsilon(0.02));
    // Its takings reset count afresh, and nothing taken for a while lets the rate fall.
    a.income = { };
    a.customers = 0;
    for (i32 i = 0; i < static_cast<i32>(kTakingsSmoothing.value) * steps_per_second; ++i)
        step_charges(&park.world());
    CHECK(rate.customers < 0.4f * units::kHour.value);
    CHECK(rate.customers > 0);
}
