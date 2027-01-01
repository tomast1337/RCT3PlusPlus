// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/park/finance.hpp"

#include "core/types.hpp"
#include "simulation/components.hpp"
#include "simulation/day_clock.hpp"
#include "simulation/park/messages.hpp"
#include "simulation/park/state.hpp"
#include "simulation/sim_world.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace rct3::simulation::park
{

    save::model::LedgerPeriod& ledger_month(save::model::Finance* finance, std::optional<i64>* kept, const save::model::CalendarDate* date)
    {
        constexpr auto kMonthsPerYear = static_cast<i64>(save::model::GameClock::kUnitsPerYear / save::model::GameClock::kUnitsPerMonth);
        const i64 month = date->year * kMonthsPerYear + date->month;
        auto& ledger = finance->ledger;
        if (ledger.empty())
            ledger.emplace_back();
        for (i64 n = std::min<i64>(month - kept->value_or(month), save::model::kKeptMonths); n > 0; --n)
        {
            // The counters only some parks have stay shown in the months that follow.
            const save::model::LedgerPeriod& before = ledger.front();
            // The month ending joins the all-time total, which the goal on profit from selling animals counts.
            // shortcut: only the animal lines are carried into the total; carry the rest once something reads them.
            save::model::LedgerPeriod& total = finance->cumulative ? *finance->cumulative : finance->cumulative.emplace();
            const auto add = [](save::model::AnimalSpending& to, const save::model::AnimalSpending& from) {
                to.purchase_sale += from.purchase_sale;
                to.food += from.food;
                to.adoptions += from.adoptions;
                to.other += from.other;
            };
            if (before.animal_spending)
                add(total.animal_spending ? *total.animal_spending : total.animal_spending.emplace(), *before.animal_spending);
            for (const save::model::SpeciesSpending& s : before.species_spending)
            {
                auto kind = std::ranges::find(total.species_spending, s.species, &save::model::SpeciesSpending::species);
                if (kind == total.species_spending.end())
                    kind = total.species_spending.insert(kind, { .species = s.species });
                add(kind->spending, s.spending);
            }
            const auto zero = [](i32) { return 0; };
            const save::model::LedgerPeriod next { .pool_tickets = before.pool_tickets.transform(zero), .billboards = before.billboards.transform(zero), .viewing_gallery_tickets = before.viewing_gallery_tickets.transform(zero), .animal_spending = before.animal_spending.transform([](const save::model::AnimalSpending&) { return save::model::AnimalSpending { }; }) };
            ledger.insert(ledger.begin(), next);
            if (ledger.size() > save::model::kKeptMonths)
                ledger.pop_back();
        }
        *kept = std::max(kept->value_or(month), month);
        return ledger.front();
    }

    void cannot_pay(ParkState* park)
    {
        if (std::ranges::none_of(park->messages.list, [](const ParkMessage& m) { return m.text_key == kCannotPayKey && m.age.value < kCannotPayGap.value; }))
            post(&park->messages, { .text_key = std::string(kCannotPayKey) });
    }

    bool book(ParkState* park, save::model::Finance* finance, std::optional<i64>* kept, units::Money cost, LedgerLine line, Charge charge, std::string_view species)
    {
        if (!park->cash)
            return true;
        if (charge == Charge::IfAffordable && cost > units::Money { } && *park->cash < cost)
        {
            cannot_pay(park);
            return false;
        }
        *park->cash -= cost;
        save::model::LedgerPeriod& p = ledger_month(finance, kept, &park->date);
        const auto c = static_cast<i32>(cost.value); // The ledger keeps 32-bit counters, as the park file does
        switch (line)
        {
            case LedgerLine::FoodDrinkSales:
                p.food_drink_sales += c;
                break;
            case LedgerLine::FoodDrinkStock:
                p.food_drink_stock += c;
                break;
            case LedgerLine::LandPurchase:
                p.land_purchase += c;
                break;
            case LedgerLine::Landscaping:
                p.landscaping += c;
                break;
            case LedgerLine::LoanInterest:
                p.loan_interest += c;
                break;
            case LedgerLine::Marketing:
                p.marketing += c;
                break;
            case LedgerLine::Other:
                p.other += c;
                break;
            case LedgerLine::ParkEntranceTickets:
                p.park_entrance_tickets += c;
                break;
            case LedgerLine::PrizeMoney:
                p.prize_money += c;
                break;
            case LedgerLine::Research:
                p.research += c;
                break;
            case LedgerLine::RideConstruction:
                p.ride_construction += c;
                break;
            case LedgerLine::RideRunningCosts:
                p.ride_running_costs += c;
                break;
            case LedgerLine::RideTickets:
                p.ride_tickets += c;
                break;
            case LedgerLine::ShopSales:
                p.shop_sales += c;
                break;
            case LedgerLine::ShopStock:
                p.shop_stock += c;
                break;
            case LedgerLine::StaffTraining:
                p.staff_training += c;
                break;
            case LedgerLine::StaffWages:
                p.staff_wages += c;
                break;
            case LedgerLine::PoolTickets:
                p.pool_tickets = p.pool_tickets.value_or(0) + c;
                break;
            case LedgerLine::Billboards:
                p.billboards = p.billboards.value_or(0) + c;
                break;
            case LedgerLine::ViewingGalleryTickets:
                p.viewing_gallery_tickets = p.viewing_gallery_tickets.value_or(0) + c;
                break;
            case LedgerLine::AnimalPurchaseSale:
            case LedgerLine::AnimalFood:
            case LedgerLine::AnimalAdoptions:
            case LedgerLine::OtherAnimalSpending:
            {
                const auto add = [&](save::model::AnimalSpending& spending) {
                    i32& counter = line == LedgerLine::AnimalPurchaseSale ? spending.purchase_sale : line == LedgerLine::AnimalFood ? spending.food : line == LedgerLine::AnimalAdoptions ? spending.adoptions : spending.other;
                    counter += c;
                };
                if (!p.animal_spending)
                    p.animal_spending.emplace();
                add(*p.animal_spending);
                if (species.empty())
                    break;
                auto kind = std::ranges::find(p.species_spending, species, &save::model::SpeciesSpending::species);
                if (kind == p.species_spending.end())
                    kind = p.species_spending.insert(kind, { .species = std::string(species) });
                add(kind->spending);
                break;
            }
        }
        return true;
    }

    units::Money loan_step(const ParkState* park, units::Money max_loan, LoanMove move)
    {
        if (!park->cash)
            return { };
        if (move == LoanMove::Borrow)
            return std::clamp(max_loan - park->loan, units::Money { }, kLoanStep);
        const units::Money step = std::clamp(park->loan, units::Money { }, kLoanStep);
        return *park->cash >= step ? step : units::Money { };
    }

    bool change_loan(ParkState* park, units::Money max_loan, LoanMove move)
    {
        const units::Money step = loan_step(park, max_loan, move);
        if (step == units::Money { })
            return false;
        *park->cash += move == LoanMove::Borrow ? step : -step;
        park->loan += move == LoanMove::Borrow ? step : -step;
        return true;
    }

    units::Money park_value(i32 guests, const save::model::RideModel* rides)
    {
        f32 worth = 0;
        for (const save::model::Ride& ride : rides->rides)
            if (ride.kind != save::model::RideKind::Special && ride.kind != save::model::RideKind::Gallery && !ride.base.demolished && ride.base.state == save::model::AttractionState::Open && ride.assessment.valid)
                worth += ride.assessment.excitement * ride.assessment.excitement;
        return { std::max(guests, 0) * kTuning.park_value.per_guest.value + std::llround(worth * static_cast<f32>(kTuning.park_value.per_excitement.value)) };
    }

    units::Money weekly_interest(units::Money loan, f32 rate_percent)
    {
        return { std::llround(static_cast<f64>(loan.value) * static_cast<f64>(rate_percent) / 100 / kTuning.charges.interest_weeks) };
    }

    units::Money running_cost(units::Money build_cost, bool tracked)
    {
        return { std::llround(static_cast<f64>(build_cost.value) * (tracked ? kTuning.charges.tracked_running_share : kTuning.charges.flat_running_share)) };
    }

    void step_charges(SimWorld* world)
    {
        entt::registry& r = world->registry;
        for (const auto [e, a] : r.view<const Attraction>().each())
        {
            TakingsRate& rate = r.get_or_emplace<TakingsRate>(e);
            // Taken since last time; counted afresh when the attraction's takings were reset.
            const i64 income = a.income >= rate.income_seen ? (a.income - rate.income_seen).value : a.income.value;
            const u32 customers = a.customers >= rate.customers_seen ? a.customers - rate.customers_seen : a.customers;
            rate.measured.value += kTickSeconds;
            const f32 over = std::min(rate.measured.value, kTakingsSmoothing.value);
            const f32 kept = 1 - kTickSeconds / over;
            rate.income = rate.income * kept + static_cast<f32>(income) * units::kHour.value / over;
            rate.customers = rate.customers * kept + static_cast<f32>(customers) * units::kHour.value / over;
            rate.income_seen = a.income;
            rate.customers_seen = a.customers;
        }
        auto& charges = r.ctx().emplace<Charges>();
        // One week at most a tick, as for the payroll: a count far past a week from a broken park file would else loop
        // for ever.
        if (charges.week.value += kTickSeconds; charges.week.value >= kWeekSeconds.value)
        {
            charges.week.value = std::min(charges.week.value - kWeekSeconds.value, kTickSeconds);
            charges.interest += weekly_interest(charges.loan, charges.rate);
            // One broken down is shut to guests but still open to the player, and goes on costing.
            for (const auto [e, a] : r.view<const Attraction>().each())
                if (const auto* upkeep = r.try_get<Upkeep>(e); a.open || (upkeep != nullptr && upkeep->broken))
                    charges.running += a.running_cost;
        }
    }

} // namespace rct3::simulation::park
