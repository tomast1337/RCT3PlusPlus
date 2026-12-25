// SPDX-License-Identifier: GPL-3.0-or-later
//
// The park's money: each change to its cash is booked on a line of the month's ledger in the same step, so the
// accounts always add up to what the cash did. The ledger keeps what came in as negative and what went out as
// positive, as the park file does.
#pragma once

#include "core/types.hpp"
#include "save/model/park.hpp"
#include "save/model/rides.hpp"
#include "simulation/day_clock.hpp"
#include "simulation/park/ledger_line.hpp"
#include "simulation/park/state.hpp"

#include <cstdint>
#include <optional>
#include <string_view>

namespace rct3::simulation
{
    struct SimWorld;
} // namespace rct3::simulation

namespace rct3::simulation::park
{

    /// The ledger's period for the month `date` is in, the newest. As the calendar passes into later months, each
    /// starts a new period in front of the older ones, dropping the oldest past save::model::kKeptMonths. `kept` is the month,
    /// counted from the calendar's start, that the newest period stands for: none at first, when the newest is taken
    /// as this month's (as a park file leaves it).
    [[nodiscard]] save::model::LedgerPeriod& ledger_month(save::model::Finance* finance, std::optional<i64>* kept, const save::model::CalendarDate* date);

    /// The message telling the player the park cannot pay for something: the game's own text.
    inline constexpr std::string_view kCannotPayKey = "PlaceObject_NotEnoughMoney";
    /// Game time before that message is posted again. Chosen by eye: a tool dragged with no cash says it once.
    inline constexpr units::Seconds kCannotPayGap { 5 };

    /// Tells the player `park` cannot pay: posts kCannotPayKey to its messages, unless one was posted less than
    /// kCannotPayGap ago.
    void cannot_pay(ParkState* park);

    /// Whether a spend goes through when the park cannot afford it.
    enum class Charge : u8
    {
        IfAffordable, ///< Refused, and the player told
        Always,       ///< Paid anyway, which may leave the cash below nought
    };

    /// Takes `cost` (negative for money coming in) from `park`'s cash and books it on `line` of the
    /// month's ledger in `finance` (see ledger_month). A park whose money never runs out books nothing. A spend
    /// the park cannot afford is refused when `charge` is IfAffordable: the money and ledger stay as they were,
    /// the player is told (see cannot_pay) and false comes back. An animal line also books it on `species`'
    /// share of the line, when one is named.
    bool book(ParkState* park, save::model::Finance* finance, std::optional<i64>* kept, units::Money cost, LedgerLine line, Charge charge, std::string_view species = { });

    /// How much the loan moves at a time: 1,000.00. Chosen by eye: a few presses buy a ride.
    inline constexpr units::Money kLoanStep { 100'000 };

    /// The entrance fee's limits and step: up to 100.00, by 1.00, as the game's park window offers it.
    inline constexpr units::Money kMostEntranceFee { 10'000 };
    inline constexpr units::Money kEntranceFeeStep { 100 };

    enum class LoanMove : u8
    {
        Borrow,
        Repay,
    };

    /// How much `park` can borrow or repay (`move`) in one step: kLoanStep, cut short to keep the loan between
    /// nought and `max_loan`. A repayment needs the cash in hand. Nought when nothing can move, as in
    /// a park whose money never runs out.
    [[nodiscard]] units::Money loan_step(const ParkState* park, units::Money max_loan, LoanMove move);

    /// Borrows or repays one loan_step: the cash and the loan move together, with no ledger line. Returns
    /// whether the loan changed.
    bool change_loan(ParkState* park, units::Money max_loan, LoanMove move);

    /// What the park is worth: its guests, and each open ride by how exciting it was rated, a
    /// thrilling ride worth many gentle ones. Facilities, rides not yet rated, scenery, paths and land count for
    /// nothing. The company is worth this and its cash less its loan; where money never runs out, the cash counts
    /// for nothing.
    [[nodiscard]] units::Money park_value(i32 guests, const save::model::RideModel* rides);

    /// A week's interest on `loan` at a yearly rate of `rate_percent`: the year's interest spread
    /// over kTuning.charges.interest_weeks weeks, rounded to the hundredth.
    [[nodiscard]] units::Money weekly_interest(units::Money loan, f32 rate_percent);

    /// What a ride built here costs to run each week, from what it cost to build: a set share of it,
    /// larger for a `tracked` ride's track than for a flat ride.
    [[nodiscard]] units::Money running_cost(units::Money build_cost, bool tracked);

    /// A week of the park's calendar in game time.
    inline constexpr units::Seconds kWeekSeconds { kSecondsPerHour * save::model::GameClock::kUnitsPerWeek / kCalendarUnitsPerHour };
    /// How long an attraction's takings an hour are smoothed over. Chosen by eye: two weeks, so a price change shows
    /// within a few minutes while one guest more or less hardly moves it.
    inline constexpr units::Seconds kTakingsSmoothing { 2 * kWeekSeconds.value };

    /// As each week ends, charges the loan's interest and each open attraction's running cost to Charges in the
    /// registry's context, for whoever shows the park to take from its cash, broken down or not. Stalls and pools
    /// carry none.
    /// shortcut: the week runs from when the park was opened, as the payroll's does.
    /// Each step also measures every attraction's takings an hour (TakingsRate).
    void step_charges(SimWorld* world);

} // namespace rct3::simulation::park
