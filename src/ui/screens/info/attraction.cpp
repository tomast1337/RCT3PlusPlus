// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/info/attraction.hpp"

#include "core/types.hpp"
#include "simulation/import_park.hpp"
#include "simulation/park/finance.hpp"
#include "simulation/tuning.hpp"
#include "strings/ascii.hpp"
#include "strings/unicode.hpp"
#include "ui/save_text.hpp"
#include "ui/screens/info/stall_menu.hpp"
#include "ui/thought_text.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <span>
#include <tuple>
#include <utility>

namespace rct3::ui::screens::info
{

    namespace
    {
        constexpr std::string_view kStateClosedIcon = "Attraction_General_Closed";
        constexpr std::string_view kStateTestingIcon = "Attraction_General_Testing";
        constexpr std::string_view kStateOpenIcon = "Attraction_General_Open";

        constexpr std::array<AttractionTabInfo, 5> kCommonTabs { {
            { AttractionTab::View, 0, "Guest_Rides", "AttractionDetails_ViewHelp" },
            { AttractionTab::Finances, 1, "Attraction_Finances", "AttractionDetails_FinanceHelp" },
            { AttractionTab::Thoughts, 2, "Guest_Thoughts", "AttractionDetails_ThoughtsHelp" },
            { AttractionTab::State, 4, kStateClosedIcon, "AttractionDetails_StateChooserHelp" },
            { AttractionTab::Customers, 8, "Attraction_Customers", "AttractionDetails_CustomersHelp" },
        } };
        constexpr std::array<AttractionTabInfo, 4> kRideTabs { {
            { AttractionTab::Vehicles, 3, "Attraction_Vehicles", "AttractionDetails_RideVehiclesHelp" },
            { AttractionTab::Tests, 5, "Attraction_TestResults", "AttractionDetails_RideTestHelp" },
            { AttractionTab::Mode, 6, "Attraction_OpMode", "AttractionDetails_RideOpModeHelp" },
            { AttractionTab::Maintenance, 10, "Attraction_Maintenance", "AttractionDetails_RideMaintenanceHelp" },
        } };
        constexpr std::array<AttractionTabInfo, 2> kTrackTabs { {
            { AttractionTab::Construction, 7, "Attraction_Construction", "AttractionDetails_ConstructionHelp", true },
            { AttractionTab::Graphs, 9, "Attraction_Graphs", "AttractionDetails_GraphsHelp" },
        } };
        constexpr std::array<AttractionTabInfo, 2> kStallTabs { {
            { AttractionTab::Items, 3, "Stall_ItemsIcon", "AttractionDetails_StallItemsHelp" },
            { AttractionTab::Extras, 5, "Stall_ExtrasIcon", "AttractionDetails_StallExtrasHelp" },
        } };

        /// The words of an extra's levels, in the order the save numbers them.
        constexpr std::array<std::string_view, 6> kExtraLevels { "GUITextSymbol_ShopExtraSetting_NotProvided", "GUITextSymbol_ShopExtraSetting_Little", "GUITextSymbol_ShopExtraSetting_Some", "GUITextSymbol_ShopExtraSetting_More", "GUITextSymbol_ShopExtraSetting_Loads", "GUITextSymbol_ShopExtraSetting_GuestChoice" };

        constexpr std::string_view kUnnamed = "TT_AttractionInstance_UnnamedAttraction";
        constexpr char kKeyMark = '#';                 ///< Round a name that is a string's key
        constexpr std::string_view kNumbered = "%ME%"; ///< Before the number of a name made from the kind's
        constexpr std::string_view kNameSuffix = "Name";
        /// Tried between a kind's asset name and kNameSuffix to find the string of its name.
        constexpr std::array<std::string_view, 4> kNameInfixes = { "", "RC", "Stall", "Ride" };
        constexpr std::string_view kStallSuffix = "stall"; ///< Left off a stall's asset name as well

        /// The highest rating each word is used up to, then the word for anything higher.
        constexpr std::array<f32, 6> kRatingSteps = { 2.55f, 5.11f, 7.67f, 10.23f, 12.79f, 30.0f };
        constexpr std::string_view kRatingWord = "RideRating";
        /// Thoughts shown at most, the latest first: as many as the page has room for.
        constexpr usize kThoughtLines = 6;

        constexpr std::array<StateChoice, 3> kStateChoices { {
            { save::model::AttractionState::Open, "Attraction_Button_Open", "Attraction_Button_Open_Disabled", "TT_AttractionDialogIconOpenButton" },
            { save::model::AttractionState::Testing, "Attraction_Button_Testing", "Attraction_Button_Testing_Disabled", "TT_AttractionDialogIconTestingButton" },
            { save::model::AttractionState::Closed, "Attraction_Button_Closed", "Attraction_Button_Closed_Disabled", "TT_AttractionDialogIconClosedButton" },
        } };

        constexpr std::array<std::string_view, 4> kTestSections = { "RideTest_Basic", "RideTest_Speed", "RideTest_Force", "RideTest_Drop" };
        enum class TestSection : u8
        {
            Basic,
            Speed,
            Force,
            Drop,
        };

        constexpr std::array<std::string_view, 16> kModeNames = {
            "RideOpModeDialog_OpModeContinuousCircuit", "RideOpModeDialog_OpModePoweredLaunch", "RideOpModeDialog_OpModeReverseInclinedLaunch", "RideOpModeDialog_OpModeBoat",      "RideOpModeDialog_OpModeRace", "RideOpModeDialog_OpModeShuttle", "RideOpModeDialog_OpModeUpwardsLaunch", "RideOpModeDialog_OpModeFreefallDrop", "RideOpModeDialog_OpModeUpAndDown", "RideOpModeDialog_OpModeMiniGolf", "RideOpModeDialog_OpModeSlide", "RideOpModeDialog_OpModeReverseCableLiftHill",
            "RideOpModeDialog_OpModeWaterTransport",    "RideOpModeDialog_OpModeAquarium",      "RideOpModeDialog_OpModeMultiplePoweredLaunch", "RideOpModeDialog_OpModeLazyRiver",
        };

        /// The inspection intervals in the order of the maintenance page's list, which is the order the save
        /// numbers them in.
        constexpr std::array<std::string_view, 7> kInspectionIntervals = {
            "RideInspectionIntervalEvery10Mins", "RideInspectionIntervalEvery20Mins", "RideInspectionIntervalEvery30Mins", "RideInspectionIntervalEvery45Mins", "RideInspectionIntervalEveryHour", "RideInspectionIntervalEvery2Hours", "RideInspectionIntervalNever",
        };
        /// The loads a train can wait for, in the order of the operating page's list, which is the order the
        /// save numbers them in.
        constexpr std::array<std::string_view, 5> kLoads = { "RideOpModeDialog_FullLoad", "RideOpModeDialog_3_4Load", "RideOpModeDialog_1_2Load", "RideOpModeDialog_1_4Load", "RideOpModeDialog_AnyLoad" };
        /// Our own ranges for the speeds the operating page sets, in metres a second.
        constexpr std::pair<f32, f32> kLaunchSpeeds { 4, 50 };
        constexpr std::pair<f32, f32> kLiftSpeeds { 1.5f, 5.5f };
        constexpr f32 kCheatSpeed = 150; ///< Chosen by eye: past what any train needs, with a speed cheat on
        constexpr i32 kMostTrackCircuits = 20;
        constexpr f32 kMaintenancePageWidth = 440;
        constexpr f32 kModePageWidth = 680;
        constexpr f32 kSpeedWidth = 100;
        constexpr std::string_view kSoldName = "%NAME%";
        constexpr std::string_view kPerHour = "AttractionNumberArea_PerHour"; ///< Its '#' stands for the amount
        /// An attraction's age in years, the last two with a '#' for the number.
        constexpr std::string_view kZeroYears = "ZeroYearsAgo";
        constexpr std::string_view kOneYear = "OneYearAgo";
        constexpr std::string_view kManyYears = "ManyYearsAgo";
        /// A wait in whole minutes by count, each with a '#' for the number; more than four take the last.
        constexpr std::array<std::string_view, 6> kMinutes { "ZeroMinutes", "OneMinute", "TwoMinutes", "ThreeMinutes", "FourMinutes", "ManyMinutes" };
        /// Running costs are charged a week at a time and shown an hour.
        constexpr f64 kWeeksPerHour = units::kHour.value / simulation::park::kWeekSeconds.value;

        using units::kGravity;
        constexpr f32 kKmhPerMs = 3.6f;
        constexpr f32 kMphPerMs = 2.2369363f;
        constexpr f32 kFeetPerMetre = 3.28084f;
        constexpr i32 kSecondsPerMinute = 60;
        using units::kPercent;

        std::u16string ascii(std::string_view s)
        {
            return { s.begin(), s.end() };
        }

        std::u16string text(const StringTable* strings, std::string_view key)
        {
            return std::u16string(strings->get(key));
        }

        std::u16string kind_name(std::string_view symbol, const StringTable* strings)
        {
            const std::string_view base = symbol.substr(0, symbol.find(':'));
            std::vector<std::string_view> bases { base };
            if (base.size() > kStallSuffix.size() && strings::equals_ignoring_case(base.substr(base.size() - kStallSuffix.size()), kStallSuffix))
                bases.push_back(base.substr(0, base.size() - kStallSuffix.size()));
            for (const std::string_view b : bases)
            {
                for (const std::string_view infix : kNameInfixes)
                {
                    if (const auto found = strings->get_ignoring_case(std::format("{}{}{}", b, infix, kNameSuffix)); !found.empty())
                        return std::u16string(found);
                }
            }
            // A viewing gallery is named as the scenery item it is built from.
            if (const auto found = strings->get_ignoring_case(std::format("SceneryItem_{}", base)); !found.empty())
                return std::u16string(found);
            return { };
        }

        std::u16string duration(f32 seconds)
        {
            const auto whole = static_cast<i64>(std::llround(std::max(seconds, 0.0f)));
            return ascii(std::format("{}:{:02}", whole / kSecondsPerMinute, whole % kSecondsPerMinute));
        }

        std::u16string speed(f32 metres_per_second, DistanceUnits units)
        {
            switch (units)
            {
                case DistanceUnits::Imperial:
                    return ascii(std::format("{:.1f} mph", metres_per_second * kMphPerMs));
                case DistanceUnits::SI:
                    return ascii(std::format("{:.1f} m/s", metres_per_second));
                case DistanceUnits::Metric:
                    break;
            }
            return ascii(std::format("{:.1f} km/h", metres_per_second * kKmhPerMs));
        }

        std::u16string rating(f32 value, const StringTable* strings)
        {
            return ascii(std::format("{:.2f} (", value)) + rating_word(value, strings) + u")";
        }

        std::u16string force(f32 acceleration)
        {
            return ascii(std::format("{:.2f} g", acceleration / kGravity.value));
        }

        std::u16string percent(f32 value)
        {
            return ascii(std::format("{} %", std::lround(value)));
        }

        std::u16string status(const save::model::AttractionCommon* a, const StringTable* strings, Breakdowns breakdowns)
        {
            if (breakdowns == Breakdowns::Shown && a->repair_status != save::model::RepairStatus::Fine && a->repair_status != save::model::RepairStatus::AwaitingBreakdown)
                return text(strings, "AttractionStatusBrokenDown");
            switch (a->state)
            {
                case save::model::AttractionState::Open:
                    return text(strings, "AttractionStatusOpen");
                case save::model::AttractionState::Testing:
                    return text(strings, "AttractionStatusTesting");
                case save::model::AttractionState::Closed:
                    break;
            }
            return text(strings, "AttractionStatusClosed");
        }

        std::u16string breakdown(save::model::BreakdownKind kind, const StringTable* strings)
        {
            const std::string_view key = breakdown_key(kind);
            return key.empty() ? std::u16string { } : text(strings, key);
        }

        void add(InfoPage* page, const StringTable* strings, std::string_view label, std::u16string value)
        {
            page->lines.push_back({ text(strings, label), std::move(value), false, std::string(label) });
        }

        /// A line sharing its row with the next such line.
        void add_half(InfoPage* page, const StringTable* strings, std::string_view label, std::u16string value)
        {
            page->lines.push_back({ text(strings, label), std::move(value), true, std::string(label) });
        }

        std::u16string missing()
        {
            return std::u16string(kMissingValue);
        }

        std::u16string count(i64 n)
        {
            return ascii(std::to_string(n));
        }

        /// `words` with its number mark standing for `n`.
        std::u16string with_number(std::u16string words, i64 n)
        {
            if (const auto at = words.find(u"%NUMBER%"); at != std::u16string::npos)
                words.replace(at, std::u16string_view(u"%NUMBER%").size(), count(n));
            return words;
        }

        /// `text` with `mark` in it replaced by `with`.
        std::u16string filled(std::u16string text, std::u16string_view mark, std::u16string_view with)
        {
            if (const auto at = text.find(mark); at != std::u16string::npos)
                text.replace(at, mark.size(), with);
            return text;
        }

        /// The pots of the attraction's colours, when it has any.
        void paints(InfoPage* page, const AttractionFacts* f, const StringTable* strings)
        {
            if (f->colours.empty())
                return;
            InfoControl c;
            c.id = control_id(AttractionControl::Colours);
            c.name = "AttractionVehicleDialogHelpPaintAttraction";
            c.kind = InfoControlKind::Paint;
            c.label = text(strings, "AttractionVehicleDialogHelpPaintAttraction");
            c.paints = f->colours;
            page->controls.push_back(std::move(c));
        }

        InfoControl price(i32 id, std::string name, std::u16string label, i64 value, i32 most, i32 step = kPriceStep)
        {
            InfoControl c;
            c.id = id;
            c.name = std::move(name);
            c.kind = InfoControlKind::Number;
            c.label = std::move(label);
            c.value = static_cast<i32>(std::clamp<i64>(value, 0, most));
            c.maximum = most;
            c.step = step;
            c.decimals = 2;
            return c;
        }

        /// `value` an hour, in the game's words for it.
        std::u16string per_hour(const StringTable* strings, std::u16string value)
        {
            const std::u16string words = text(strings, kPerHour);
            return words.empty() ? value : filled(words, u"#", value);
        }

        void finances(InfoPage* page, const AttractionFacts* f, const StringTable* strings, const InfoUnits* units)
        {
            const save::model::AttractionCommon& a = *f->common;
            // Projected an hour: what it takes at the rate the running park measures, less its running cost, which
            // is charged a week at a time. Income, cost and profit, then the total under them.
            const auto hourly = [&](units::Money m) { return per_hour(strings, money_text(&units->currency, m)); };
            const units::Money running { std::llround(static_cast<f64>(a.running_cost.value) * kWeeksPerHour) };
            // As the game lays them out for every kind: the price (or a gap where it would be), the three projections, a
            // gap, the total. Mechanics inspect for their wages alone, so no line costs an inspection.
            add(page, strings, "AttractionFinancesDialogLabel_Income", f->takings ? hourly(f->takings->income_per_hour) : missing());
            add(page, strings, "AttractionFinancesDialogLabel_RunningCost", hourly(running));
            add(page, strings, "AttractionFinancesDialogLabel_Profit", f->takings ? hourly(f->takings->income_per_hour - running) : missing());
            page->lines.push_back({ });
            add(page, strings, "AttractionFinancesDialogLabel_TotalProfit", money_text(&units->currency, a.total_profit + (f->takings ? f->takings->income : units::Money { })));
            if (f->ride == nullptr)
            {
                page->lines.insert(page->lines.begin(), InfoLine { });
                return;
            }
            // A park with free rides says so in place of the price on its rides and galleries; its facilities still charge.
            if (f->free_rides && f->ride->kind != save::model::RideKind::Special)
            {
                page->lines.insert(page->lines.begin(), { text(strings, "FinancialSummary_FreeRides"), { }, false, "FinancialSummary_FreeRides" });
                return;
            }
            page->controls.push_back(price(control_id(AttractionControl::Price), "AttractionFinancesDialogLabel_AdmissionPrice", text(strings, "AttractionFinancesDialogLabel_AdmissionPrice"), f->ride->ticket_price.value, f->ride->kind != save::model::RideKind::Special ? kMostRidePrice : kMostPrice));
            // The price over the sums, as the player sets it first.
            page->controls_after = 0;
        }

        /// What `kinds` knows of the carried item or extra `symbol`, matched in any case.
        const park::CarriedKind* carried(std::span<const park::CarriedKind> kinds, std::string_view symbol)
        {
            const auto found = std::ranges::find_if(kinds, [&](const park::CarriedKind& k) { return strings::equals_ignoring_case(k.symbol, symbol); });
            return found == kinds.end() ? nullptr : &*found;
        }

        /// An item's name: as the player named it, else after what it is.
        std::u16string item_name(const save::model::StallItem* item, const save::model::Stall* stall, const StringTable* strings, std::span<const park::CarriedKind> kinds)
        {
            if (!item->name.starts_with(kNumbered) && !item->name.empty())
                return strings::to_utf16(item->name);
            const park::CarriedKind* k = carried(kinds, item->kind_symbol);
            if (k == nullptr || !strings->contains(k->name_text))
                return kind_name(stall->base.symbol, strings);
            return text(strings, k->name_text) + strings::to_utf16(std::string_view(item->name).substr(std::min(item->name.size(), kNumbered.size())));
        }

        void customers(InfoPage* page, const AttractionFacts* f, const StringTable* strings)
        {
            const save::model::AttractionCommon& a = *f->common;
            // Customers an hour: a running ride's as its trains or goes leave, else as the park measures it taking
            // them. A park not running shows none.
            const bool measured = f->flow && f->flow->per_hour > 0;
            const std::optional<f32> rate = measured ? std::optional(f->flow->per_hour) : f->takings ? std::optional(f->takings->customers_per_hour) : std::nullopt;
            add(page, strings, "AttractionCustomersDialogLabel_Customers", rate ? per_hour(strings, count(std::lround(*rate))) : missing());
            // The rest in the game's order, the short ones two to a row so that all of it is in sight on the strip (the
            // game has one to a row in a taller one). Both kept as whole percents, as the management lists show them.
            add_half(page, strings, "AttractionCustomersDialogLabel_Popularity", percent(a.popularity));
            add_half(page, strings, "AttractionCustomersDialogLabel_Satisfaction", percent(a.satisfaction));
            const bool queued = f->ride && !f->ride->stations.empty();
            if (queued)
            {
                f32 longest = 0;
                for (const save::model::Station& s : f->ride->stations)
                    longest = std::max(longest, s.queue_time.value);
                // Running, the wait the queue now has at the rate it takes riders, by its goes or else by what it takes
                // (a flat ride's goes are slow to be measured); till either is, the wait the park was saved with, if
                // any, else unknown.
                const f32 taking = rate.value_or(0);
                const bool unknown = f->flow && taking <= 0 && f->flow->queued > 0 && longest <= 0;
                if (f->flow && (taking > 0 || f->flow->queued == 0))
                    longest = taking > 0 ? static_cast<f32>(f->flow->queued) * units::kHour.value / taking : 0;
                const i64 minutes = std::llround(std::max(longest, 0.0f) / kSecondsPerMinute);
                add_half(page, strings, "AttractionCustomersDialogLabel_QueueTime", unknown ? missing() : filled(text(strings, kMinutes[static_cast<usize>(std::min<i64>(minutes, kMinutes.size() - 1))]), u"#", count(minutes)));
            }
            add_half(page, strings, "AttractionCustomersDialogLabel_TotalCustomers", count(a.total_guests + (f->takings ? f->takings->customers : 0)));
            // The guests who like it best of all rides, as a saved park counts them.
            if (queued)
                add(page, strings, "AttractionCustomersDialogLabel_FavouriteRide", guests_text(strings, static_cast<i32>(std::ranges::count(f->guests, a.id, [](const save::model::Guest& g) { return g.favourite_ride.id; }))));
            add(page, strings, "AttractionCustomersDialogLabel_AgeYears", f->now ? age_text(*f->now, a.build_time, strings) : missing());
            // A gallery is as exciting as the enclosure it looks into.
            if (f->ride && f->ride->kind == save::model::RideKind::Gallery)
                add(page, strings, "AttractionResultsDialogLabel_Excitement", f->ride->assessment.valid ? rating(f->ride->assessment.excitement, strings) : missing());
            if (f->stall == nullptr)
                return;
            const std::u16string sold = text(strings, "AttractionCustomersDialogLabel_Sold");
            for (const save::model::StallItem& item : f->stall->items)
            {
                std::u16string label = sold;
                if (const auto at = label.find(ascii(kSoldName)); at != std::u16string::npos)
                    label.replace(at, kSoldName.size(), item_name(&item, f->stall, strings, f->carried));
                page->lines.push_back({ std::move(label), count(item.total_sold), true });
            }
        }

        void tests(InfoPage* page, const AttractionFacts* f, usize section, const StringTable* strings, const InfoUnits* units)
        {
            const save::model::Ride& ride = *f->ride;
            // Results go past the basic ones only for rides that run along a track and are measured over a lap.
            if (ride.kind == save::model::RideKind::Tracked && !f->rated_without_lap)
            {
                for (const std::string_view key : kTestSections)
                    page->sections.push_back(text(strings, key));
                page->section = std::min(section, kTestSections.size() - 1);
                page->section_list = true;
            }
            const auto shown = static_cast<TestSection>(page->section);
            if (shown != TestSection::Basic)
            {
                const auto& lap = ride.stats.last_lap;
                if (!lap || !lap->valid)
                {
                    page->note = text(strings, "AttractionResultsDialogLabel_NoTestResults");
                    return;
                }
                switch (shown)
                {
                    case TestSection::Speed:
                        add(page, strings, "AttractionResultsDialogLabel_MaxSpeed", speed(lap->max_speed, units->distance));
                        add(page, strings, "AttractionResultsDialogLabel_AverageSpeed", speed(lap->average_speed, units->distance));
                        add(page, strings, "AttractionResultsDialogLabel_RideTime", duration(lap->ride_time.value));
                        add(page, strings, "AttractionResultsDialogLabel_RideLength", distance_text(lap->ride_length.value, units->distance));
                        break;
                    case TestSection::Force:
                        add(page, strings, "AttractionResultsDialogLabel_MaxPositiveVerticalG", force(lap->max_positive_vertical));
                        add(page, strings, "AttractionResultsDialogLabel_MaxNegativeVerticalG", force(lap->max_negative_vertical));
                        add(page, strings, "AttractionResultsDialogLabel_MaxLateralG", force(lap->max_lateral));
                        break;
                    case TestSection::Drop:
                        add(page, strings, "AttractionResultsDialogLabel_TotalAirTime", duration(lap->air_time.value));
                        add(page, strings, "AttractionResultsDialogLabel_NumberOfDrops", ascii(std::to_string(lap->drop_count)));
                        add(page, strings, "AttractionResultsDialogLabel_HighestDropHeight", distance_text(lap->highest_drop.value, units->distance));
                        add(page, strings, "AttractionResultsDialogLabel_NumberOfInversion", ascii(std::to_string(lap->inversion_count)));
                        break;
                    case TestSection::Basic:
                        break;
                }
                return;
            }
            if (!ride.assessment.valid)
                page->note = text(strings, "AttractionResultsDialogLabel_NotAssessed");
            else
            {
                add(page, strings, "AttractionResultsDialogLabel_Excitement", rating(ride.assessment.excitement, strings));
                add(page, strings, "AttractionResultsDialogLabel_Intensity", rating(ride.assessment.intensity, strings));
                add(page, strings, "AttractionResultsDialogLabel_Nausea", rating(ride.assessment.nausea, strings));
                // Ours, under the game's three ratings.
                if (const GuestsSuited s = guests_suited(ride.assessment.intensity, f->guests); s.in_park > 0)
                    add(page, strings, "Rct3pp_GuestsSuited", ascii(std::format("{} / {}", s.suited, s.in_park)));
            }
        }

        void vehicles(InfoPage* page, const AttractionFacts* f, const StringTable* strings)
        {
            const save::model::Ride& ride = *f->ride;
            // The kind of car it runs, else the kind of ride it is.
            if (!ride.trains.empty())
            {
                const std::string_view train = ride.trains.front().symbol;
                page->heading = std::u16string(strings->get_ignoring_case(std::format("{}CarName", train.substr(0, train.find(':')))));
            }
            if (page->heading.empty())
                page->heading = kind_name(ride.base.symbol, strings);
            // A tracked ride's seats in a car, from its first car's; a flat ride's how many it takes each go.
            const auto per_car = std::ranges::count_if(ride.seats, [](const auto& s) { return s.train == 0 && s.car == 0; });
            std::u16string capacity = missing();
            if (ride.kind == save::model::RideKind::Tracked && f->carless)
                capacity = text(strings, "Cash_Unlimited");
            else if (ride.kind == save::model::RideKind::Tracked && per_car > 0)
                capacity = with_number(text(strings, "AttractionVehicleDialogLabelPassengersPerCar"), per_car);
            else if (f->flow)
                capacity = with_number(text(strings, "AttractionVehicleDialogLabelPassengersPerRide"), static_cast<i64>(f->flow->seats));
            add(page, strings, "AttractionVehicleDialogLabelCapacity", capacity);
            if (ride.kind == save::model::RideKind::Tracked && !ride.trains.empty())
            {
                // Number boxes, greyed while the ride is open: then its trains stay as they are.
                const auto number = [&](AttractionControl id, std::string_view key, i32 value, i32 fewest, i32 most) {
                    InfoControl c;
                    c.id = control_id(id);
                    c.name = key;
                    c.label = text(strings, key);
                    c.minimum = fewest;
                    c.maximum = std::max(most, fewest);
                    c.value = std::clamp(value, c.minimum, c.maximum);
                    c.enabled = f->trains && c.minimum < c.maximum;
                    page->controls.push_back(std::move(c));
                };
                const i32 trains = static_cast<i32>(ride.trains.size());
                // Passenger cars, without the links between them. A kind of single cars has only its count of them.
                const i32 cars = ride.cars_per_train > 0 ? *ride.cars_per_train : static_cast<i32>(ride.trains.front().cars.size());
                if (!f->single_car)
                    number(AttractionControl::Cars, "AttractionVehicleDialogLabelNumCars", cars, f->trains ? f->trains->fewest_cars : cars, f->trains ? f->trains->most_cars : cars);
                number(AttractionControl::Trains, f->single_car ? "AttractionVehicleDialogLabelNumberOfCars" : "AttractionVehicleDialogLabelNumTrains", trains, f->trains ? 1 : trains, f->trains ? f->trains->most_trains : trains);
            }
            // The colours: the attraction's pots, or a tracked ride's row of the track's, its tunnel lights', the car
            // button and its cars', as the game lays them out.
            const usize first_colour = page->controls.size();
            paints(page, f, strings);
            if (ride.kind != save::model::RideKind::Tracked)
                return;
            if (page->controls.size() > first_colour)
            {
                page->controls.back().help = text(strings, "AttractionVehicleDialogHelpPaintTrack");
                // Beside the track's pots, a button to bring every piece back to the colours they show.
                InfoControl all;
                all.id = control_id(AttractionControl::PaintAll);
                all.name = "AttractionVehicleDialogHelpPaintAll";
                all.kind = InfoControlKind::Button;
                all.icon = "Attraction_Colour";
                all.help = text(strings, all.name);
                page->controls.push_back(std::move(all));
            }
            const auto pots = [&](AttractionControl id, std::string_view help, std::vector<usize> colours) {
                InfoControl c;
                c.id = control_id(id);
                c.name = help;
                c.kind = InfoControlKind::Paint;
                c.help = text(strings, help);
                c.paints = std::move(colours);
                page->controls.push_back(std::move(c));
            };
            // shortcut: the colour is kept, but no lights are drawn in tunnels yet; light them with this colour when
            // tunnels get lights.
            if (ride.track)
                pots(AttractionControl::TunnelLights, "AttractionVehicleDialogHelpLightTunnels", { static_cast<usize>(ride.track->tunnel_light) });
            if (!ride.trains.empty())
            {
                InfoControl kind;
                kind.id = control_id(AttractionControl::CarKind);
                kind.name = "Ride_Coaster";
                kind.kind = InfoControlKind::Button;
                kind.icon = "Ride_Coaster";
                kind.help = text(strings, "AttractionVehicleDialogChangeCarType");
                kind.enabled = f->other_cars;
                page->controls.push_back(std::move(kind));
                pots(AttractionControl::CarColours, "AttractionVehicleDialogHelpPaintCars", { ride.car_colours.begin(), ride.car_colours.end() });
            }
            // One row of buttons, each told apart by its help.
            for (usize i = first_colour; i < page->controls.size(); ++i)
            {
                page->controls[i].beside = i > first_colour;
                page->controls[i].label.clear();
            }
        }

        InfoControl tick(AttractionControl id, std::string_view name, std::u16string label, bool on)
        {
            InfoControl c;
            c.id = control_id(id);
            c.name = name;
            c.kind = InfoControlKind::Tick;
            c.label = std::move(label);
            c.value = on ? 1 : 0;
            return c;
        }

        /// A waiting time: its tick, and its seconds beside it while ticked.
        void wait_controls(InfoPage* page, AttractionControl on, AttractionControl seconds, std::string_view key, const StringTable* strings, std::optional<i32> value, i32 column)
        {
            InfoControl t = tick(on, key, text(strings, key), value.has_value());
            t.column = column;
            page->controls.push_back(std::move(t));
            InfoControl c;
            c.id = control_id(seconds);
            c.name = std::format("{}_seconds", key);
            c.kind = InfoControlKind::Number;
            c.value = value.value_or(0);
            c.maximum = kMostWait;
            c.step = kWaitStep;
            c.enabled = value >= 0;
            c.column = column;
            c.beside = true;
            c.width = kSpeedWidth;
            const std::u16string seconds_words = text(strings, "ManySeconds");
            c.text = seconds_words.substr(std::min(seconds_words.find(u'#') + 1, seconds_words.size()));
            page->controls.push_back(std::move(c));
        }

        /// A show ride's show, one section for each place in it and one more to add a trick at the end.
        void show(InfoPage* page, const save::model::RideShow* show, usize section, const StringTable* strings)
        {
            f32 seconds = 0;
            for (const u32 t : show->order)
                seconds += show->tricks.at(t).seconds;
            for (usize i = 0; i < show->order.size(); ++i)
                page->sections.push_back(ascii(std::to_string(i + 1)));
            page->sections.push_back(u"+");
            page->section = std::min(section, show->order.size());
            add(page, strings, "FireworkMaster_Timeline_TT", duration(seconds));
            const bool adding = page->section == show->order.size();
            const std::vector<u32> offers = show_offers(show);
            InfoControl c;
            c.id = control_id(AttractionControl::ShowTrick);
            c.name = "FireworkMaster_ClickToAdd_TT";
            c.kind = InfoControlKind::Choice;
            c.label = adding ? text(strings, "FireworkMaster_ClickToAdd_TT") : duration(show->tricks.at(show->order[page->section]).seconds);
            for (const u32 t : offers)
                c.items.push_back(text(strings, show->tricks[t].name));
            const auto at = adding ? offers.end() : std::ranges::find(offers, show->order[page->section]);
            c.value = at == offers.end() ? -1 : static_cast<i32>(at - offers.begin());
            page->controls.push_back(std::move(c));
            if (adding)
                return;
            InfoControl del;
            del.id = control_id(AttractionControl::ShowDelete);
            del.name = "PathEditor_Delete";
            del.kind = InfoControlKind::Button;
            del.text = text(strings, "PathEditor_Delete");
            del.enabled = show->order.size() > 1; // A show keeps one trick at least
            page->controls.push_back(std::move(del));
        }

        /// What a go or a train waits for before it leaves: a share of its seats filled, at least and at most so long.
        void load_controls(InfoPage* page, const save::model::OperatingOptions* o, const StringTable* strings, i32 column)
        {
            InfoControl wait;
            wait.id = control_id(AttractionControl::WaitFor);
            wait.name = "RideOpModeDialog_WaitFor";
            wait.kind = InfoControlKind::Choice;
            wait.label = text(strings, "RideOpModeDialog_WaitFor");
            for (const std::string_view key : kLoads)
                wait.items.push_back(text(strings, key));
            wait.value = o->wait_for_load >= 0 && std::cmp_less(o->wait_for_load, kLoads.size()) ? o->wait_for_load : -1;
            wait.column = column;
            page->controls.push_back(std::move(wait));
            wait_controls(page, AttractionControl::MinWaitOn, AttractionControl::MinWait, "RideOpModeDialog_MinWaitTime", strings, o->min_wait, column);
            wait_controls(page, AttractionControl::MaxWaitOn, AttractionControl::MaxWait, "RideOpModeDialog_MaxWaitTime", strings, o->max_wait, column);
        }

        void mode(InfoPage* page, const save::model::Ride* ride, const AttractionFacts* f, const StringTable* strings, const InfoUnits* units)
        {
            const auto m = static_cast<usize>(ride->mode);
            if (ride->kind != save::model::RideKind::Tracked)
            {
                // A flat ride, as the game lays it out: what a go waits for, then how many times round it runs.
                if (ride->kind == save::model::RideKind::Flat)
                {
                    load_controls(page, &ride->options, strings, 0);
                    InfoControl c;
                    c.id = control_id(AttractionControl::Circuits);
                    c.name = "RideOpModeDialog_NumCircuits";
                    c.label = text(strings, "RideOpModeDialog_NumCircuits");
                    c.value = std::clamp(ride->loop_count, 1, kMostCircuits);
                    c.minimum = 1;
                    c.maximum = kMostCircuits;
                    page->controls.push_back(std::move(c));
                }
                else if (m < kModeNames.size())
                    page->heading = text(strings, kModeNames[m]);
                return;
            }
            // Two columns, as the game lays them out: how it runs on the left, when its trains leave on the right.
            const save::model::OperatingOptions& o = ride->options;
            page->width = kModePageWidth;
            InfoControl list;
            list.id = control_id(AttractionControl::Mode);
            list.name = "RideOpModeDialog_Mode";
            list.kind = InfoControlKind::Choice;
            // The modes its kind allows, changed only while it is not open, as in the game.
            const std::vector<save::model::OperatingMode> offers = mode_offers(f->modes, ride->mode);
            for (const save::model::OperatingMode offer : offers)
                list.items.push_back(text(strings, kModeNames[static_cast<usize>(offer)]));
            const auto picked = std::ranges::find(offers, ride->mode);
            list.value = picked == offers.end() ? -1 : static_cast<i32>(picked - offers.begin());
            list.enabled = offers.size() > 1 && ride->base.state != save::model::AttractionState::Open;
            if (offers.size() > 1 && !list.enabled)
                list.help = filled(text(strings, "CannotMakeChangeWhileAttractionOpen"), u"%NAME%", attraction_name(&ride->base, strings));
            page->controls.push_back(std::move(list));
            const auto left_tick = [&](AttractionControl id, std::string_view key, bool on, std::string_view help = { }) {
                InfoControl c = tick(id, key, text(strings, key), on);
                c.help = help.empty() ? std::u16string { } : text(strings, help);
                page->controls.push_back(std::move(c));
            };
            left_tick(AttractionControl::BlockSection, "RideOpModeDialog_BlockSection", o.block_sectioned);
            using enum save::model::OperatingMode;
            const bool launched = ride->mode == PoweredLaunch || ride->mode == ReverseInclinedLaunch || ride->mode == UpwardsLaunch || ride->mode == MultiplePoweredLaunch;
            if (launched || o.lift_speed.value > 0)
            {
                // In hundredths of the player's unit, over a range of our own.
                const f32 scale = speed_scale(units->distance) * 100;
                auto [low, high, step] = launched ? std::tuple { kLaunchSpeeds.first, kLaunchSpeeds.second, 1.0f } : std::tuple { kLiftSpeeds.first, kLiftSpeeds.second, 0.1f };
                if (f->any_speed)
                {
                    low = step;
                    high = kCheatSpeed;
                }
                const std::string_view key = launched ? "RideOpModeDialog_LaunchSpeed" : "RideOpModeDialog_LiftChainSpeed";
                InfoControl c;
                c.id = control_id(launched ? AttractionControl::LaunchSpeed : AttractionControl::LiftSpeed);
                c.name = key;
                c.label = text(strings, key);
                c.minimum = static_cast<i32>(std::lround(low * scale));
                c.maximum = static_cast<i32>(std::lround(high * scale));
                c.value = static_cast<i32>(std::lround((launched ? o.launch_speed : o.lift_speed).value * scale));
                c.step = static_cast<i32>(std::lround(step * 100));
                c.decimals = 2;
                c.text = std::u16string(u" ") + std::u16string(speed_unit(units->distance));
                c.width = kSpeedWidth;
                page->controls.push_back(std::move(c));
            }
            InfoControl laps;
            laps.id = control_id(AttractionControl::Circuits);
            laps.name = "RideOpModeDialog_NumCircuits";
            laps.label = text(strings, laps.name);
            laps.value = std::clamp(ride->loop_count, 1, kMostTrackCircuits);
            laps.minimum = 1;
            laps.maximum = kMostTrackCircuits;
            page->controls.push_back(std::move(laps));
            left_tick(AttractionControl::SyncStations, "RideOpModeDialog_SyncStations", o.sync_trains, "RideOpModeDialog_SyncStations_Tooltip");

            load_controls(page, &o, strings, 1);
            // shortcut: offered on pool rides, which parks keep it set on, and on any ride a park set it on; offer it on
            // every kind the game does once that list is known.
            if (f->pool_ride || o.departure_interval)
                wait_controls(page, AttractionControl::DepartureIntervalOn, AttractionControl::DepartureInterval, "RideOpModeDialog_DepartureInterval", strings, o.departure_interval, 1);
            for (const auto& [id, key, on, help] : { std::tuple { AttractionControl::LeaveOnArrival, "RideOpModeDialog_LeaveIfAnotherArrives", o.leave_if_other_train_enters_station, "RideOpModeDialog_LeaveIfAnotherArrives_Tooltip" }, std::tuple { AttractionControl::LowFriction, "RideOpModeDialog_LowFriction", f->low_friction, "RideOpModeDialog_LowFriction_TT" } })
            {
                InfoControl c = tick(id, key, text(strings, key), on);
                c.help = text(strings, help);
                c.column = 1;
                page->controls.push_back(std::move(c));
            }
        }

        void graphs(InfoPage* page, const save::model::Ride* ride, u8 shown, std::optional<usize> lap_to_go, const StringTable* strings, const InfoUnits* units)
        {
            const save::model::RideGraphs& g = ride->graphs;
            if (g.speed.empty() && g.altitude.empty() && g.vertical_g.empty() && g.lateral_g.empty())
            {
                page->note = text(strings, "AttractionResultsDialogLabel_NoTestResults");
                return;
            }
            // In the player's units: speeds as they set them, heights in metres or feet, forces in g.
            const bool feet = units->distance == DistanceUnits::Imperial;
            const std::u16string speed_words = std::u16string(speed_unit(units->distance));
            const std::array<std::tuple<std::string_view, const std::vector<f32>*, f32, std::u16string, AttractionControl>, 4> all { {
                { "Graph_Speed", &g.speed, speed_scale(units->distance), speed_words, AttractionControl::SpeedSeries },
                { "Graph_Altitude", &g.altitude, feet ? kFeetPerMetre : 1.0f, feet ? u"ft" : u"m", AttractionControl::AltitudeSeries },
                { "Graph_VerticalG", &g.vertical_g, 1 / kGravity.value, u"g", AttractionControl::VerticalSeries },
                { "Graph_LateralG", &g.lateral_g, 1 / kGravity.value, u"g", AttractionControl::LateralSeries },
            } };
            std::array<InfoControl, 4> ticks;
            for (usize i = 0; i < all.size(); ++i)
            {
                const auto& [key, values, scale, unit, id] = all[i];
                // Saved newest first; drawn oldest first.
                InfoSeries series { .name = text(strings, key), .values = { values->rbegin(), values->rend() }, .key = std::string(key), .shown = (shown >> i & 1) != 0 };
                for (f32& v : series.values)
                    v *= scale;
                series.full = widgets::full_scale(series.values);
                series.centred = std::ranges::any_of(series.values, [](f32 v) { return v < 0; });
                // The numbers up the left follow the first series shown; whole numbers on a scale of ten or more.
                if (series.shown && page->graph_axis.empty() && !series.values.empty())
                    for (const f32 v : widgets::axis_values(series.full, series.centred))
                        page->graph_axis.push_back(ascii(series.full >= 10 ? std::format("{:.0f} ", v) : std::format("{:.1f} ", v)) + unit);
                ticks[i] = tick(id, key, series.name, series.shown);
                ticks[i].series = i;
                ticks[i].column = i < 2 ? 0 : 1; // Speed and altitude down the left, the forces down the right
                page->graph.push_back(std::move(series));
            }
            // In each column by name, as the game lists them: altitude over speed, lateral over vertical.
            for (const usize i : { 1, 0, 3, 2 })
                page->controls.push_back(std::move(ticks[i]));
            // With none ticked, the left holds no numbers but the names still go to the ticks.
            if (page->graph_axis.empty())
                page->graph_axis.assign(widgets::axis_values(1, false).size(), std::u16string { });
            // A mark each second of the lap, and every five the time from the graph's start.
            // shortcut: a saved graph that kept only the end of a long lap is timed from where it starts; time it
            // from the lap's start once the save's count of the lap's samples is read.
            const usize samples = std::ranges::max({ g.speed.size(), g.altitude.size(), g.vertical_g.size(), g.lateral_g.size() });
            for (usize at = 0; at < samples; at += save::model::kGraphSamplesPerSecond)
            {
                const usize second = at / save::model::kGraphSamplesPerSecond;
                page->graph_ticks.push_back({ static_cast<f32>(samples - 1 - at), second % 5 == 0 ? ascii(std::format("{}:{:02}", second / 60, second % 60)) : std::u16string { } });
            }
            page->graph_now = graph_marker(ride, lap_to_go);
        }

        void maintenance(InfoPage* page, const save::model::Ride* ride, const StringTable* strings)
        {
            // Reliability on a green bar, down time on a red one.
            add(page, strings, "RideMaintenanceDialogLabel_Reliability", percent(ride->breakdown.reliability));
            page->lines.back().bar = ride->breakdown.reliability / kPercent;
            add(page, strings, "RideMaintenanceDialogLabel_DownTime", percent(ride->breakdown.downtime_percent()));
            page->lines.back().bar = ride->breakdown.downtime_percent() / kPercent;
            page->lines.back().bar_colour = hex("#d04030");
            page->width = kMaintenancePageWidth;
            // The interval's list under the bars, how long since and what last broke under it.
            page->controls_after = 2;
            const auto since = ride->base.time_since_inspection;
            add(page, strings, "RideMaintenanceDialogLabel_TimeSinceLastInspection", !since ? std::u16string(u"-") : ascii(std::to_string(std::lround(since->value / kSecondsPerMinute))));
            add(page, strings, "RideMaintenanceDialogLabel_LastBreakdownType", breakdown(ride->breakdown.last, strings));
            InfoControl c;
            c.id = control_id(AttractionControl::Inspection);
            c.name = "RideMaintenanceDialogLabel_Inspection";
            c.kind = InfoControlKind::Choice;
            c.label = text(strings, "RideMaintenanceDialogLabel_Inspection");
            for (const std::string_view key : kInspectionIntervals)
                c.items.push_back(text(strings, key));
            const i32 interval = ride->breakdown.inspection_interval;
            c.value = interval >= 0 && std::cmp_less(interval, kInspectionIntervals.size()) ? interval : -1;
            page->controls.push_back(std::move(c));
            InfoControl mechanic;
            mechanic.id = control_id(AttractionControl::Mechanic);
            mechanic.name = "Staff_JobIsMechanicIcon";
            mechanic.kind = InfoControlKind::Button;
            mechanic.icon = "Staff_JobIsMechanicIcon";
            mechanic.help = text(strings, "TT_RideMaintenanceDialog_MechanicButton");
            mechanic.beside = true;
            page->controls.push_back(std::move(mechanic));
        }

        /// A viewing gallery's page for the fence of the enclosure it looks into, laid out as a ride's maintenance
        /// page: how reliable and how whole the fence is, how often it is looked over and since when, and a call for a
        /// mechanic.
        void fence_maintenance(InfoPage* page, const AttractionFacts::Fence* fence, const StringTable* strings)
        {
            const simulation::FenceCare& care = fence->care;
            add(page, strings, "EnclosureMaintenanceDialogLabel_Stability", percent(care.reliability.value * kPercent));
            page->lines.back().bar = care.reliability.value;
            add(page, strings, "EnclosureMaintenanceDialogLabel_Condition", percent(fence->condition.value * kPercent));
            page->lines.back().bar = fence->condition.value;
            page->width = kMaintenancePageWidth;
            page->controls_after = 2;
            const auto minutes = [](units::Seconds s) { return ascii(std::to_string(std::lround(s.value / kSecondsPerMinute))); };
            add(page, strings, "EnclosureMaintenanceDialogLabel_TimeSinceLastInspection", minutes(care.since_inspection));
            add(page, strings, "EnclosureMaintenanceDialogLabel_TimeSinceLastBreakdown", care.since_breakdown ? minutes(*care.since_breakdown) : text(strings, "RideInspectionIntervalNever"));
            InfoControl c;
            c.id = control_id(AttractionControl::Inspection);
            c.name = "RideMaintenanceDialogLabel_Inspection";
            c.kind = InfoControlKind::Choice;
            c.label = text(strings, "RideMaintenanceDialogLabel_Inspection");
            for (const std::string_view key : kInspectionIntervals)
                c.items.push_back(text(strings, key));
            c.value = care.inspect_every < kInspectionIntervals.size() ? static_cast<i32>(care.inspect_every) : -1;
            page->controls.push_back(std::move(c));
            InfoControl mechanic;
            mechanic.id = control_id(AttractionControl::Mechanic);
            mechanic.name = "Staff_JobIsMechanicIcon";
            mechanic.kind = InfoControlKind::Button;
            mechanic.icon = "Staff_JobIsMechanicIcon";
            mechanic.help = text(strings, "TT_RideMaintenanceDialog_MechanicButton");
            mechanic.beside = true;
            page->controls.push_back(std::move(mechanic));
        }

        /// A carried item's or an extra's name as its symbol gives it, as `MedBurger` for `MedBurger:cid`.
        // shortcut: not the name its own overlay's text gives, upgrade once carried items' overlays are read.
        std::u16string symbol_name(std::string_view symbol)
        {
            return symbol.empty() ? missing() : strings::to_utf16(symbol.substr(0, symbol.find(':')));
        }

        void items(InfoPage* page, const AttractionFacts* f, const StringTable* strings, const InfoUnits* units)
        {
            const save::model::Stall& stall = *f->stall;
            const auto name_of = [&](std::span<const park::CarriedKind> kinds, std::string_view symbol) {
                const park::CarriedKind* k = carried(kinds, symbol);
                return k != nullptr && strings->contains(k->name_text) ? text(strings, k->name_text) : symbol_name(symbol);
            };
            const auto icon_of = [&](std::span<const park::CarriedKind> kinds, std::string_view symbol) {
                const park::CarriedKind* k = carried(kinds, symbol);
                return k != nullptr ? k->icon : std::string { };
            };
            StallMenuView m;
            m.sync = stall.sync;
            m.sync_help = text(strings, "Stall_Synchronize");
            m.bin_help = text(strings, "StallItemsWindow_TrashCan");
            m.handle_help = text(strings, "StallItemLine_Drag");
            m.most_price = kMostRidePrice;
            m.price_step = kItemPriceStep;
            m.longest_name = kLongestAttractionName;
            using enum AttractionControl;
            m.ids = { control_id(ItemAdd), control_id(ItemRemove), control_id(ItemMove), control_id(ItemPrice), control_id(ItemExtras), control_id(ItemName), control_id(SyncStalls), control_id(ItemColour) };
            for (usize i = 0; i < f->offers.size() && i < kMostListed; ++i)
            {
                const std::u16string name = name_of(f->carried, f->offers[i]);
                m.goods.push_back({ name, icon_of(f->carried, f->offers[i]), filled(text(strings, "StallItemsWindow_DragOn"), u"%ITEM%", name) });
            }
            // Each extra's picture over its ticks says how much of it goes on, as its own page sets.
            for (const save::model::StallExtra& e : stall.extras)
            {
                const std::u16string level = e.level >= 0 && std::cmp_less(e.level, kExtraLevels.size()) ? text(strings, kExtraLevels[static_cast<usize>(e.level)]) : missing();
                const std::u16string name = name_of(f->carried_extras, e.kind_symbol);
                m.extras.push_back({ name, icon_of(f->carried_extras, e.kind_symbol), name + u" : " + level });
            }
            for (usize i = 0; i < stall.items.size() && i < kMostListed; ++i)
            {
                const save::model::StallItem& item = stall.items[i];
                const park::CarriedKind* k = carried(f->carried, item.kind_symbol);
                MenuLine l;
                l.name = item_name(&item, &stall, strings, f->carried);
                l.icon = k != nullptr ? k->icon : std::string { };
                l.price = { std::clamp<i64>(item.price.value, 0, kMostRidePrice) };
                l.ticked = item.extras;
                // Each one sold makes its price less its own cost and that of the extras going on it, by how much
                // of each goes on.
                std::optional<i64> cost = k != nullptr ? std::optional(k->cost) : std::nullopt;
                if (k != nullptr)
                {
                    for (usize x = 0; x < k->extras.size(); ++x)
                    {
                        const std::string& extra = k->extras[x];
                        const auto offered = std::ranges::find_if(stall.extras, [&](const save::model::StallExtra& e) { return strings::equals_ignoring_case(e.kind_symbol, extra); });
                        const park::CarriedKind* added = carried(f->carried_extras, extra);
                        if (offered != stall.extras.end() && added != nullptr && offered->level > save::model::StallExtra::kNone && std::cmp_less(offered->level, simulation::kTuning.eating.extra_amounts.size()) && (offered->level == save::model::StallExtra::kGuestChoice || (x < 32 && (item.extras >> x & 1) != 0)))
                            *cost += std::llround(static_cast<f64>(added->cost) * simulation::kTuning.eating.extra_amounts[static_cast<usize>(offered->level)]);
                        l.extras.push_back(offered == stall.extras.end() ? std::nullopt : std::optional(static_cast<usize>(offered - stall.extras.begin())));
                        l.tick_help.push_back(filled(filled(text(strings, "StallItemLine_Check"), u"%EXTRA%", name_of(f->carried_extras, extra)), u"%ITEM%", l.name));
                    }
                    // shortcut: one pot, its first colour, for every item that takes the player's colours; upgrade
                    // once how many each takes is read.
                    if (k->paintable)
                        l.paints = { item.colours[0] };
                }
                l.help = filled(filled(text(strings, "StallItemLine_Profit"), u"%NAME%", l.name), u"%PROFIT%", cost ? money_text(&units->currency, item.price - units::Money { *cost }) : missing());
                m.lines.push_back(std::move(l));
            }
            // A custom stall sells as a kind of stall picked over its menu, till then as none.
            if (!f->stall_kinds.empty())
            {
                InfoControl c;
                c.id = control_id(AttractionControl::SellsAs);
                c.name = "Stall_SelectType";
                c.kind = InfoControlKind::Choice;
                c.label = text(strings, "NumItemsBoughtCondition_ModeStallType");
                c.items.push_back(text(strings, "Stall_SelectType"));
                for (const AttractionFacts::StallKind& kind : f->stall_kinds)
                {
                    const std::u16string_view name = strings->get_ignoring_case(kind.name_key);
                    c.items.push_back(name.empty() ? strings::to_utf16(kind.symbol) : std::u16string(name));
                }
                c.value = f->sells_as ? static_cast<i32>(*f->sells_as) + 1 : 0;
                page->controls.push_back(std::move(c));
            }
            page->menu = std::move(m);
            page->width = kMenuWidth;
            page->menu_height = kMenuHeight;
        }

    } // namespace

    void add_thoughts(InfoPage* page, std::span<const save::model::ThoughtEntry> all, std::span<const save::model::Guest> guests, const StringTable* strings, const save::model::Stall* stall, std::span<const park::CarriedKind> kinds)
    {
        std::vector<const save::model::ThoughtEntry*> latest;
        for (const save::model::ThoughtEntry& t : all)
            if (t.thought > 0)
                latest.push_back(&t);
        std::ranges::stable_sort(latest, std::ranges::greater { }, &save::model::ThoughtEntry::time);
        for (const save::model::ThoughtEntry* t : latest)
        {
            if (page->lines.size() == kThoughtLines)
                break;
            std::u16string name = page->title;
            if (stall != nullptr && t->about != 0)
                if (const auto item = std::ranges::find(stall->items, t->about, &save::model::StallItem::id); item != stall->items.end())
                    name = item_name(&*item, stall, strings, kinds);
            std::u16string said = thought_text(strings, t->thought, t->variant, name);
            if (said.empty())
                continue;
            // Said by a guest of the park, as the game words it: their name, then what they said in quotes.
            if (const auto by = std::ranges::find(guests, t->guest, [](const save::model::Guest& g) { return g.person.id; }); by != guests.end() && !by->person.name.empty())
                said = strings::to_utf16(by->person.name) + u":\"" + said + u"\"";
            page->lines.push_back({ .label = std::move(said), .value = { }, .icon = mood_icon(thought_mood(t->thought)) });
        }
    }

    std::string_view breakdown_key(save::model::BreakdownKind kind)
    {
        constexpr std::array<std::string_view, 9> kKeys = {
            "RideBreakdownTypeNone", "RideBreakdownTypeEmergencyStop", "RideBreakdownTypeCarRestraintsFailToOpen", "RideBreakdownTypeCarRestraintsFailToClose", "RideBreakdownTypeCarDoorsFailToOpen", "RideBreakdownTypeCarDoorsFailToClose", "RideBreakdownTypeTrainStuckLeavingStation", "RideBreakdownTypeStationBrakesFail", "RideBreakdownTypeControlFailure",
        };
        const auto i = static_cast<usize>(kind);
        return i < kKeys.size() ? kKeys[i] : std::string_view { };
    }

    std::vector<AttractionTabInfo> attraction_tabs(AttractionKind kind, save::model::AttractionState state)
    {
        std::vector<AttractionTabInfo> tabs(kCommonTabs.begin(), kCommonTabs.end());
        for (AttractionTabInfo& t : tabs)
        {
            if (t.tab == AttractionTab::State)
                t.icon = state == save::model::AttractionState::Open ? kStateOpenIcon : state == save::model::AttractionState::Testing ? kStateTestingIcon : kStateClosedIcon;
        }
        if (kind == AttractionKind::Tracked || kind == AttractionKind::Flat)
            tabs.insert(tabs.end(), kRideTabs.begin(), kRideTabs.end());
        if (kind == AttractionKind::Tracked)
            tabs.insert(tabs.end(), kTrackTabs.begin(), kTrackTabs.end());
        if (kind == AttractionKind::Stall)
            tabs.insert(tabs.end(), kStallTabs.begin(), kStallTabs.end());
        if (kind == AttractionKind::Gallery)
            tabs.push_back(kRideTabs.back()); // Maintenance, of the fence
        std::ranges::sort(tabs, { }, &AttractionTabInfo::slot);
        return tabs;
    }

    std::vector<StateChoice> state_choices(AttractionKind kind, bool tested)
    {
        std::vector<StateChoice> out;
        for (const StateChoice& c : kStateChoices)
        {
            if (c.state != save::model::AttractionState::Testing || (tested && (kind == AttractionKind::Tracked || kind == AttractionKind::Flat)))
                out.push_back(c);
        }
        return out;
    }

    AttractionKind attraction_kind(const save::model::Ride* ride)
    {
        switch (ride->kind)
        {
            case save::model::RideKind::Tracked:
                return AttractionKind::Tracked;
            case save::model::RideKind::Special:
                return AttractionKind::Facility;
            case save::model::RideKind::Gallery:
                return AttractionKind::Gallery;
            case save::model::RideKind::Flat:
                break;
        }
        return AttractionKind::Flat;
    }

    std::u16string age_text(f32 now, units::Seconds built, const StringTable* strings)
    {
        const auto years = static_cast<i64>(std::max(0.0f, std::floor((now - built.value) / save::model::GameClock::kUnitsPerYear)));
        return years == 0 ? text(strings, kZeroYears) : filled(text(strings, years == 1 ? kOneYear : kManyYears), u"#", count(years));
    }

    std::u16string attraction_status(const save::model::AttractionCommon* attraction, const StringTable* strings, Breakdowns breakdowns)
    {
        return status(attraction, strings, breakdowns);
    }

    std::u16string distance_text(f32 metres, DistanceUnits units)
    {
        if (units == DistanceUnits::Imperial)
            return ascii(std::format("{:.0f} ft", metres * kFeetPerMetre));
        return ascii(std::format("{:.0f} m", metres));
    }

    f32 speed_scale(DistanceUnits units)
    {
        return units == DistanceUnits::Imperial ? kMphPerMs : units == DistanceUnits::SI ? 1.0f : kKmhPerMs;
    }

    std::u16string_view speed_unit(DistanceUnits units)
    {
        return units == DistanceUnits::Imperial ? u"mph" : units == DistanceUnits::SI ? u"m/s" : u"km/h";
    }

    std::u16string attraction_name(const save::model::AttractionCommon* attraction, const StringTable* strings)
    {
        const std::string_view name = attraction->name;
        if (name.size() > 2 && name.front() == kKeyMark && name.back() == kKeyMark)
        {
            const std::string_view key = name.substr(1, name.size() - 2);
            if (const auto found = strings->get(key); !found.empty())
                return std::u16string(found);
            return ascii(key);
        }
        if (name.starts_with(kNumbered))
        {
            std::u16string kind = kind_name(attraction->symbol, strings);
            if (kind.empty())
                return text(strings, kUnnamed);
            std::string_view number = name.substr(kNumbered.size());
            while (!number.empty() && (number.front() == ' ' || number.front() == '0'))
                number.remove_prefix(1);
            return number.empty() ? kind : kind + u" " + ascii(number);
        }
        if (name.empty())
            return text(strings, kUnnamed);
        return strings::to_utf16(name);
    }

    std::vector<InfoLine> design_lines(const save::model::DesignSummary* design, const StringTable* strings, const InfoUnits* units)
    {
        InfoPage page;
        add(&page, strings, "AttractionResultsDialogLabel_SpaceRequired", ascii(std::format("{} x {}", design->width, design->length)));
        add(&page, strings, "AttractionResultsDialogLabel_Cost", money_text(&units->currency, design->cost));
        if (design->assessment.valid)
        {
            add(&page, strings, "AttractionResultsDialogLabel_Excitement", rating(design->assessment.excitement, strings));
            add(&page, strings, "AttractionResultsDialogLabel_Intensity", rating(design->assessment.intensity, strings));
            add(&page, strings, "AttractionResultsDialogLabel_Nausea", rating(design->assessment.nausea, strings));
        }
        if (const auto& lap = design->results)
        {
            add(&page, strings, "AttractionResultsDialogLabel_MaxSpeed", speed(lap->max_speed, units->distance));
            add(&page, strings, "AttractionResultsDialogLabel_AverageSpeed", speed(lap->average_speed, units->distance));
            add(&page, strings, "AttractionResultsDialogLabel_RideTime", duration(lap->ride_time.value));
            add(&page, strings, "AttractionResultsDialogLabel_RideLength", distance_text(lap->ride_length.value, units->distance));
            add(&page, strings, "AttractionResultsDialogLabel_MaxPositiveVerticalG", force(lap->max_positive_vertical));
            add(&page, strings, "AttractionResultsDialogLabel_MaxNegativeVerticalG", force(lap->max_negative_vertical));
            add(&page, strings, "AttractionResultsDialogLabel_MaxLateralG", force(lap->max_lateral));
            add(&page, strings, "AttractionResultsDialogLabel_TotalAirTime", duration(lap->air_time.value));
            add(&page, strings, "AttractionResultsDialogLabel_NumberOfDrops", ascii(std::to_string(lap->drop_count)));
            add(&page, strings, "AttractionResultsDialogLabel_HighestDropHeight", distance_text(lap->highest_drop.value, units->distance));
            add(&page, strings, "AttractionResultsDialogLabel_NumberOfInversion", ascii(std::to_string(lap->inversion_count)));
        }
        return std::move(page.lines);
    }

    std::u16string rating_word(f32 value, const StringTable* strings)
    {
        const auto step = std::ranges::find_if(kRatingSteps, [&](f32 top) { return value < top; });
        return text(strings, std::format("{}{}", kRatingWord, step - kRatingSteps.begin()));
    }

    GuestsSuited guests_suited(f32 intensity, std::span<const save::model::Guest> guests)
    {
        GuestsSuited s;
        for (const save::model::Guest& g : guests)
        {
            if (!g.in_park)
                continue;
            ++s.in_park;
            s.suited += g.ride_preference.min <= intensity && intensity <= g.ride_preference.max;
        }
        return s;
    }

    std::vector<u32> show_offers(const save::model::RideShow* show)
    {
        std::vector<u32> offers;
        for (u32 t = 1; t < show->tricks.size(); ++t)
            if (!show->tricks[t].hidden && show->tricks[t].available && show->tricks[t].invented)
                offers.push_back(t);
        return offers;
    }

    std::vector<save::model::OperatingMode> mode_offers(u32 modes, save::model::OperatingMode now)
    {
        std::vector<save::model::OperatingMode> offers;
        for (u32 m = 0; m < kModeNames.size(); ++m)
            if ((modes >> m & 1) != 0 || m == static_cast<u32>(now))
                offers.push_back(static_cast<save::model::OperatingMode>(m));
        return offers;
    }

    std::optional<f32> graph_marker(const save::model::Ride* ride, std::optional<usize> lap_to_go)
    {
        // The last lap's graph ends where the lap does, and keeps only the end of a long one.
        const usize samples = std::ranges::max({ ride->graphs.speed.size(), ride->graphs.altitude.size(), ride->graphs.vertical_g.size(), ride->graphs.lateral_g.size() });
        if (!lap_to_go || *lap_to_go >= samples)
            return std::nullopt;
        return static_cast<f32>(*lap_to_go);
    }

    InfoPage attraction_page(AttractionTab tab, const AttractionFacts* f, const StringTable* strings, const InfoUnits* units, usize section)
    {
        InfoPage page;
        if (f->common == nullptr)
            return page;
        page.title = attraction_name(f->common, strings);
        // A refusal names the ride either way the translation chose.
        const std::u16string note = f->refusal.empty() ? status(f->common, strings, f->ride && f->ride->kind == save::model::RideKind::Gallery ? Breakdowns::Hidden : Breakdowns::Shown) : filled(filled(text(strings, f->refusal), u"%RIDENAME%", page.title), u"%NAME%", page.title);
        switch (tab)
        {
            case AttractionTab::View:
            {
                // Its name to type over, its tune beside it, its state under them and a row of picture buttons.
                InfoControl name;
                name.id = control_id(AttractionControl::Name);
                name.name = "TT_AttractionDialogIconLabelButton";
                name.kind = InfoControlKind::Text;
                name.text = page.title;
                name.maximum = kLongestAttractionName;
                name.width = kNameWidth;
                name.help = text(strings, name.name);
                page.controls.push_back(std::move(name));
                if (f->ride)
                {
                    InfoControl music;
                    music.id = control_id(AttractionControl::Music);
                    music.name = "AttractionViewDialogMusicToolTip";
                    music.kind = InfoControlKind::Choice;
                    music.items.push_back(text(strings, "AttractionViewDialogNoMusic"));
                    music.items.insert(music.items.end(), f->music.begin(), f->music.end());
                    music.value = static_cast<i32>(f->tune < music.items.size() ? f->tune : 0);
                    music.width = kNameWidth;
                    music.beside = true;
                    music.help = text(strings, music.name);
                    page.controls.push_back(std::move(music));
                }
                InfoControl words;
                words.name = "status";
                words.kind = InfoControlKind::Words;
                words.label = note;
                // Open and running, how many are on it after its state, else how many queue for it.
                const bool working = f->common->state == save::model::AttractionState::Open && (f->common->flags & save::model::AttractionCommon::kBrokenDown) == 0;
                if (f->flow && f->refusal.empty() && working && (f->flow->riding > 0 || f->flow->queued > 0))
                {
                    const bool riding = f->flow->riding > 0;
                    const usize people = riding ? f->flow->riding : f->flow->queued;
                    std::u16string on = text(strings, std::format("{}{}", riding ? "PeopleOnRide" : "PeopleQueueing", people == 1 ? 1 : 0));
                    if (const auto mark = on.find(u'#'); mark != std::u16string::npos)
                        on.replace(mark, 1, count(static_cast<i64>(people)));
                    words.label += u", " + on;
                }
                page.controls.push_back(std::move(words));
                // A tune kept that neither the game nor the player's music folder has, named so it can be found.
                if (f->ride && f->tune == 0 && !f->ride->music.empty())
                    page.controls.push_back({ .name = "Rct3pp_MusicMissing", .kind = InfoControlKind::Words, .label = filled(text(strings, "Rct3pp_MusicMissing"), u"%NAME%", strings::to_utf16(f->ride->music)) });
                bool first = true;
                const auto button = [&](AttractionControl id, std::string_view icon, std::string_view help, bool enabled = true) {
                    InfoControl c;
                    c.id = control_id(id);
                    c.name = icon;
                    c.kind = InfoControlKind::Button;
                    c.icon = icon;
                    c.help = text(strings, help);
                    c.value = f->held_control == c.id ? 1 : 0;
                    c.enabled = enabled;
                    c.beside = !std::exchange(first, false);
                    page.controls.push_back(std::move(c));
                };
                button(AttractionControl::Demolish, "Attraction_General_Delete", "TT_AttractionDialogIconDestroyButton");
                // shortcut: keeping a design with its scenery is not built yet, so its buttons are greyed; enable them
                // as it lands. A design is kept of its track only.
                if (f->ride && f->ride->kind == save::model::RideKind::Tracked)
                {
                    button(AttractionControl::SceneryPick, "ParkInfoIcon_PlaceOwned", "SavedSelection_Coaster_Button_TT", false);
                    button(AttractionControl::SceneryClear, "SavedSelectionGrabber_ClearIcon", "SavedSelection_Coaster_Clear_TT", false);
                    button(AttractionControl::SaveDesign, "File_SaveGame", "TT_AttractionDialogIconSaveButton");
                }
                // A pool ride has no fence, entrance or exit: its stations are joined to a pool complex's paving
                // with the pool's path tool instead.
                if (f->pool_ride)
                    button(AttractionControl::JoinPool, "Pool_PathPanel", "TT_AttractionDialogIconPoolPathButton");
                else if (f->station)
                {
                    button(AttractionControl::Fence, "Attraction_General_PickFence", *f->station ? "TT_AttractionDialogIconSetFenceButton" : "CantChooseFenceAsRideIsNotPlaced", *f->station);
                    button(AttractionControl::NoFence, "Attraction_General_NoFence", "Rct3pp_NoFenceHelp", *f->station);
                    for (const bool exit : { false, true })
                    {
                        const std::string_view help = exit ? "TT_AttractionDialogIconSetExitButton" : "TT_AttractionDialogIconSetEntranceButton";
                        button(exit ? AttractionControl::Exit : AttractionControl::Entrance, exit ? "Attraction_General_Exit" : "Attraction_General_Entrance", *f->station ? help : exit ? "CantPlaceExitAsRideHasNoStation" : "CantPlaceEntranceAsRideHasNoStation", *f->station);
                    }
                }
                if (f->queue_signs && !f->pool_ride) // A pool ride has no queue
                    button(AttractionControl::QueueSigns, "Attraction_General_ToggleQueueSigns", "TT_AttractionDialogIconToggleQueueSigns");
                button(AttractionControl::Locate, "CenterInViewIcon", "TT_AttractionDialogIconFocusCameraButton");
                if (f->ride)
                {
                    // A ride's cars can be ridden along in once it has some, and a flat ride's seats looked out from.
                    const bool cars = (attraction_kind(f->ride) == AttractionKind::Tracked && !f->ride->trains.empty()) || f->seats;
                    button(AttractionControl::RideCam, cars ? "RideCamGUI_Enabled" : "RideCamGUI_Disabled", cars ? "RideCamButton_Enabled" : "RideCamButton_Disabled", cars);
                }
                // A ride is painted from its vehicles page, as in the game.
                if (f->ride == nullptr || f->ride->kind == save::model::RideKind::Special)
                    paints(&page, f, strings);
                break;
            }
            case AttractionTab::State:
                page.note = note;
                break;
            case AttractionTab::Finances:
                finances(&page, f, strings, units);
                break;
            case AttractionTab::Customers:
                customers(&page, f, strings);
                break;
            case AttractionTab::Tests:
                if (f->ride)
                    tests(&page, f, section, strings, units);
                break;
            case AttractionTab::Vehicles:
                if (f->ride)
                    vehicles(&page, f, strings);
                break;
            case AttractionTab::Mode:
                if (f->show)
                    show(&page, f->show, section, strings);
                else if (f->ride)
                    mode(&page, f->ride, f, strings, units);
                break;
            case AttractionTab::Graphs:
                if (f->ride)
                    graphs(&page, f->ride, f->graph_series, f->lap_to_go, strings, units);
                break;
            case AttractionTab::Extras:
                if (f->stall && f->stall->extras.empty())
                    page.note = text(strings, "GUITextSymbol_ShopExtras_NoItemsRequireExtras");
                else if (f->stall)
                {
                    for (usize i = 0; i < f->stall->extras.size() && i < kMostListed; ++i)
                    {
                        InfoControl c;
                        c.id = control_id(AttractionControl::ExtraLevel, i);
                        c.name = std::format("ExtraLevel{}", i);
                        c.kind = InfoControlKind::Choice;
                        c.label = symbol_name(f->stall->extras[i].kind_symbol);
                        for (const std::string_view key : kExtraLevels)
                            c.items.push_back(text(strings, key));
                        c.value = std::cmp_less(f->stall->extras[i].level, kExtraLevels.size()) ? f->stall->extras[i].level : -1;
                        page.controls.push_back(std::move(c));
                    }
                }
                break;
            case AttractionTab::Maintenance:
                if (f->fence)
                    fence_maintenance(&page, &*f->fence, strings);
                else if (f->ride)
                    maintenance(&page, f->ride, strings);
                break;
            case AttractionTab::Items:
                if (f->stall)
                    items(&page, f, strings, units);
                break;
            case AttractionTab::Thoughts:
                if (f->ride)
                    add_thoughts(&page, f->ride->thoughts, f->guests, strings);
                else if (f->stall)
                    add_thoughts(&page, f->stall->thoughts, f->guests, strings, f->stall, f->carried);
                break;
            case AttractionTab::Construction:
                break;
        }
        return page;
    }

} // namespace rct3::ui::screens::info
