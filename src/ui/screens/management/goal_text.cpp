// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/management/goal_text.hpp"

#include "core/types.hpp"
#include "simulation/objectives.hpp"
#include "simulation/vip.hpp"
#include "strings/unicode.hpp"
#include "ui/money_text.hpp"
#include "ui/save_text.hpp"
#include "units/units.hpp"

#include <array>
#include <cmath>
#include <format>
#include <initializer_list>
#include <utility>

namespace rct3::ui::screens::management
{
    namespace
    {
        using save::model::Condition;
        using save::model::ConditionKind;

        std::u16string ascii(std::string_view s)
        {
            return { s.begin(), s.end() };
        }

        /// The parts that are not empty, one space between each.
        std::u16string spaced(std::initializer_list<std::u16string_view> parts)
        {
            std::u16string out;
            for (const std::u16string_view part : parts)
            {
                if (part.empty())
                    continue;
                if (!out.empty() && out.back() != u' ' && part.front() != u' ')
                    out += u' ';
                out += part;
            }
            return out;
        }

        /// "Label: value", without doubling a colon the label's text already ends with.
        std::u16string labelled(std::u16string_view label, std::u16string_view value)
        {
            std::u16string out(label);
            while (!out.empty() && out.back() == u' ')
                out.pop_back();
            if (!out.empty() && out.back() != u':')
                out += u':';
            return out + u" " + std::u16string(value);
        }

        std::u16string date(const StringTable* strings, f32 when, f32 zero_time)
        {
            const save::model::CalendarDate d = save::model::GameClock::date_at(when, zero_time);
            return date_text(strings, d.day, d.month, static_cast<i32>(d.year + 1));
        }

        /// Text key `key` with the first `%CLASS%` in it replaced by `kind`.
        std::string with_class(std::string_view key, std::string_view kind)
        {
            constexpr std::string_view kClass = "%CLASS%";
            std::string out(key);
            if (const auto at = out.find(kClass); at != std::string::npos)
                out.replace(at, kClass.size(), kind);
            return out;
        }

        /// How many rides of the kind (coasters or water slides) a goal asks for: its own wording for one to
        /// three, else a count between two halves. `prefix` is the start of the keys, `%CLASS%` standing for the
        /// kind.
        std::u16string ride_count(const StringTable* strings, std::string_view prefix, std::string_view kind, i32 n)
        {
            if (n >= 1 && n <= 3)
                return std::u16string(strings->get(with_class(std::format("{}{}%CLASS%", prefix, n), kind)));
            return spaced({ strings->get(with_class(std::format("{}Many%CLASS%0", prefix), kind)), ascii(std::format("{}", n)), strings->get(with_class(std::format("{}Many%CLASS%1", prefix), kind)) });
        }

        /// A VIP's tolerance or target as one of the ride rating words, low to very high. The litter, dung and
        /// breakdown bands are fitted to how the game's objectives window words the campaign VIPs: litter 1.4, 5.8
        /// and 11.4 low and 31.8 high, dung 31.8 high, breakdowns 5.5 medium and 7.7 high. The others spread the
        /// values the campaign files hold over the four words.
        std::u16string band(const StringTable* strings, f32 value, std::array<f32, 3> upper)
        {
            constexpr std::array<std::string_view, 4> kWords = { "RideRating0", "RideRating1", "RideRating2", "RideRating3" };
            usize word = 0;
            while (word < upper.size() && value >= upper[word])
                ++word;
            return std::u16string(strings->get(kWords[word]));
        }
    } // namespace

    std::u16string goal_figure(const Condition* c, i64 v, const info::InfoUnits* units)
    {
        switch (c->kind)
        {
            case ConditionKind::RepayLoan:
            case ConditionKind::ParkValue:
            case ConditionKind::RideIncome:
            case ConditionKind::ShopProfit:
            case ConditionKind::PoolIncome:
            case ConditionKind::AnimalSalesProfit:
            case ConditionKind::GalleryIncome:
                return money_text(&units->currency, units::Money { v });
            case ConditionKind::AnimalHealth:
                return ascii(std::format("{}%", v));
            case ConditionKind::Coaster:
            case ConditionKind::ParkGuests:
            case ConditionKind::ParkRating:
            case ConditionKind::ItemsBought:
            case ConditionKind::PoolGuests:
            case ConditionKind::AnimalsOfSpecies:
            case ConditionKind::GalleryVisitors:
            case ConditionKind::AnimalsReleased:
            case ConditionKind::Dung:
            case ConditionKind::ViewingGalleries:
            case ConditionKind::ThemedAttractions:
            case ConditionKind::SceneryItems:
            case ConditionKind::EscapedAnimals:
                return ascii(std::format("{}", v));
            default:
                return u"-";
        }
    }

    GoalText goal_text(const Condition* c, const StringTable* strings, const info::InfoUnits* units, const GoalNames* names)
    {
        GoalText out;
        const std::u16string name(strings->get(simulation::condition_name(c->kind)));
        const std::u16string target = c->value ? goal_figure(c, *c->value, units) : u"-";
        // What the goal counts, named between brackets after its name.
        const auto naming = [&](std::u16string_view what) { return what.empty() ? name : std::u16string(name) + u" (" + std::u16string(what) + u")"; };
        const auto species = [&]() { return c->animals && names->species ? std::u16string(strings->get_ignoring_case(names->species(c->animals->species))) : std::u16string { }; };
        switch (c->kind)
        {
            case ConditionKind::RepayLoan:
                out.asked = name;
                break;
            case ConditionKind::Coaster:
            {
                if (!c->coaster)
                {
                    out.asked = name;
                    break;
                }
                const save::model::CoasterTarget& t = *c->coaster;
                // 1. The figure, at least or at most, in the units the player reads it in.
                {
                    constexpr std::array<std::string_view, 12> kFigures = { "AssessedExcitement", "AssessedIntensity", "AssessedNausea", "RideTestLength", "RideTestMaxNegativeVerticalG", "RideTestMaxPositiveVerticalG", "RideTestMaxLateralG", "RideTestMaxSpeed", "Altitude", "AirTime", "Inversions", "HighestDropHeight" };
                    const usize figure = t.flags & save::model::CoasterTarget::kFigure;
                    const bool at_most = (t.flags & save::model::CoasterTarget::kAtMost) != 0;
                    const std::u16string_view figure_name = figure < kFigures.size() ? strings->get(std::format("CoasterCondition_{}{}", kFigures[figure], at_most ? "LT" : "GT")) : std::u16string_view { };
                    std::u16string value;
                    switch (figure)
                    {
                        case 3:  // Length
                        case 8:  // Height span
                        case 11: // Highest drop
                            value = info::distance_text(t.value, units->distance);
                            break;
                        case 4:
                        case 5:
                        case 6:
                            value = ascii(std::format("{:.2f} g", t.value));
                            break;
                        case 7:
                            value = ascii(std::format("{:.1f} ", t.value * info::speed_scale(units->distance))) + std::u16string(info::speed_unit(units->distance));
                            break;
                        case 9:
                            value = ascii(std::format("{:.1f} s", t.value));
                            break;
                        case 10:
                            value = ascii(std::format("{:.0f}", t.value));
                            break;
                        default: // A rating to two places, without the zeros the game leaves off a whole one ("3", not "3.00")
                            value = ascii(std::format("{}", std::round(t.value * 100.0f) / 100.0f));
                            break;
                    }
                    out.asked = labelled(figure_name.empty() ? std::u16string_view(name) : figure_name, value);
                }
                // 2. How many rides of which kind must reach it.
                const std::string_view kind = (t.flags & save::model::CoasterTarget::kPoolSlides) != 0 ? "Flumes" : "Coasters";
                if ((t.flags & save::model::CoasterTarget::kEveryRide) != 0)
                {
                    out.details.emplace_back(strings->get(with_class("CoasterCondition_All%CLASS%", kind)));
                    if (t.rides > 0)
                        out.details.push_back(ride_count(strings, "CoasterCondition_ParkMustHaveAtLeast", kind, t.rides));
                }
                else
                    out.details.push_back(ride_count(strings, "CoasterCondition_", kind, t.rides));
                return out;
            }
            case ConditionKind::Vip:
            {
                const std::u16string_view who = c->vip ? strings->get(simulation::vip_name_key(c->vip->who)) : std::u16string_view { };
                out.asked = naming(who);
                if (!c->vip)
                    return out;
                using T = save::model::VipTarget;
                const T& vip = *c->vip;
                const auto wants = [&](u32 wish) { return (vip.wishes & wish) != 0; };
                // 1. When they come, unless a visit has gone well already: the day and month, as the game words it.
                if (!vip.met)
                {
                    const save::model::CalendarDate d = save::model::GameClock::date_at(vip.next_visit, names->zero_time);
                    out.details.push_back(spaced({ strings->get("VIPCondition_Arrives"), ascii(std::format("{}", d.day)), month_name(strings, d.month) }));
                }
                // 2. What they want to see, then what they put up with, each in a fixed order.
                // How many of a kind of ride they want to visit, its own wording for one to three.
                const auto visits = [&](i32 n, std::array<std::string_view, 4> keys) {
                    std::u16string visit(strings->get(n >= 1 && n <= 3 ? keys[static_cast<usize>(n - 1)] : keys[3]));
                    if (const auto at = visit.find(u"%d"); at != std::u16string::npos)
                        visit.replace(at, 2, ascii(std::format("{}", n)));
                    out.details.push_back(std::move(visit));
                };
                if (wants(T::kPool))
                    out.details.emplace_back(strings->get("VIPCondition_WantsToVisitPool"));
                if (wants(T::kFireworks))
                    out.details.emplace_back(strings->get("VIPCondition_WantsToVisitFireworks"));
                if (wants(T::kThemedArea))
                    out.details.push_back(spaced({ strings->get("VIPCondition_WantsToVisitThemedArea"), names->theme ? names->theme(vip.theme) : std::u16string { } }));
                if (wants(T::kCoasters))
                {
                    visits(vip.coasters_needed, { "VIPCondition_WantsToVisit1Rollercoaster", "VIPCondition_WantsToVisit2Rollercoasters", "VIPCondition_WantsToVisit3Rollercoasters", "VIPCondition_WantsToVisitXRollercoasters" });
                    out.details.push_back(spaced({ strings->get("VIPCondition_WithExcitementRatingOf"), ascii(std::format("{:.2f}", vip.min_excitement)) }));
                }
                if (wants(T::kLitter))
                    out.details.push_back(labelled(strings->get("VIP_LitterTolerance"), band(strings, vip.litter_tolerance, { 15, 25, 40 })));
                if (wants(T::kBreakdowns))
                    out.details.push_back(labelled(strings->get("VIP_BreakdownTolerance"), band(strings, vip.breakdown_tolerance, { 4, 6, 10 })));
                if (wants(T::kAutographs))
                    out.details.push_back(labelled(strings->get("VIP_AutographTolerance"), band(strings, vip.autograph_tolerance, { 150, 300, 500 })));
                if (wants(T::kHappiness))
                    out.details.push_back(labelled(strings->get("VIP_TargetHappiness"), band(strings, vip.target_happiness, { 0.25f, 0.5f, 0.75f })));
                if (wants(T::kDung))
                    out.details.push_back(labelled(strings->get("VIP_DungTolerance"), band(strings, vip.dung_tolerance, { 15, 25, 40 })));
                if (wants(T::kAnimals))
                {
                    // How many of which species, then how many of it the park has now. The species' plural name has
                    // the key of its name with NamePlural in place of Name.
                    std::u16string in_park;
                    if (names->animals_in_park)
                    {
                        in_park = strings->get("VIP_SeeAnimalsCurrent");
                        constexpr std::u16string_view kCount = u"%LEVELCURRENT%";
                        if (const auto at = in_park.find(kCount); at != std::u16string::npos)
                            in_park.replace(at, kCount.size(), ascii(std::format("{}", names->animals_in_park(vip.species))));
                    }
                    const std::string_view key = names->species ? names->species(vip.species) : std::string_view { };
                    std::u16string wanted(strings->get_ignoring_case(key));
                    if (vip.animals_needed >= 2 && key.starts_with("Name_"))
                        if (const std::u16string_view plural = strings->get_ignoring_case(std::format("NamePlural_{}", key.substr(5))); !plural.empty())
                            wanted = plural;
                    if (vip.animals_needed > 0 && !wanted.empty())
                        wanted = ascii(std::format("{} ", vip.animals_needed)) + wanted;
                    out.details.push_back(spaced({ labelled(strings->get("VIP_SeeAnimals"), wanted), in_park }));
                }
                // The game words no excitement for galleries.
                if (wants(T::kGalleries))
                    visits(vip.galleries_needed, { "VIPCondition_WantsToVisit1ViewingGallery", "VIPCondition_WantsToVisit2ViewingGalleries", "VIPCondition_WantsToVisit3ViewingGalleries", "VIPCondition_WantsToVisitXViewingGalleries" });
                return out;
            }
            case ConditionKind::AnimalsOfSpecies:
                out.asked = labelled(naming(species()), target);
                if (c->animals)
                    out.details.emplace_back(strings->get(c->animals->bought_count ? "NumAnimalsOfSpeciesCondition_CountBoughtBredAnimals" : "NumAnimalsOfSpeciesCondition_CountBredAnimals"));
                break;
            case ConditionKind::AnimalSalesProfit:
            case ConditionKind::AnimalsReleased:
                out.asked = labelled(naming(species()), target);
                break;
            case ConditionKind::SceneryItems:
            {
                constexpr std::array<std::string_view, 3> kPlants = { "ObjectFilter_TT_Scenery_Tree", "ObjectFilter_TT_Scenery_Shrub", "ObjectFilter_TT_Scenery_Flower" };
                const bool known = c->classification && *c->classification >= 0 && std::cmp_less(*c->classification, kPlants.size());
                out.asked = labelled(naming(known ? strings->get(kPlants[static_cast<usize>(*c->classification)]) : std::u16string_view { }), target);
                break;
            }
            case ConditionKind::ThemedAttractions:
                out.asked = labelled(naming(c->theme && names->theme ? names->theme(*c->theme) : std::u16string { }), target);
                break;
            default:
                out.asked = name.empty() ? std::u16string(u"-") : labelled(name, target);
                break;
        }
        // When a scenario's own goal is checked: at any time, or held for some months, and from its date when it
        // has one.
        if (c->challenge)
            return out;
        const bool dated = c->has(save::model::ConditionFlag::HasDeadline);
        std::u16string held;
        switch (c->months_to_hold)
        {
            case 0:
                out.details.push_back(dated ? date(strings, c->next_check_time, names->zero_time) : std::u16string(strings->get("ObjectiveCondition_AtAnyTime")));
                return out;
            case 1:
                held = strings->get("ObjectiveCondition_For1Month");
                break;
            case 2:
                held = strings->get("ObjectiveCondition_For2Months");
                break;
            case 3:
                held = strings->get("ObjectiveCondition_For3Months");
                break;
            default:
                held = spaced({ strings->get("ObjectiveCondition_ForManyMonths0"), ascii(std::format("{}", c->months_to_hold)), strings->get("ObjectiveCondition_ForManyMonths1") });
                break;
        }
        if (dated)
            held = spaced({ held, std::u16string(strings->get("ObjectiveCondition_TestedFrom0")) + date(strings, c->next_check_time, names->zero_time) + std::u16string(strings->get("ObjectiveCondition_TestedFrom1")) });
        out.details.push_back(std::move(held));
        return out;
    }

} // namespace rct3::ui::screens::management
