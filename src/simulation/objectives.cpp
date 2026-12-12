// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/objectives.hpp"

#include "core/types.hpp"
#include "simulation/park/finance.hpp"
#include "simulation/park/state.hpp"
#include "simulation/research.hpp"
#include "simulation/tuning.hpp"
#include "simulation/zoo_goals.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <cmath>
#include <ranges>
#include <utility>

namespace rct3::simulation
{
    namespace
    {
        constexpr i32 kLevels = 3;

        // Prizes by number: none, the nine a scenario may give for a level, then the levels' own.
        constexpr std::array<std::string_view, 13> kPrizeKeys = {
            "", "Prize_LargeCash", "Prize_SmallCash", "Prize_Lollipop", "Prize_ParkRatingBonus", "Prize_InterestRateDrop", "Prize_LoanIncrease", "Prize_ConstructionRights", "Prize_CSCoaster", "Prize_ResearchCatagory", "Prize_Apprentice", "Prize_Entrepreneur", "Prize_Tycoon",
        };

        std::optional<save::model::Objective&> objective_of(save::model::ObjectiveSet* set, i32 level)
        {
            const auto found = std::ranges::find_if(set->objectives, [&](const save::model::Objective& o) { return o.difficulty == level && o.objective_id == 0; });
            return found != set->objectives.end() ? std::optional<save::model::Objective&>(*found) : std::nullopt;
        }

        /// The figure of a tested ride a coaster goal names, in the units the goal's value is kept in.
        std::optional<f32> ride_figure(const save::model::Ride* ride, u32 figure)
        {
            using units::kGravity;
            if (!ride->stats.last_lap || !ride->stats.last_lap->valid)
                return std::nullopt;
            const save::model::TestResults& t = *ride->stats.last_lap;
            const save::model::Assessment& a = ride->assessment;
            if (figure <= 2 && !a.valid)
                return std::nullopt;
            switch (figure)
            {
                case 0:
                    return a.excitement;
                case 1:
                    return a.intensity;
                case 2:
                    return a.nausea;
                case 3:
                    return t.ride_length.value;
                case 4:
                    return t.max_negative_vertical / kGravity.value;
                case 5:
                    return t.max_positive_vertical / kGravity.value;
                case 6:
                    return t.max_lateral / kGravity.value;
                case 7:
                    return t.max_speed;
                case 8:
                {
                    const auto [low, high] = std::ranges::minmax_element(ride->graphs.altitude);
                    return low != ride->graphs.altitude.end() ? *high - *low : 0.0f;
                }
                case 9:
                    return t.air_time.value;
                case 10:
                    return static_cast<f32>(t.inversion_count);
                case 11:
                    return t.highest_drop.value;
                default:
                    return std::nullopt;
            }
        }

        /// How many rides of the group a coaster goal names reach its figure; none when one that must does not.
        std::optional<i32> coasters_passing(save::model::CoasterTarget target, std::span<const GoalRide> rides)
        {
            const RideGroup group = (target.flags & save::model::CoasterTarget::kPoolSlides) != 0 ? RideGroup::PoolSlide : RideGroup::Coaster;
            i32 passing = 0;
            for (const GoalRide& r : rides)
            {
                if (r.group != group || r.ride == nullptr)
                    continue;
                const std::optional<f32> v = ride_figure(r.ride, target.flags & save::model::CoasterTarget::kFigure);
                if (!v)
                    continue;
                const bool passes = (target.flags & save::model::CoasterTarget::kAtMost) != 0 ? *v <= target.value : *v >= target.value;
                if (passes)
                    ++passing;
                else if ((target.flags & save::model::CoasterTarget::kEveryRide) != 0)
                    return std::nullopt;
            }
            return passing;
        }

        /// Goals on last month's takings already cover a month, so they hold for one month less.
        bool counts_last_month(save::model::ConditionKind kind) noexcept
        {
            return kind == save::model::ConditionKind::RideIncome || kind == save::model::ConditionKind::ShopProfit || kind == save::model::ConditionKind::PoolIncome || kind == save::model::ConditionKind::GalleryIncome;
        }
    } // namespace

    bool ride_reaches(save::model::CoasterTarget target, const GoalRide* ride)
    {
        const RideGroup group = (target.flags & save::model::CoasterTarget::kPoolSlides) != 0 ? RideGroup::PoolSlide : RideGroup::Coaster;
        if (ride->group != group || ride->ride == nullptr)
            return false;
        const std::optional<f32> v = ride_figure(ride->ride, target.flags & save::model::CoasterTarget::kFigure);
        return v && ((target.flags & save::model::CoasterTarget::kAtMost) != 0 ? *v <= target.value : *v >= target.value);
    }

    bool judged(save::model::ConditionKind kind) noexcept
    {
        using enum save::model::ConditionKind;
        switch (kind)
        {
            case ParkValue:
            case ParkGuests:
            case ParkRating:
            case RideIncome:
            case ShopProfit:
            case RepayLoan:
            case Coaster:
            case Vip:
            case AnimalHealth:
            case Dung:
            case ItemsBought:
            case ThemedAttractions:
            case PoolGuests:
            case PoolIncome:
            case SceneryItems:
                return true;
            default:
                return zoo_goal(kind);
        }
    }

    GoalReading read_goal(const save::model::Condition* c, const ParkFigures* f)
    {
        const auto compare = [&](i64 now) { return GoalReading { now, c->value && (c->greater_than.value_or(true) ? now >= *c->value : now <= *c->value) }; };
        switch (c->kind)
        {
            case save::model::ConditionKind::ParkValue:
                return compare(f->park_value.value);
            case save::model::ConditionKind::ParkGuests:
                return compare(f->guests);
            case save::model::ConditionKind::ParkRating:
                return compare(f->rating);
            case save::model::ConditionKind::RideIncome:
                return compare(-i64 { f->last_month.ride_tickets }); // Income is kept below nought
            case save::model::ConditionKind::ShopProfit:
                return compare(-(i64 { f->last_month.shop_sales } + f->last_month.food_drink_sales + f->last_month.shop_stock + f->last_month.food_drink_stock));
            case save::model::ConditionKind::PoolIncome:
                return compare(-i64 { f->last_month.pool_tickets.value_or(0) });
            case save::model::ConditionKind::PoolGuests:
                return compare(f->pool_guests);
            case save::model::ConditionKind::SceneryItems:
                return c->classification && *c->classification >= 0 && std::cmp_less(*c->classification, f->plants.size()) ? compare(f->plants[static_cast<usize>(*c->classification)]) : GoalReading { };
            case save::model::ConditionKind::AnimalHealth:
                return compare(f->animal_health);
            case save::model::ConditionKind::Dung:
                return compare(f->dung);
            case save::model::ConditionKind::RepayLoan:
                return { f->loan.value, f->loan == units::Money { } };
            case save::model::ConditionKind::Coaster:
            {
                if (!c->coaster)
                    return { };
                const std::optional<i32> passing = coasters_passing(*c->coaster, f->rides);
                return { passing.value_or(0), passing >= c->coaster->rides };
            }
            case save::model::ConditionKind::Vip:
                return { std::nullopt, c->vip && c->vip->met }; // Judged as the VIP leaves (vip.hpp)
            case save::model::ConditionKind::ItemsBought:
                return c->items ? compare(c->items->bought) : GoalReading { };
            case save::model::ConditionKind::ThemedAttractions:
                return c->theme && *c->theme >= 0 ? compare(std::cmp_less(*c->theme, f->themed.size()) ? f->themed[static_cast<usize>(*c->theme)] : 0) : GoalReading { };
            default:
                return zoo_goal(c->kind) ? read_zoo_goal(c, f) : GoalReading { };
        }
    }

    f32 months_held(const save::model::Condition* c, f32 time) noexcept
    {
        return c->has(save::model::ConditionFlag::TimerRunning) ? std::max(0.0f, time - c->start_time) / save::model::GameClock::kUnitsPerMonth : 0.0f;
    }

    RideGroup ride_group(u32 kind) noexcept
    {
        switch (kind)
        {
            case 3:
            case 15:
            case 16:
            case 17:
                return RideGroup::Coaster;
            case 19:
                return RideGroup::PoolSlide;
            case 2:
                return RideGroup::Water;
            default:
                return RideGroup::Other;
        }
    }

    i32 level_playing(const save::model::ObjectiveSet* set)
    {
        for (i32 level = 0; level < kLevels - 1; ++level)
        {
            const bool won = std::ranges::any_of(set->objectives, [&](const save::model::Objective& o) { return o.difficulty == level && o.objective_id == 0 && o.success; });
            if (!won)
                return level;
        }
        return kLevels - 1;
    }

    std::optional<std::array<i32, 2>> check_goals(save::model::ObjectiveSet* set, const ParkFigures* figures, f32 time, std::optional<park::ParkMessages&> messages)
    {
        using enum save::model::ConditionFlag;
        const auto tell = [&](const save::model::Condition& c, std::string_view key) {
            if (messages)
                park::post(&*messages, { .text_key = std::string(key), .field_key = std::string(condition_name(c.kind)) });
        };
        const i32 level = level_playing(set);
        std::optional<save::model::Objective&> objective = objective_of(set, level);
        if (!objective || objective->success)
            return std::nullopt;
        bool any = false;
        bool all = true;
        for (save::model::Condition& c : set->conditions)
        {
            if (c.difficulty != level || c.objective_id != 0)
                continue;
            any = true;
            if (c.completed)
                continue;
            const bool met = read_goal(&c, figures).met;
            if (!met)
                c.consistency_flags &= ~std::to_underlying(TimerRunning); // A break starts the count again.
            else if (!c.has(TimerRunning))
            {
                c.consistency_flags |= std::to_underlying(TimerRunning);
                c.start_time = time;
            }
            const i32 months = c.months_to_hold - (counts_last_month(c.kind) ? 1 : 0);
            const bool held = met && time - c.start_time >= static_cast<f32>(std::max(months, 0)) * save::model::GameClock::kUnitsPerMonth;
            if (c.has(HasDeadline) && judged(c.kind))
            {
                const f32 deadline = c.next_check_time;
                // The week's warning first: given, the month's is past telling.
                if (!c.has(WarnedTwice) && time >= deadline - save::model::GameClock::kUnitsPerWeek && time < deadline)
                {
                    c.consistency_flags |= std::to_underlying(WarnedOnce) | std::to_underlying(WarnedTwice);
                    tell(c, "ObjectiveMessage_WeekWarning");
                }
                if (!c.has(WarnedOnce) && time >= deadline - save::model::GameClock::kUnitsPerMonth && time < deadline)
                {
                    c.consistency_flags |= std::to_underlying(WarnedOnce);
                    tell(c, "ObjectiveMessage_MonthWarning");
                }
                if (time < deadline)
                {
                    all = false;
                    continue;
                }
                if (!held)
                {
                    c.next_check_time += save::model::GameClock::kUnitsPerYear;
                    c.consistency_flags &= ~std::to_underlying(WarnedOnce) & ~std::to_underlying(WarnedTwice);
                    tell(c, "ObjectiveMessage_TryAgainNextYear");
                    all = false;
                    continue;
                }
                tell(c, "ObjectiveMessage_MetCondition");
            }
            else if (!held)
            {
                all = false;
                continue;
            }
            c.completed = true;
            c.consistency_flags |= std::to_underlying(Satisfied);
        }
        if (!any || !all)
            return std::nullopt;
        objective->success = true;
        const i32 prize = objective->prize_id > 0 && objective->prize_id < kApprenticePrize ? objective->prize_id : 0;
        return std::array { prize, kApprenticePrize + level };
    }

    std::string_view condition_name(save::model::ConditionKind kind) noexcept
    {
        using enum save::model::ConditionKind;
        switch (kind)
        {
            case ParkValue:
                return "ObjectiveCondition_ParkValue";
            case ParkGuests:
                return "ObjectiveCondition_ParkGuests";
            case ParkRating:
                return "ObjectiveCondition_ParkRating";
            case RideIncome:
                return "ObjectiveCondition_RideIncome";
            case ShopProfit:
                return "ObjectiveCondition_ShopProfit";
            case RepayLoan:
                return "ObjectiveCondition_RepayLoan";
            case Coaster:
                return "ObjectiveCondition_RollerCoasters";
            case ItemsBought:
                return "ObjectiveCondition_ItemsBought";
            case Vip:
                return "ObjectiveCondition_VIP";
            case PoolGuests:
                return "ObjectiveCondition_PoolGuests";
            case PoolIncome:
                return "ObjectiveCondition_PoolIncome";
            case AnimalsOfSpecies:
                return "ObjectiveCondition_NumAnimalsOfSpecies";
            case AnimalSalesProfit:
                return "ObjectiveCondition_AnimalSalesProfit";
            case GalleryVisitors:
                return "ObjectiveCondition_EnclosureVisitors";
            case GalleryIncome:
                return "ObjectiveCondition_EnclosureIncome";
            case AnimalsReleased:
                return "ObjectiveCondition_ReleaseAnimals";
            case AnimalHealth:
                return "ObjectiveCondition_MinAnimalHealth";
            case Dung:
                return "ObjectiveCondition_DungTarget";
            case ViewingGalleries:
                return "ObjectiveCondition_ViewingGalleries";
            case ThemedAttractions:
                return "ObjectiveCondition_NumWellThemedAttractions";
            case SceneryItems:
                return "ObjectiveCondition_NumSceneryItemsOfClassification";
            case EscapedAnimals:
                return "ObjectiveCondition_EscapedAnimals";
            case Other:
                break;
        }
        return { };
    }

    void give_prize(park::ParkState* park, save::model::Finance* finance, std::optional<i64>* kept, save::model::TerrainGrid* land, Research* research, i32 id)
    {
        const tuning::Prizes& p = kTuning.prizes;
        switch (id)
        {
            case 1:
            case 2:
                park::book(park, finance, kept, -(id == 1 ? p.large_cash : p.small_cash), park::LedgerLine::PrizeMoney, park::Charge::Always);
                break;
            case 4:
                park->rating_bonus += p.rating_bonus.value;
                if (park->rating)
                    *park->rating = std::min(*park->rating + p.rating_bonus.value / static_cast<f32>(park::kMaxRating), 1.0f);
                break;
            case 5:
                finance->interest_rate_percent /= 2;
                break;
            case 6:
                finance->max_loan *= 2;
                break;
            case 7:
                for (save::model::TerrainCell& cell : land->cells)
                {
                    if (cell.has(save::model::TileFlag::HeldBack))
                        cell.flags |= std::to_underlying(save::model::TileFlag::ForSale);
                }
                break;
            case 9:
                research->boost += p.research_boost;
                break;
            default:
                // A coaster design prize only tells the player: saved designs held back for a scenario's level open once
                // the career has that level.
                break;
        }
    }

    std::string_view prize_name(i32 id)
    {
        return id > 0 && std::cmp_less(id, kPrizeKeys.size()) ? kPrizeKeys[static_cast<usize>(id)] : std::string_view("Prize_Invalid");
    }

    std::string_view prize_message(i32 id)
    {
        constexpr std::array<std::string_view, 13> kAwardKeys = {
            "", "Prize_LargeCashAward", "Prize_SmallCashAward", "Prize_LollipopAward", "Prize_ParkRatingBonusAward", "Prize_InterestRateDropAward", "Prize_LoanIncreaseAward", "Prize_ConstructionRightsAward", "Prize_CSCoasterAward", "Prize_ResearchCatagoryAward", "Prize_ApprenticeAward", "Prize_EntrepreneurAward", "Prize_TycoonAward",
        };
        return id > 0 && std::cmp_less(id, kAwardKeys.size()) ? kAwardKeys[static_cast<usize>(id)] : std::string_view("Prize_InvalidAward");
    }

} // namespace rct3::simulation
