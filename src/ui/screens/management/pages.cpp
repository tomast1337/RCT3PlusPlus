// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/management/pages.hpp"

#include "core/types.hpp"
#include "simulation/awards.hpp"
#include "simulation/challenges.hpp"
#include "simulation/objectives.hpp"
#include "simulation/park/finance.hpp"
#include "simulation/park/graphs.hpp"
#include "strings/unicode.hpp"
#include "ui/save_text.hpp"
#include "ui/screens/info/person.hpp"
#include "ui/screens/management/goal_text.hpp"
#include "ui/screens/park_view/top_bar.hpp"
#include "ui/thought_text.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <map>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>

namespace rct3::ui::screens::management
{

    namespace
    {
        constexpr std::u16string_view kDash = u"-";

        struct TabSpec
        {
            std::string_view icon;
            std::string_view name; ///< String key
        };

        constexpr std::array<TabSpec, 5> kParkTabs = { {
            { "ParkInfoDialogIcon_View", "PID_TT_ViewTabPopUp" },
            { "ParkInfoDialogIcon_Graphs", "PID_TT_GraphsTabPopUp" },
            { "ParkInfoDialogIcon_Campaigns", "PID_TT_CampaignsTabPopUp" },
            { "ParkInfoDialogIcon_Awards", "PID_TT_AwardTabPopUp" },
            { "Top_ThumbsUp", "Rct3pp_RatingBreakdownHelp" },
        } };
        struct FinanceTab
        {
            TabSpec spec;
            FinancePage page = FinancePage::Summary;
        };
        constexpr std::array<FinanceTab, 2> kOriginalFinanceTabs = { {
            { { "FinancialSummaryTabIcon", "FinancialSummary_MonthlySummaryHelp" }, FinancePage::Summary },
            { { "CashGraphTabIcon", "FinancialSummary_GraphsHelp" }, FinancePage::Graphs },
        } };
        // Ours: the longer ledger and the attractions' takings.
        constexpr std::array<FinanceTab, 5> kFinanceTabs = { {
            { { "FinancialSummaryTabIcon", "FinancialSummary_MonthlySummaryHelp" }, FinancePage::Summary },
            { { "Man_Finances", "Rct3pp_Finance_Ledger" }, FinancePage::Ledger },
            { { "CashGraphTabIcon", "FinancialSummary_GraphsHelp" }, FinancePage::Graphs },
            { { "Attraction_Finances", "Rct3pp_Finance_Loan" }, FinancePage::Loan },
            { { "AttractionListDialogIconAllAttractions", "Rct3pp_Finance_Attractions" }, FinancePage::Attractions },
        } };
        constexpr std::array<TabSpec, 4> kGuestTabs = { {
            { "Guest_Member", "GuestList_IndividualGuests" },
            { "Guest_Group", "GuestList_Summarized" },
            { "Guest_Stats", "GuestList_Stats" },
            { "AvatarEditor_TitleIcon", "AvatarEditor_Title" }, // Ours: the player's families
        } };
        constexpr std::array<TabSpec, 7> kAttractionTabs = { {
            { "AttractionListDialogIconRides", "TT_AttractionListDialogIconRides" },
            { "AttractionListDialogIconShopsStalls", "TT_AttractionListDialogIconShopsStalls" },
            { "AttractionListDialogIconToiletsKiosks", "TT_AttractionListDialogIconToiletsKiosks" },
            { "Obj_Pools", "TT_AttractionListDialogIconPools" },
            { "EnclosureMaster_GalleryIcon", "TT_AttractionListDialogIconViewingGalleries" },
            { "Obj_Rides_Animals", "TT_AttractionListDialogIconAnimals" },
            { "AttractionListDialogIconAllAttractions", "TT_AttractionListDialogIconAllAttractions" }, // Ours: every kind at once
        } };
        /// The scenario's levels, each with its hat, as the objectives window bands them.
        constexpr std::array<TabSpec, 3> kLevels = { {
            { "Difficulty_Hat_Apprentice", "Difficulty_Apprentice" },
            { "Difficulty_Hat_Entrepreneur", "Difficulty_Entrepreneur" },
            { "Difficulty_Hat_Tycoon", "Difficulty_Tycoon" },
        } };
        constexpr std::array<TabSpec, 3> kResearchTabs = { {
            { "Man_Research", "Research_Label_Priorities" },
            { "AttractionListDialogIconAllAttractions", "Rct3pp_Research_Invented" }, // Ours: what was invented, and when
            { "Obj_Rides", "Rct3pp_Research_Coming" },                                // Ours: what may come next, to focus on
        } };
        constexpr std::array<TabSpec, 1> kChallengeTabs = { { { "Icon_Challenges_Large", "ChallengeWindow_Title" } } };

        enum class AttractionListTab : u8
        {
            Rides,
            Stalls,
            Facilities,
            Pools,
            Galleries,
            Animals,
            All,
        };

        /// The research areas the priorities belong to, in the priorities' order.
        constexpr std::array<std::string_view, 12> kResearchAreas = {
            "Obj_Rides_RollerCoastersHelp", "Obj_Rides_JuniorCoastersHelp", "Obj_Rides_ThrillRidesHelp", "Obj_Rides_WaterRidesHelp", "Obj_Rides_GentleRidesHelp", "Obj_Rides_TransportRidesHelp", "Obj_Rides_OtherRidesHelp", "Obj_ShopsHelp", "Obj_SceneryHelp", "Obj_PathsHelp", "ResearchCategory_ShowElements", "Obj_Rides_PoolRidesHelp",
        };

        constexpr std::array<std::string_view, 11> kGroupTypes = {
            "GuestGroupType_LoneTeenager", "GuestGroupType_LoneAdult", "GuestGroupType_TeenageCouple", "GuestGroupType_AdultCouple", "GuestGroupType_TeenageGang", "GuestGroupType_AdultParty", "GuestGroupType_Family", "GuestGroupType_DayTrip", "GuestGroupType_LoneVIP", "GuestGroupType_VIPEntourage", "GuestGroupType_AvatarFamily",
        };
        constexpr i32 kFamilyGroup = 10; ///< The type of the groups the player makes

        // Ours, from our translations.
        constexpr std::string_view kNotRead = "Rct3pp_ManagementNotRead";
        constexpr std::string_view kNotSimulated = "Rct3pp_GoalNotSimulated";
        constexpr std::string_view kGoalNow = "Rct3pp_GoalNow";
        constexpr std::string_view kGoalMet = "Rct3pp_GoalMetNow";
        constexpr std::string_view kGoalNotMet = "Rct3pp_GoalNotMet";
        constexpr std::string_view kGoalHeld = "Rct3pp_GoalHeldSoFar";
        constexpr std::string_view kLockIcon = "GUI2Padlock";          ///< On a level not reached yet
        constexpr std::string_view kVipIcon = "Staff_PatrolAreaLarge"; ///< By a VIP's visit, the footsteps of their route
        constexpr std::string_view kFamiliesNote = "Rct3pp_ManagementFamiliesNote";
        constexpr std::string_view kLeader = "Rct3pp_ManagementLeader";
        constexpr std::string_view kMembers = "Rct3pp_ManagementMembers";
        constexpr std::string_view kCount = "Rct3pp_ManagementCount";
        constexpr std::string_view kResearching = "Rct3pp_Research_Current";
        constexpr std::string_view kMonthLeft = "Rct3pp_Research_MonthLeft";
        constexpr std::string_view kMonthsLeft = "Rct3pp_Research_MonthsLeft";
        constexpr std::string_view kNothingLeft = "Rct3pp_Research_NothingLeft";
        constexpr std::string_view kFocused = "Rct3pp_Research_Focused";
        constexpr std::string_view kNothingYet = "Rct3pp_Research_NothingYet";
        constexpr std::string_view kFocus = "Rct3pp_Research_Focus";
        constexpr std::string_view kUnfocus = "Rct3pp_Research_Unfocus";

        constexpr std::string_view kLedgerMonth = "Rct3pp_Finance_Month";
        constexpr std::string_view kIncome = "Rct3pp_Finance_Income";
        constexpr std::string_view kSpending = "Rct3pp_Finance_Spending";
        constexpr std::string_view kProfit = "Rct3pp_Finance_Profit";
        constexpr std::string_view kLedgerLine = "Rct3pp_Finance_Line";
        constexpr std::string_view kLedgerLineHelp = "Rct3pp_Finance_LineHelp";
        constexpr std::string_view kRunningCost = "Rct3pp_Finance_RunningCost";
        constexpr std::string_view kExport = "Rct3pp_Finance_Export";
        constexpr std::string_view kGraphMonth = "Rct3pp_Graph_Month";
        constexpr std::string_view kGraphYear = "Rct3pp_Graph_Year";
        constexpr std::string_view kGraphAll = "Rct3pp_Graph_All";
        constexpr std::string_view kExportHelp = "Rct3pp_Finance_ExportHelp";

        constexpr usize kRowKindShift = 48;

        std::u16string text(const StringTable* strings, std::string_view key)
        {
            return std::u16string(strings->get(key));
        }

        std::u16string ascii(std::string_view s)
        {
            return { s.begin(), s.end() };
        }

        std::u16string whole(i64 n)
        {
            return ascii(std::format("{}", n));
        }

        /// `value` of 0 to 1 as a percentage.
        std::u16string share(f32 value)
        {
            return ascii(std::format("{} %", std::lround(value * units::kPercent)));
        }

        std::u16string money(const info::InfoUnits* units, units::Money amount)
        {
            return money_text(&units->currency, amount);
        }

        std::u16string optional_money(const info::InfoUnits* units, std::optional<f32> amount)
        {
            return amount ? money(units, { std::llround(*amount) }) : std::u16string(kDash);
        }

        /// The weeks gone of a park's series, oldest first: its newest sample is the week still running.
        std::vector<f32> weeks_gone(const save::model::Series* series)
        {
            if (series->samples.size() < 2)
                return { };
            return { series->samples.rbegin(), series->samples.rend() - 1 };
        }

        template<usize N> std::vector<ManagementTab> tabs(const std::array<TabSpec, N>* specs, const StringTable* strings)
        {
            std::vector<ManagementTab> out;
            for (const TabSpec& t : *specs)
                out.push_back({ std::string(t.icon), text(strings, t.name) });
            return out;
        }

        template<usize N> std::vector<ManagementTab> tabs(const std::array<FinanceTab, N>* specs, const StringTable* strings)
        {
            std::vector<ManagementTab> out;
            for (const FinanceTab& t : *specs)
                out.push_back({ std::string(t.spec.icon), text(strings, t.spec.name) });
            return out;
        }

        ManagementButton stub(std::string_view icon, std::u16string label, std::u16string help)
        {
            return { std::string(icon), std::move(label), std::move(help), false };
        }

        info::PersonFacts guest_facts(const ManagementFacts* f, const save::model::Guest* g)
        {
            return { .guest = g, .people = f->people, .rides = f->rides };
        }

        /// What a graph's numbers are.
        enum class Figure : u8
        {
            Count,
            Money,
        };

        /// Adds a weekly series of `figure` numbers to a page's graph, on a scale up to `full` (its own when 0).
        /// The graph spans the weeks the longest series has, at least a park file's.
        void add_series(ManagementPage* page, const StringTable* strings, const info::InfoUnits* units, std::string_view key, const save::model::Series* series, Figure figure, f32 full = 0)
        {
            if (series->empty())
                return;
            std::vector<f32> values = weeks_gone(series);
            const bool centred = std::ranges::any_of(values, [](f32 v) { return v < 0; });
            if (full <= 0)
                full = widgets::full_scale(values);
            // Money reads in whole units at least, so a series of nought or a few cents is not on a scale of one.
            if (figure == Figure::Money)
                full = std::max(full, 100.0f);
            const auto words = [&](f32 v) { return figure == Figure::Money ? money(units, units::Money { std::llround(v) }) : whole(std::lround(v)); };
            std::vector<std::u16string> axis;
            for (const f32 v : widgets::axis_values(full, centred))
                axis.push_back(words(v));
            std::vector<std::u16string> readings;
            for (const f32 v : values)
                readings.push_back(words(v));
            page->graph.push_back({ .name = text(strings, key), .values = std::move(values), .key = std::string(key), .full = full, .centred = centred, .axis = std::move(axis), .readings = std::move(readings) });
            // At least as many weeks as a park file keeps, the original graphs' span, and more once the park has them.
            page->graph_slots = std::max(page->graph_slots, std::min<usize>(series->capacity, std::max<usize>(series->samples.size(), simulation::park::kFileWeeks)) - 1);
        }

        /// Marks along a weekly graph where each month began, named by the month, back from the week before
        /// `time`'s; each week's day for the readout; and the spans to pick: a month, a year or all of it.
        void month_ticks(ManagementPage* page, const StringTable* strings, const simulation::park::ParkState* state)
        {
            constexpr auto kWeeksPerMonth = static_cast<usize>(save::model::GameClock::kUnitsPerMonth / save::model::GameClock::kUnitsPerWeek);
            constexpr auto kWeeksPerYear = static_cast<usize>(save::model::GameClock::kUnitsPerYear / save::model::GameClock::kUnitsPerWeek);
            page->graph_ranges = { { text(strings, kGraphMonth), kWeeksPerMonth }, { text(strings, kGraphYear), kWeeksPerYear }, { text(strings, kGraphAll), 0 } };
            if (state == nullptr)
                return;
            for (usize back = 0; back < page->graph_slots; ++back)
            {
                // Nothing before the calendar began.
                const f32 time = state->time - static_cast<f32>(back + 1) * save::model::GameClock::kUnitsPerWeek;
                if (time < state->zero_time)
                    break;
                const save::model::CalendarDate date = save::model::GameClock::date_at(time, state->zero_time);
                page->graph_when.push_back(date_text(strings, date.week * 7 + 1, date.month, date.year + 1));
                if (date.week == 0)
                    page->graph_ticks.push_back({ static_cast<f32>(back), short_month(strings, date.month) });
            }
        }

        /// The entrance fee's spinner, on the park window and the finances summary, where the running park lets the
        /// player change it; false where it is shown as a plain line instead.
        bool entrance_fee_control(ManagementPage* page, const ManagementFacts* f, const StringTable* strings, const info::InfoUnits* units)
        {
            if (f->state == nullptr || f->park == nullptr || !f->park->has_finance || f->park->finance.entrance_fee_fixed())
                return false;
            const units::Money fee { f->park->finance.entrance_fee };
            page->controls.push_back({ .id = kEntranceFeeControl, .name = "FinancialSummary_EntranceFee", .kind = info::InfoControlKind::Number, .label = text(strings, "FinancialSummary_EntranceFee"), .value = static_cast<i32>(fee.value), .maximum = static_cast<i32>(simulation::park::kMostEntranceFee.value), .step = static_cast<i32>(simulation::park::kEntranceFeeStep.value), .shown = money(units, fee) });
            return true;
        }

        // ----- park operations -----

        void park_view(ManagementPage* page, const ManagementFacts* f, const StringTable* strings, const info::InfoUnits* units)
        {
            const save::model::ParkModel* m = f->park != nullptr && f->park->has_park ? f->park : nullptr;
            page->lines.push_back({ text(strings, "Park_Name"), m != nullptr ? park_name(&m->park, strings) : std::u16string(kDash), false, "Park_Name" });
            std::u16string status(kDash);
            if (m != nullptr)
                status = text(strings, m->park.flags.has(save::model::ParkFlag::Open) ? "AttractionStatusOpen" : "AttractionStatusClosed");
            page->lines.push_back({ text(strings, "AttractionListDialogParameterStatus"), status, false, "AttractionListDialogParameterStatus" });
            const bool finance = f->park != nullptr && f->park->has_finance;
            if (!entrance_fee_control(page, f, strings, units))
                page->lines.push_back({ text(strings, "FinancialSummary_EntranceFee"), finance ? money(units, units::Money { f->park->finance.entrance_fee }) : std::u16string(kDash), false, "FinancialSummary_EntranceFee" });
            page->lines.push_back({ text(strings, "Park_OpeningTime"), m != nullptr ? clock_text(m->park.opening_minutes, false) : std::u16string(kDash), false, "Park_OpeningTime" });
            page->lines.push_back({ text(strings, "Park_ClosingTime"), m != nullptr ? clock_text(m->park.closing_minutes, false) : std::u16string(kDash), false, "Park_ClosingTime" });
            page->lines.push_back({ text(strings, "ObjectiveCondition_ParkGuests"), f->state != nullptr ? whole(f->state->guests) : std::u16string(kDash), false, "ObjectiveCondition_ParkGuests" });
            std::u16string rating(kDash);
            if (f->state != nullptr && f->state->rating)
                rating = whole(std::lround(*f->state->rating * save::model::kMaxParkRating));
            page->lines.push_back({ text(strings, "Graph_ParkRating"), rating, false, "Graph_ParkRating" });
            page->lines.push_back({ text(strings, "Rct3pp_CheatsUsed"), f->state != nullptr ? text(strings, f->state->cheats_used ? "Yes" : "No") : std::u16string(kDash), false, "Rct3pp_CheatsUsed" });
            if (finance && f->park->finance.entrance_fee_fixed())
                page->note = text(strings, "FinancialSummary_EntranceFee_CannotBeChanged_TT");

            const bool open = m != nullptr && m->park.flags.has(save::model::ParkFlag::Open);
            const bool for_sale = m != nullptr && !m->park.flags.has(save::model::ParkFlag::LandPurchaseLocked);
            page->buttons.push_back({ open ? "Attraction_General_Open" : "Attraction_General_Closed", { }, text(strings, "Park_OpenCloseHelp"), m != nullptr, { { "Attraction_Button_Open", text(strings, "TT_AttractionDialogIconOpenButton") }, { "Attraction_Button_Closed", text(strings, "TT_AttractionDialogIconClosedButton") } } });
            page->buttons.push_back({ "ParkInfoIcon_PointCameraAtEntrance", { }, text(strings, "Park_CentreViewHelp"), true });
            page->buttons.push_back({ "ParkInfoIcon_BuyLand", { }, text(strings, "Park_BuyLandHelp"), for_sale });
            page->buttons.push_back({ "ParkInfoIcon_BuyConstructionRites", { }, text(strings, "Park_BuyConstructionRitesHelp"), for_sale });
            std::u16string broken = whole(f->broken_items);
            if (f->broken_items > 0)
                broken += u" (" + money(units, f->replace_cost) + u")";
            page->lines.push_back({ text(strings, "Rct3pp_BrokenItems"), std::move(broken), false, "Rct3pp_BrokenItems" });
            const bool affordable = f->state == nullptr || !f->state->cash || *f->state->cash >= f->replace_cost;
            page->buttons.push_back({ "Staff_JobIsMaintenanceIcon", { }, text(strings, "Rct3pp_ReplaceBrokenHelp"), f->broken_items > 0 && affordable });
        }

        void park_graphs(ManagementPage* page, const ManagementFacts* f, const StringTable* strings, const info::InfoUnits* units)
        {
            // Graphs come from the series alone: a park without its records has them once the simulation starts them.
            if (f->park != nullptr)
            {
                add_series(page, strings, units, "Graph_ParkValue", &f->park->finance.park_value, Figure::Money);
                const save::model::Park& p = f->park->park;
                // The guests by age share the scale of all of them, so they read against it.
                const f32 guests = widgets::full_scale(weeks_gone(&p.guests_in_park));
                add_series(page, strings, units, "Graph_AdultsInPark", &p.adults_in_park, Figure::Count, guests);
                add_series(page, strings, units, "Graph_TeenagersInPark", &p.teenagers_in_park, Figure::Count, guests);
                add_series(page, strings, units, "Graph_ChildrenInPark", &p.children_in_park, Figure::Count, guests);
                add_series(page, strings, units, "Graph_Guests", &p.guests_in_park, Figure::Count, guests);
                add_series(page, strings, units, "Graph_GuestIntake", &p.guest_intake, Figure::Count);
                add_series(page, strings, units, "Graph_PublicityLevel", &p.publicity_level, Figure::Count);
                add_series(page, strings, units, "Graph_ParkRating", &p.park_rating, Figure::Count);
            }
            if (page->graph.empty())
                page->note = text(strings, kNotRead);
            month_ticks(page, strings, f->state);
        }

        /// `n` weeks in words: the number and the word for so many.
        std::u16string weeks_text(const StringTable* strings, i32 n)
        {
            constexpr std::array<std::string_view, 5> kWords = { "ZeroWeeks", "OneWeeks", "TwoWeeks", "ThreeWeeks", "FourWeeks" };
            return whole(n) + u" " + text(strings, n >= 0 && static_cast<usize>(n) < kWords.size() ? kWords[static_cast<usize>(n)] : "ManyWeeks");
        }

        constexpr std::array<std::string_view, save::model::kCampaignKinds> kCampaignIcons = { "Campaign_ParkVouchers", "Campaign_Advertising", "Campaign_AttractionVouchers" };
        constexpr std::array<std::string_view, save::model::kCampaignKinds> kCampaignTitles = { "Campaign_Dialog_ParkVouchers_Title", "Campaign_Dialog_Advertising_Title", "Campaign_Dialog_AttractionVouchers_Title" };
        /// The tab's words across the page, which report nothing.
        constexpr i32 kCampaignWords = 100;

        void park_campaigns(ManagementPage* page, const ManagementFacts* f, const StringTable* strings, const info::InfoUnits* units)
        {
            using save::model::CampaignKind;
            const std::span<const save::model::Campaign> running = f->park != nullptr ? std::span(f->park->campaigns) : std::span<const save::model::Campaign> { };
            const f32 now = f->state != nullptr ? f->state->time : 0;
            page->lines.push_back({ text(strings, "Campaign_Active"), { }, false, "Campaign_Active" });
            for (const save::model::Campaign& c : running)
            {
                std::u16string name = text(strings, simulation::park::campaign_name_key(c.kind));
                if (c.attraction && f->rides != nullptr)
                    if (const auto ride = std::ranges::find(f->rides->rides, *c.attraction, [](const save::model::Ride& r) { return r.base.id; }); ride != f->rides->rides.end())
                        name += u": " + info::attraction_name(&ride->base, strings);
                page->lines.push_back({ std::move(name), u"(" + weeks_text(strings, simulation::park::campaign_weeks_left(&c, now)) + text(strings, "Campaign_Remaining"), false, std::string(simulation::park::campaign_name_key(c.kind)) });
            }
            if (running.empty())
                page->lines.push_back({ text(strings, "Campaign_NoActive"), { }, false, "Campaign_NoActive" });
            i32 words = kCampaignWords;
            const auto say = [&](std::string_view key, std::u16string line) { page->controls.push_back({ .id = words++, .name = std::string(key), .kind = info::InfoControlKind::Words, .label = std::move(line) }); };
            say("Campaign_Availiable", text(strings, "Campaign_Availiable"));
            const std::optional<CampaignKind> kind = campaign_kind_shown(f);
            if (!kind)
            {
                say("Campaign_NoAvailiable", text(strings, "Campaign_NoAvailiable"));
                return;
            }
            const usize k = std::to_underlying(*kind);
            say(kCampaignTitles[k], text(strings, kCampaignTitles[k]));
            // The ride attraction vouchers are for, among the park's rides.
            if (*kind == CampaignKind::AttractionVouchers)
            {
                const usize rides = f->rides != nullptr ? f->rides->rides.size() : 0;
                const usize ride = std::min(f->campaign.ride, rides > 0 ? rides - 1 : 0);
                page->controls.push_back({ .id = kCampaignRideControl, .name = "Campaign_Select_Attraction", .label = text(strings, "TT_AttractionListDialogIconRides"), .value = static_cast<i32>(ride), .maximum = static_cast<i32>(rides > 0 ? rides - 1 : 0), .shown = rides > 0 ? info::attraction_name(&f->rides->rides[ride].base, strings) : text(strings, "Campaign_Select_Attraction"), .enabled = rides > 0 });
            }
            // Television is the only medium the game offers.
            std::u16string medium = text(strings, "Campaign_Select_Publication");
            std::erase_if(medium, [](char16_t c) { return c == u'<' || c == u'>'; });
            page->controls.push_back({ .id = kCampaignMediumControl, .name = "Campaign_Select_Publication", .label = std::move(medium), .shown = text(strings, "Campaign_Publication_TV") });
            page->controls.push_back({ .id = kCampaignWeeksControl, .name = "Campaign_Duration", .label = text(strings, "Campaign_Duration"), .value = f->campaign.weeks, .minimum = simulation::park::kFewestCampaignWeeks, .maximum = simulation::park::kMostCampaignWeeks, .shown = weeks_text(strings, f->campaign.weeks) });
            const units::Money week = simulation::park::campaign_week_cost(*kind);
            say("Campaign_Week_Cost", text(strings, "Campaign_Week_Cost") + money(units, week));
            say("Campaign_Total_Cost", text(strings, "Campaign_Total_Cost") + money(units, { week.value * f->campaign.weeks }));
            for (usize i = 0; i < save::model::kCampaignKinds; ++i)
            {
                const auto other = static_cast<CampaignKind>(i);
                page->buttons.push_back({ std::string(kCampaignIcons[i]), { }, text(strings, simulation::park::campaign_name_key(other)), !std::ranges::contains(running, other, &save::model::Campaign::kind) });
            }
            page->buttons.push_back({ { }, text(strings, "Campaign_Start"), text(strings, kCampaignTitles[k]), campaign_order(f).has_value(), { }, "Campaign_Start" });
        }

        void park_awards(ManagementPage* page, const ManagementFacts* f, const StringTable* strings)
        {
            if (f->park == nullptr || !f->park->has_awards)
            {
                page->lines.push_back({ text(strings, "PID_TT_AwardTabPopUp"), std::u16string(kDash), false, "PID_TT_AwardTabPopUp" });
                return;
            }
            // The awards of the last months, a list a month.
            for (const auto& month : f->park->awards.earned)
                for (const i32 kind : month)
                {
                    if (const std::string_view name = simulation::award_name(kind); !name.empty())
                        page->lines.push_back({ text(strings, name), std::u16string(), false, std::string(name) });
                }
            if (page->lines.empty())
                page->note = text(strings, "Award_No_Awards");
        }

        // Our own page: the parts of our rating model, each with what it adds or takes off, then the score they
        // make, which the rating moves towards each week.
        void park_rating(ManagementPage* page, const ManagementFacts* f, const StringTable* strings)
        {
            std::u16string rating(kDash);
            if (f->state != nullptr && f->state->rating)
                rating = whole(std::lround(*f->state->rating * save::model::kMaxParkRating));
            page->lines.push_back({ text(strings, "Graph_ParkRating"), rating, false, "Graph_ParkRating" });
            const auto* parts = f->state != nullptr && f->state->rating_parts ? &*f->state->rating_parts : nullptr;
            if (parts == nullptr)
            {
                page->note = text(strings, "Rct3pp_RatingNotYet");
                return;
            }
            for (const park_view::RatingLine& line : park_view::kRatingLines)
            {
                const i32 value = parts->*line.part;
                if (line.always || value != 0)
                    page->lines.push_back({ text(strings, line.label), ascii(std::format("{:+}", value)), false, std::string(line.label) });
            }
            page->lines.push_back({ text(strings, park_view::kRatingScore), whole(parts->total), false, std::string(park_view::kRatingScore) });
        }

        // ----- finances -----

        struct LedgerRow
        {
            std::string_view key;
            std::optional<i32> save::model::LedgerPeriod::* optional = nullptr;
            i32 save::model::LedgerPeriod::* value = nullptr;
            i32 save::model::AnimalSpending::* animal = nullptr; ///< Of LedgerPeriod::animal_spending
        };

        constexpr std::array<LedgerRow, 25> kLedger = { {
            { "Money_RideConstruction", nullptr, &save::model::LedgerPeriod::ride_construction },
            { "Money_RideRunningCosts", nullptr, &save::model::LedgerPeriod::ride_running_costs },
            { "Money_LandPurchase", nullptr, &save::model::LedgerPeriod::land_purchase },
            { "Money_Landscaping", nullptr, &save::model::LedgerPeriod::landscaping },
            { "Money_ParkEntranceTickets", nullptr, &save::model::LedgerPeriod::park_entrance_tickets },
            { "Money_RideTickets", nullptr, &save::model::LedgerPeriod::ride_tickets },
            { "Money_PoolTickets", &save::model::LedgerPeriod::pool_tickets, nullptr },
            { "Money_ViewingGalleryTickets", &save::model::LedgerPeriod::viewing_gallery_tickets, nullptr },
            { "Money_ShopSales", nullptr, &save::model::LedgerPeriod::shop_sales },
            { "Money_ShopStock", nullptr, &save::model::LedgerPeriod::shop_stock },
            { "Money_FoodDrinkSales", nullptr, &save::model::LedgerPeriod::food_drink_sales },
            { "Money_FoodDrinkStock", nullptr, &save::model::LedgerPeriod::food_drink_stock },
            { "Money_StaffWages", nullptr, &save::model::LedgerPeriod::staff_wages },
            { "Money_StaffTraining", nullptr, &save::model::LedgerPeriod::staff_training },
            { "Money_Marketing", nullptr, &save::model::LedgerPeriod::marketing },
            { "Money_Research", nullptr, &save::model::LedgerPeriod::research },
            { "Money_LoanInterest", nullptr, &save::model::LedgerPeriod::loan_interest },
            { "Money_Prizes", nullptr, &save::model::LedgerPeriod::prize_money },
            { "Money_AnimalBuyingSelling", nullptr, nullptr, &save::model::AnimalSpending::purchase_sale },
            { "Money_AnimalFood", nullptr, nullptr, &save::model::AnimalSpending::food },
            { "Money_AnimalAdoptions", nullptr, nullptr, &save::model::AnimalSpending::adoptions },
            { "Money_AnimalCosts", nullptr, nullptr, &save::model::AnimalSpending::other },
            { "Money_Billboards", &save::model::LedgerPeriod::billboards, nullptr },
            { "Money_Other", nullptr, &save::model::LedgerPeriod::other },
            { "Money_Total", nullptr, nullptr },
        } };

        /// What `period` holds on `row`, as the park keeps it (money in negative); none for a line the park does not
        /// have. The total row sums them all.
        std::optional<i64> ledger_value(const save::model::LedgerPeriod* period, const LedgerRow* row)
        {
            if (row->value != nullptr)
                return period->*row->value;
            if (row->optional != nullptr)
                return period->*row->optional;
            if (row->animal != nullptr)
                return period->animal_spending.transform([&](const save::model::AnimalSpending& a) { return i64 { a.*row->animal }; });
            return period->raw_sum();
        }

        /// The name of the ledger's month `back` months before `now`. Months before the calendar began, which a park
        /// file may hold, go by their names alone.
        std::u16string ledger_month(const StringTable* strings, save::model::CalendarDate now, usize back)
        {
            constexpr auto kMonthsPerYear = static_cast<i64>(save::model::GameClock::kUnitsPerYear / save::model::GameClock::kUnitsPerMonth);
            const i64 month = now.year * kMonthsPerYear + now.month - static_cast<i64>(back);
            const auto in_year = static_cast<i32>((month % kMonthsPerYear + kMonthsPerYear) % kMonthsPerYear);
            return month >= 0 ? date_text(strings, 0, in_year, static_cast<i32>(month / kMonthsPerYear + 1)) : short_month(strings, in_year);
        }

        void finance_summary(ManagementPage* page, const ManagementFacts* f, const StringTable* strings, const info::InfoUnits* units)
        {
            const save::model::Finance* m = f->park != nullptr && f->park->has_finance ? &f->park->finance : nullptr;
            const auto line = [&](std::string_view key, std::u16string value) { page->lines.push_back({ text(strings, key), std::move(value), true, std::string(key) }); };
            std::u16string cash(kDash);
            if (f->state != nullptr)
                cash = f->state->cash ? money(units, *f->state->cash) : text(strings, "FinancialSummary_MoneyOperates");
            else if (m != nullptr)
                cash = m->unlimited() ? text(strings, "FinancialSummary_MoneyOperates") : money(units, units::Money { m->cash });
            line("FinancialSummary_Cash", cash);
            line("FinancialSummary_Loan", f->state != nullptr ? money(units, f->state->loan) : m != nullptr ? money(units, units::Money { m->loan }) : std::u16string(kDash));
            line("FinancialSummary_MaxLoan", m != nullptr ? money(units, units::Money { m->max_loan }) : std::u16string(kDash));
            std::u16string interest(kDash);
            if (m != nullptr)
                interest = ascii(std::format("{:.1f} % ", m->interest_rate_percent)) + text(strings, "FinancialSummary_PercentPerYear");
            line("Money_LoanInterest", interest);
            if (!entrance_fee_control(page, f, strings, units))
                line("FinancialSummary_EntranceFee", m != nullptr ? money(units, units::Money { m->entrance_fee }) : std::u16string(kDash));
            // While the park runs, what it and the company are worth now; otherwise as saved.
            std::u16string value(kDash);
            std::u16string company(kDash);
            if (f->state != nullptr && f->rides != nullptr)
            {
                const units::Money worth = simulation::park::park_value(f->state->guests, &*f->rides);
                value = money(units, worth);
                company = money(units, f->state->cash.value_or(units::Money { }) - f->state->loan + worth);
            }
            else if (m != nullptr)
            {
                value = optional_money(units, m->park_value.latest());
                company = optional_money(units, m->company_value.latest());
            }
            line("FinancialSummary_ParkValue", value);
            line("FinancialSummary_CompanyValue", company);
            const auto loan_button = [&](std::string_view key, std::string_view help, simulation::park::LoanMove move) {
                const bool movable = f->state != nullptr && m != nullptr && simulation::park::loan_step(&*f->state, { m->max_loan }, move) > units::Money { };
                page->buttons.push_back({ { }, text(strings, key), text(strings, help), movable, { }, std::string(key) });
            };
            loan_button("Rct3pp_Borrow", "Rct3pp_BorrowHelp", simulation::park::LoanMove::Borrow);
            loan_button("Rct3pp_Repay", "Rct3pp_RepayHelp", simulation::park::LoanMove::Repay);
            if (m == nullptr || m->ledger.empty())
            {
                page->note = text(strings, kNotRead);
                return;
            }

            // One column a month, this month first, going back. Chosen by eye: wide enough for the longest month's
            // name, so the headings do not run into each other.
            constexpr f32 kMonthWidth = 86;
            const usize periods = std::min(m->ledger.size(), save::model::kLedgerPeriods);
            page->columns.push_back({ std::u16string { }, 0, Align::Start, false });
            const i32 month = f->state != nullptr ? f->state->date.month : f->park->clock.date().month;
            for (usize p = 0; p < periods; ++p)
            {
                const i32 back = ((month - static_cast<i32>(p)) % 8 + 8) % 8;
                page->columns.push_back({ text(strings, std::format("Month{}", back)), kMonthWidth, Align::End, false });
            }
            for (usize r = 0; r < kLedger.size(); ++r)
            {
                const LedgerRow& row = kLedger[r];
                widgets::TableRow out { { text(strings, row.key) }, { std::nullopt }, r };
                bool any = row.optional == nullptr && row.animal == nullptr;
                for (usize p = 0; p < periods; ++p)
                {
                    const std::optional<i64> value = ledger_value(&m->ledger.at(p), &row);
                    any = any || value.has_value();
                    // The park keeps money coming in as negative and money going out as positive; shown the
                    // other way round, as a statement reads.
                    out.cells.push_back(value ? money(units, units::Money { -*value }) : std::u16string(kDash));
                    out.keys.emplace_back(std::nullopt);
                }
                if (any)
                    page->rows.push_back(std::move(out));
            }
        }

        void finance_ledger(ManagementPage* page, const ManagementFacts* f, const StringTable* strings, const info::InfoUnits* units)
        {
            // The last column shows the line picked: any but the total, which the profit already is.
            constexpr usize kLines = kLedger.size() - 1;
            const usize pick = std::min(f->ledger_line, kLines - 1);
            page->controls.push_back({ .id = kLedgerLineControl, .name = std::string(kLedgerLine), .label = text(strings, kLedgerLine), .value = static_cast<i32>(pick), .maximum = static_cast<i32>(kLines - 1), .shown = text(strings, kLedger[pick].key), .help = text(strings, kLedgerLineHelp) });
            page->columns = {
                { text(strings, kLedgerMonth), 0, Align::Start, true }, { text(strings, kIncome), 96, Align::End, true }, { text(strings, kSpending), 96, Align::End, true }, { text(strings, kProfit), 96, Align::End, true }, { text(strings, kLedger[pick].key), 150, Align::End, true },
            };
            page->sort = 0;
            page->sort_descending = true; // This month first
            const save::model::Finance* m = f->park != nullptr && f->park->has_finance ? &f->park->finance : nullptr;
            if (m == nullptr || m->ledger.empty())
            {
                page->note = text(strings, kNotRead);
                return;
            }
            page->buttons.push_back({ { }, text(strings, kExport), text(strings, kExportHelp), true, { }, std::string(kExport) });
            const save::model::CalendarDate now = f->state != nullptr ? f->state->date : f->park->clock.date();
            for (usize p = 0; p < m->ledger.size(); ++p)
            {
                const save::model::LedgerPeriod& period = m->ledger[p];
                // Shown as a statement reads: money in above nought.
                i64 in = 0;
                i64 out = 0;
                for (usize r = 0; r < kLines; ++r)
                {
                    const i64 v = ledger_value(&period, &kLedger[r]).value_or(0);
                    (v < 0 ? in : out) += std::abs(v);
                }
                const std::optional<i64> line = ledger_value(&period, &kLedger[pick]);
                page->rows.push_back({ { ledger_month(strings, now, p), money(units, units::Money { in }), money(units, units::Money { out }), money(units, units::Money { in - out }), line ? money(units, units::Money { -*line }) : std::u16string(kDash) }, { -static_cast<f64>(p), static_cast<f64>(in), static_cast<f64>(out), static_cast<f64>(in - out), line ? std::optional(static_cast<f64>(-*line)) : std::nullopt }, p });
            }
        }

        void finance_loan(ManagementPage* page, const ManagementFacts* f, const StringTable* strings, const info::InfoUnits* units)
        {
            const save::model::Finance* m = f->park != nullptr && f->park->has_finance ? &f->park->finance : nullptr;
            const auto line = [&](std::string_view key, std::u16string value) { page->lines.push_back({ text(strings, key), std::move(value), false, std::string(key) }); };
            if (m == nullptr || f->state == nullptr)
            {
                page->note = text(strings, kNotRead);
                return;
            }
            constexpr auto kWeeksPerMonth = static_cast<i64>(save::model::GameClock::kUnitsPerMonth / save::model::GameClock::kUnitsPerWeek);
            const units::Money loan = f->state->loan;
            const units::Money weekly = simulation::park::weekly_interest(loan, m->interest_rate_percent);
            line("FinancialSummary_Loan", money(units, loan));
            line("FinancialSummary_MaxLoan", money(units, { m->max_loan }));
            line("Money_LoanInterest", ascii(std::format("{:.1f} % ", m->interest_rate_percent)) + text(strings, "FinancialSummary_PercentPerYear"));
            line("Rct3pp_Loan_WeeklyInterest", money(units, weekly));
            line("Rct3pp_Loan_MonthlyInterest", money(units, { kWeeksPerMonth * weekly.value }));
            // The cash ahead: last month's profit as if it had paid no interest, less a month of it on this loan.
            // shortcut: one month's profit stands for every month ahead; average the months kept if it swings.
            const std::optional<i64> month = m->ledger.size() > 1 && f->state->cash ? std::optional(-m->ledger[1].raw_sum() + m->ledger[1].loan_interest - kWeeksPerMonth * weekly.value) : std::nullopt;
            for (const auto& [key, months] : { std::pair { "Rct3pp_Loan_In1", 1 }, { "Rct3pp_Loan_In2", 2 }, { "Rct3pp_Loan_In3", 3 }, { "Rct3pp_Loan_In6", 6 } })
                line(key, month ? money(units, *f->state->cash + units::Money { months * *month }) : std::u16string(kDash));
            const bool movable = f->state->cash.has_value() && m->max_loan > 0;
            page->controls.push_back({ .id = kLoanControl, .name = "FinancialSummary_Loan", .kind = info::InfoControlKind::Bar, .label = text(strings, "FinancialSummary_Loan"), .value = static_cast<i32>(loan.value), .maximum = static_cast<i32>(m->max_loan), .step = static_cast<i32>(simulation::park::kLoanStep.value), .shown = money(units, loan), .enabled = movable, .help = text(strings, "Rct3pp_Loan_BarHelp") });
            page->note = text(strings, "Rct3pp_Loan_Note");
        }

        void finance_attractions(ManagementPage* page, const ManagementFacts* f, const StringTable* strings, const info::InfoUnits* units)
        {
            page->columns = {
                { text(strings, "AttractionListDialogName"), 0, Align::Start, true },
                { text(strings, "AttractionCustomersDialogLabel_TotalCustomers"), 128, Align::End, true },
                { text(strings, kRunningCost), 150, Align::End, true },
                { text(strings, "AttractionFinancesDialogLabel_TotalProfit"), 110, Align::End, true },
            };
            page->sort = 3;
            page->sort_descending = true; // The best earners first
            if (f->rides == nullptr)
            {
                page->note = text(strings, kNotRead);
                return;
            }
            // shortcut: the running costs charged since the park was opened are not taken off each attraction's profit,
            // as the simulation charges them all at once; count them by attraction when its finances tab needs it.
            const auto add = [&](const save::model::AttractionCommon& a, ManagementRow ref) {
                if (a.demolished)
                    return;
                const AttractionTakings now = f->takings ? f->takings(a.id) : AttractionTakings { };
                const i64 guests = a.total_guests + now.customers;
                const units::Money profit = a.total_profit + now.income;
                page->rows.push_back({ { info::attraction_name(&a, strings), whole(guests), money(units, a.running_cost), money(units, profit) }, { std::nullopt, static_cast<f64>(guests), static_cast<f64>(a.running_cost.value), static_cast<f64>(profit.value) }, management_row_id(ref) });
            };
            for (usize i = 0; i < f->rides->rides.size(); ++i)
                add(f->rides->rides[i].base, { ManagementRow::Kind::Ride, i });
            for (usize i = 0; i < f->rides->stalls.size(); ++i)
                add(f->rides->stalls[i].base, { ManagementRow::Kind::Stall, i });
        }

        void finance_graphs(ManagementPage* page, const ManagementFacts* f, const StringTable* strings, const info::InfoUnits* units)
        {
            if (f->park == nullptr)
            {
                page->note = text(strings, kNotRead);
                return;
            }
            const save::model::Finance& m = f->park->finance;
            add_series(page, strings, units, "Graph_CashLessLoan", &m.cash_less_loan, Figure::Money);
            add_series(page, strings, units, "Graph_ParkValue", &m.park_value, Figure::Money);
            add_series(page, strings, units, "Graph_WeeklyProfit", &m.weekly_profit, Figure::Money);
            add_series(page, strings, units, "Graph_CompanyValue", &m.company_value, Figure::Money);
            add_series(page, strings, units, "Graph_Income", &m.income, Figure::Money);
            add_series(page, strings, units, "Graph_MoneySpent", &m.expenditure, Figure::Money);
            if (page->graph.empty())
                page->note = text(strings, kNotRead);
            month_ticks(page, strings, f->state);
        }

        // ----- guests -----

        std::vector<usize> guests_in_park(const ManagementFacts* f)
        {
            std::vector<usize> out;
            if (f->people == nullptr)
                return out;
            for (usize i = 0; i < f->people->guests.size(); ++i)
            {
                if (f->people->guests[i].in_park)
                    out.push_back(i);
            }
            return out;
        }

        void guest_list(ManagementPage* page, const ManagementFacts* f, const StringTable* strings, const info::InfoUnits* units)
        {
            page->columns = {
                { text(strings, "AttractionListDialogName"), 0, Align::Start, true },
                { text(strings, "AttractionListDialogParameterStatus"), 0, Align::Start, true },
                { text(strings, "StaffWindow_SortBy_Happiness"), 70, Align::End, true },
                { text(strings, "GuestDetails_CashHelp"), 70, Align::End, true },
            };
            page->sort = 0;
            for (const usize i : guests_in_park(f))
            {
                const save::model::Guest& g = f->people->guests[i];
                const info::PersonFacts facts = guest_facts(f, &g);
                page->rows.push_back({ { info::person_name(&facts, strings), info::person_doing(&facts, strings), share(g.mood_now.happiness), money(units, units::Money { g.cash.current }) }, { std::nullopt, std::nullopt, g.mood_now.happiness, static_cast<f64>(g.cash.current) }, management_row_id({ ManagementRow::Kind::Guest, i }), mood_icon(happiness_mood(g.mood_now.happiness)) });
            }
        }

        void guest_summary(ManagementPage* page, const ManagementFacts* f, const StringTable* strings)
        {
            page->columns = {
                { text(strings, "AttractionListDialogParameterStatus"), 0, Align::Start, true },
                { text(strings, kCount), 70, Align::End, true },
            };
            page->sort = 1;
            page->sort_descending = true;
            std::map<std::u16string, usize> counts;
            for (const usize i : guests_in_park(f))
            {
                const info::PersonFacts facts = guest_facts(f, &f->people->guests[i]);
                ++counts[info::person_doing(&facts, strings)];
            }
            usize n = 0;
            for (const auto& [doing, count] : counts)
            {
                const auto c = static_cast<f64>(count);
                page->rows.push_back({ { doing.empty() ? std::u16string(kDash) : doing, whole(static_cast<i64>(count)) }, { std::nullopt, c }, management_row_id({ ManagementRow::Kind::None, n++ }) });
            }
        }

        void guest_stats(ManagementPage* page, const ManagementFacts* f, const StringTable* strings)
        {
            const std::vector<usize> in_park = guests_in_park(f);
            const auto line = [&](std::string_view key, std::u16string value) { page->lines.push_back({ text(strings, key), std::move(value), false, std::string(key) }); };
            if (f->people == nullptr)
            {
                line("GuestStats_NumGuests", std::u16string(kDash));
                line("GuestStats_NumGroups", std::u16string(kDash));
                return;
            }
            line("GuestStats_NumGuests", whole(static_cast<i64>(in_park.size())));
            line("GuestStats_NumGroups", whole(static_cast<i64>(f->people->groups.size())));
            const auto average = [&](std::string_view key, auto value) {
                f32 sum = 0;
                usize n = 0;
                for (const usize i : in_park)
                {
                    if (const std::optional<f32> v = value(f->people->guests[i]))
                    {
                        sum += *v;
                        ++n;
                    }
                }
                line(key, n > 0 ? share(sum / static_cast<f32>(n)) : std::u16string(kDash));
            };
            average("GuestStats_AverageHappiness", [](const save::model::Guest& g) { return std::optional(g.mood_now.happiness); });
            average("GuestStats_AverageEnergy", [](const save::model::Guest& g) { return std::optional(g.mood_now.energy); });
            average("GuestStats_AverageHunger", [](const save::model::Guest& g) { return std::optional(g.needs.food); });
            average("GuestStats_AverageThirst", [](const save::model::Guest& g) { return std::optional(g.needs.drink); });
            average("GuestStats_AverageToilet", [](const save::model::Guest& g) { return std::optional(g.needs.toilet); });
            average("GuestStats_AverageNausea", [](const save::model::Guest& g) { return std::optional(g.mood_now.nausea); });
            average("GuestStats_AverageSunburn", [](const save::model::Guest& g) { return g.mood_now.sunburn; });
            page->lines.push_back({ text(strings, "GuestStats_GroupsOfType"), { }, false, "GuestStats_GroupsOfType" });
            std::array<i64, kGroupTypes.size()> types { };
            for (const save::model::GuestGroup& g : f->people->groups)
            {
                if (g.group_type >= 0 && static_cast<usize>(g.group_type) < types.size())
                    ++types.at(static_cast<usize>(g.group_type));
            }
            for (usize t = 0; t < types.size(); ++t)
                page->lines.push_back({ text(strings, kGroupTypes.at(t)), whole(types.at(t)), true, std::string(kGroupTypes.at(t)) });
        }

        void guest_families(ManagementPage* page, const ManagementFacts* f, const StringTable* strings)
        {
            page->columns = {
                { text(strings, kLeader), 0, Align::Start, true },
                { text(strings, kMembers), 0, Align::Start, false },
                { text(strings, kCount), 50, Align::End, true },
            };
            page->note = text(strings, kFamiliesNote);
            page->buttons = {
                stub("AvatarEditor_AvatarCreateIcon", { }, text(strings, "AvatarEditor_TT_AvatarCreate")), stub("AvatarEditor_AvatarSaveIcon", { }, text(strings, "AvatarEditor_TT_AvatarSave")), stub("AvatarEditor_AvatarDeleteIcon", { }, text(strings, "AvatarEditor_TT_AvatarDelete")),
                stub("AvatarEditor_MemberCreateIcon", { }, text(strings, "AvatarEditor_TT_MemberCreate")), stub("AvatarEditor_MemberEditIcon", { }, text(strings, "AvatarEditor_TT_MemberEdit")), stub("AvatarEditor_MemberDeleteIcon", { }, text(strings, "AvatarEditor_TT_MemberDelete")),
            };
            if (f->people == nullptr)
                return;
            std::unordered_map<save::model::PeopleObjectId, usize> by_id;
            for (usize i = 0; i < f->people->guests.size(); ++i)
                by_id.emplace(f->people->guests[i].person.id, i);
            const auto name_of = [&](save::model::PeopleRef ref) -> std::optional<usize> {
                const auto it = by_id.find(ref.id);
                return ref && it != by_id.end() ? std::optional(it->second) : std::nullopt;
            };
            for (const save::model::GuestGroup& g : f->people->groups)
            {
                if (g.group_type != kFamilyGroup && !g.avatar)
                    continue;
                const std::optional<usize> leader = name_of(g.leader);
                std::u16string members;
                usize count = 0;
                for (const save::model::PeopleRef m : g.members)
                {
                    const std::optional<usize> member = name_of(m);
                    if (!member)
                        continue;
                    if (!members.empty())
                        members += u", ";
                    const auto member_facts = guest_facts(f, &f->people->guests[*member]);
                    members += info::person_name(&member_facts, strings);
                    ++count;
                }
                const auto leader_facts = guest_facts(f, &f->people->guests[*leader]);
                const std::u16string leader_name = leader ? info::person_name(&leader_facts, strings) : std::u16string(kDash);
                page->rows.push_back({ { leader_name, members, whole(static_cast<i64>(count)) }, { std::nullopt, std::nullopt, static_cast<f64>(count) }, leader ? management_row_id({ ManagementRow::Kind::Guest, *leader }) : management_row_id({ ManagementRow::Kind::None, page->rows.size() }) });
            }
        }

        // ----- attractions -----

        std::u16string whole_percent(f32 value)
        {
            return ascii(std::format("{} %", std::lround(value)));
        }

        void attraction_list(ManagementPage* page, AttractionListTab tab, const ManagementFacts* f, const StringTable* strings, const info::InfoUnits* units)
        {
            // Animals are not opened or closed, so their tab has no button for it.
            if (tab == AttractionListTab::Animals)
            {
                page->columns = {
                    { text(strings, "AttractionListDialogName"), 0, Align::Start, true }, { text(strings, "AttractionListDialogParameterStatus"), 140, Align::Start, true }, { text(strings, "WildAnimal_Species"), 120, Align::Start, true }, { text(strings, "WildAnimal_Healthiness"), 90, Align::End, true }, { text(strings, "WildAnimal_Pregnant"), 76, Align::Start, true },
                };
                page->sort = 0;
                if (!f->animals)
                    return;
                const auto species = [&](std::string_view symbol) {
                    const std::string_view key = f->species_name ? f->species_name(symbol) : std::string_view { };
                    return key.empty() ? std::u16string(kDash) : std::u16string(strings->get_ignoring_case(key));
                };
                for (const ListedAnimal& a : f->animals())
                    page->rows.push_back({ { a.name, text(strings, a.doing), species(a.species), whole_percent(a.health.value * units::kPercent), text(strings, a.pregnant ? "Yes" : "No") }, { std::nullopt, std::nullopt, std::nullopt, a.health.value, a.pregnant ? 1.0 : 0.0 }, management_row_id({ ManagementRow::Kind::Animal, a.entity }) });
                return;
            }
            const bool rides = tab == AttractionListTab::Rides;
            // Chosen by eye: wide enough for a pool complex's status, which says how many are in it.
            units::Pixels status_width { 100 };
            if (tab == AttractionListTab::Pools || tab == AttractionListTab::All)
                status_width = { 240 };
            page->columns = {
                { text(strings, "AttractionListDialogName"), 0, Align::Start, true },
                { text(strings, "AttractionListDialogParameterStatus"), status_width, Align::Start, true },
                { text(strings, "AttractionListDialogParameterPopularity"), 88, Align::End, true },
                { text(strings, "AttractionListDialogParameterSatisfaction"), 100, Align::End, true },
            };
            // Chosen by eye: each heading fits beside the sort mark, with a gap before the next one.
            if (rides)
            {
                page->columns.push_back({ text(strings, "AttractionListDialogParameterQueueLength"), 104, Align::End, true });
                page->columns.push_back({ text(strings, "AttractionListDialogParameterQueueTime"), 92, Align::End, true });
                page->columns.push_back({ text(strings, "AttractionListDialogParameterReliability"), 92, Align::End, true });
                page->columns.push_back({ text(strings, "AttractionListDialogParameterDownTime"), 88, Align::End, true });
            }
            else
            {
                page->columns.push_back({ text(strings, "AttractionCustomersDialogLabel_TotalCustomers"), 128, Align::End, true });
                page->columns.push_back({ text(strings, "AttractionFinancesDialogLabel_TotalProfit"), 100, Align::End, true });
            }
            page->sort = 0;
            // Fans out open and close, for every attraction the page lists.
            page->buttons = { { "Attraction_General_OpenClose", { }, text(strings, "TT_AttractionListDialogIconOpenCloseAll"), true, { { "Attraction_Button_Open", text(strings, "TT_AttractionDialogIconOpenButton") }, { "Attraction_Button_Closed", text(strings, "TT_AttractionDialogIconClosedButton") } } } };
            if (f->rides == nullptr)
                return;
            const auto common_row = [&](const save::model::AttractionCommon& a, ManagementRow ref, info::Breakdowns breakdowns) {
                widgets::TableRow row { { info::attraction_name(&a, strings), info::attraction_status(&a, strings, breakdowns), whole_percent(a.popularity), whole_percent(a.satisfaction) }, { std::nullopt, std::nullopt, a.popularity, a.satisfaction }, management_row_id(ref) };
                return row;
            };
            const auto others = [&](widgets::TableRow& row, const save::model::AttractionCommon& a) {
                row.cells.push_back(whole(a.total_guests));
                row.keys.emplace_back(static_cast<f64>(a.total_guests));
                row.cells.push_back(money(units, a.total_profit));
                row.keys.emplace_back(static_cast<f64>(a.total_profit.value));
            };
            for (usize i = 0; i < f->rides->rides.size(); ++i)
            {
                const save::model::Ride& r = f->rides->rides[i];
                const bool facility = r.kind == save::model::RideKind::Special;
                const bool gallery = r.kind == save::model::RideKind::Gallery;
                const bool listed = tab == AttractionListTab::All || (tab == AttractionListTab::Rides && !facility && !gallery) || (tab == AttractionListTab::Facilities && facility) || (tab == AttractionListTab::Galleries && gallery);
                if (!listed || r.base.demolished)
                    continue;
                widgets::TableRow row = common_row(r.base, { ManagementRow::Kind::Ride, i }, gallery ? info::Breakdowns::Hidden : info::Breakdowns::Shown);
                if (rides)
                {
                    i64 queue = 0;
                    f32 wait = 0;
                    for (const save::model::Station& s : r.stations)
                    {
                        queue += s.queue_size;
                        wait += s.queue_time.value;
                    }
                    const f32 minutes = r.stations.empty() ? 0 : wait / static_cast<f32>(r.stations.size()) / 60;
                    row.cells.push_back(whole(queue));
                    row.keys.emplace_back(static_cast<f64>(queue));
                    row.cells.push_back(ascii(std::format("{} min", std::lround(minutes))));
                    row.keys.emplace_back(minutes);
                    row.cells.push_back(whole_percent(std::floor(r.breakdown.reliability)));
                    row.keys.emplace_back(r.breakdown.reliability);
                    row.cells.push_back(whole_percent(std::floor(r.breakdown.downtime_percent())));
                    row.keys.emplace_back(r.breakdown.downtime_percent());
                }
                else
                    others(row, r.base);
                page->rows.push_back(std::move(row));
            }
            if ((tab == AttractionListTab::Pools || tab == AttractionListTab::All) && f->pools)
            {
                for (const ListedPool& p : f->pools())
                {
                    // Open with people in it, the status says how many, worded for one to four and for more.
                    std::u16string status = text(strings, p.open ? "AttractionStatusOpen" : "AttractionStatusClosed");
                    if (p.open && p.people > 0)
                    {
                        status = text(strings, p.people <= 4 ? std::format("PeopleInPoolComplex{}", p.people) : std::string("PeopleInPoolComplexX"));
                        if (const auto mark = status.find(u'#'); mark != std::u16string::npos)
                            status.replace(mark, 1, ascii(std::to_string(p.people)));
                    }
                    page->rows.push_back({ { p.name.empty() ? text(strings, "PoolComplexDefaultName") + ascii(std::format(" {}", p.number)) : p.name, status, std::u16string(kDash), std::u16string(kDash), whole(p.takings.customers), money(units, p.takings.income) }, { std::nullopt, std::nullopt, std::nullopt, std::nullopt, static_cast<f64>(p.takings.customers), static_cast<f64>(p.takings.income.value) }, management_row_id({ ManagementRow::Kind::Pool, p.room }) });
                }
            }
            if (tab != AttractionListTab::Stalls && tab != AttractionListTab::All)
                return;
            for (usize i = 0; i < f->rides->stalls.size(); ++i)
            {
                if (f->rides->stalls[i].base.demolished)
                    continue;
                widgets::TableRow row = common_row(f->rides->stalls[i].base, { ManagementRow::Kind::Stall, i }, info::Breakdowns::Shown);
                others(row, f->rides->stalls[i].base);
                page->rows.push_back(std::move(row));
            }
        }

        // ----- objectives -----

        std::u16string condition_target(const save::model::Condition* c, const info::InfoUnits* units)
        {
            return c->value && c->kind != save::model::ConditionKind::RepayLoan ? goal_figure(c, *c->value, units) : std::u16string(kDash);
        }

        /// A goal's lines, on the objectives page and the challenges page alike: what is asked with whether it has
        /// been met, then what counts and when it is checked, then where the park stands on it now.
        void goal_lines(ManagementPage* page, const save::model::Condition* c, const ManagementFacts* f, const StringTable* strings, const info::InfoUnits* units)
        {
            const GoalNames names { .species = f->species_name, .theme = f->theme_title, .animals_in_park = f->animals_in_park, .zero_time = f->zero_time };
            const GoalText goal = goal_text(c, strings, units, &names);
            // A goal the simulation cannot judge yet says so, rather than looking merely unmet.
            const usize place = static_cast<usize>(c - f->park->objectives.conditions.data());
            const std::optional<simulation::GoalReading> reading = place < f->goals.size() ? std::optional(f->goals[place]) : std::nullopt;
            const std::string key(simulation::condition_name(c->kind));
            if (c->challenge)
            {
                std::u16string met(kDash);
                if (c->completed)
                    met = text(strings, "Objectives_Completed");
                else if (!simulation::judged(c->kind))
                    met = text(strings, kNotSimulated);
                else if (reading)
                    met = text(strings, reading->met ? kGoalMet : kGoalNotMet);
                page->lines.push_back({ .label = goal.asked, .value = std::move(met), .name = key });
            }
            else
            {
                // A scenario's goal reads as a heading with a tick box, ticked once it is met; a VIP's visit has
                // their route's footsteps by it.
                std::string icon;
                if (c->kind == save::model::ConditionKind::Vip)
                    icon = kVipIcon;
                page->lines.push_back({ .label = goal.asked, .name = key, .value_icon = std::move(icon), .ticked = c->completed });
                if (!c->completed && !simulation::judged(c->kind))
                    page->lines.push_back({ .label = text(strings, kNotSimulated), .name = std::string(kNotSimulated), .plain = true });
            }
            // Where the park stands on it now: the game's own line for the goals it has one for, put before when
            // the goal is checked as the game does; ours after for the rest.
            std::u16string current;
            if (!c->completed && reading && reading->now)
            {
                using enum save::model::ConditionKind;
                std::string_view current_key;
                switch (c->kind)
                {
                    case ThemedAttractions:
                        current_key = "ThemedAttractionsCondition_Current";
                        break;
                    case SceneryItems:
                        current_key = "NumSceneryItemsOfClassificationCondition_Current";
                        break;
                    case ItemsBought:
                        current_key = "NumItemsBoughtCondition_Current";
                        break;
                    case AnimalsOfSpecies:
                        current_key = "NumAnimalsOfSpeciesCondition_Current";
                        break;
                    case AnimalSalesProfit:
                        current_key = "AnimalSalesProfitCondition_Current";
                        break;
                    case Dung:
                        current_key = "DungTargetCondition_Current";
                        break;
                    case EscapedAnimals:
                        current_key = "EscapedAnimalsCondition_Current";
                        break;
                    case ViewingGalleries:
                        current_key = "ViewingGalleriesCondition_Current";
                        break;
                    case AnimalHealth:
                        current_key = "MinAnimalHealthCondition_Current";
                        break;
                    case AnimalsReleased:
                        current_key = "ReleaseAnimalsCondition_Current";
                        break;
                    case GalleryVisitors:
                        current_key = "EnclosureVisitorsCondition_Current";
                        break;
                    default:
                        break;
                }
                current = current_key.empty() ? std::u16string { } : text(strings, current_key);
                // The health line carries its own percent sign.
                if (const auto at = current.find(u'#'); at != std::u16string::npos)
                    current.replace(at, 1, c->kind == AnimalHealth ? whole(*reading->now) : goal_figure(c, *reading->now, units));
            }
            // A scenario goal's last line says when it is checked; a challenge's goals have none.
            const usize checked_at = c->challenge || goal.details.empty() ? goal.details.size() : goal.details.size() - 1;
            for (usize i = 0; i < goal.details.size(); ++i)
            {
                if (i == checked_at && !current.empty())
                    page->lines.push_back({ .label = current, .plain = true });
                page->lines.push_back({ .label = goal.details[i], .plain = true });
            }
            if (checked_at == goal.details.size() && !current.empty())
                page->lines.push_back({ .label = current, .plain = true });
            // How long a goal that must hold has held so far.
            if (c->completed || !reading)
                return;
            if (reading->now && current.empty())
                page->lines.push_back({ text(strings, kGoalNow), goal_figure(c, *reading->now, units) });
            if (c->months_to_hold > 0 && f->state != nullptr && reading->met)
                page->lines.push_back({ text(strings, kGoalHeld), ascii(std::format("{:.1f}", simulation::months_held(&*c, f->state->time))) });
        }

        void objectives(ManagementPage* page, const ManagementFacts* f, const StringTable* strings, const info::InfoUnits* units)
        {
            if (f->park == nullptr || f->park->objectives.conditions.empty())
            {
                page->note = text(strings, kNotRead);
                return;
            }
            // One page, as the game has it: the scenario's name and description, then each level under a band with
            // its hat. A level not reached yet shows a padlock and keeps its goals hidden; the others list theirs.
            page->scrolls = true;
            const save::model::Park& park = f->park->park;
            page->lines.push_back({ .label = park_name(&park, strings), .name = "ScenarioName", .large = true });
            std::u16string description = text(strings, park.scenario_description);
            if (description.empty())
                description = strings::to_utf16(park.scenario_description);
            if (!description.empty())
                page->lines.push_back({ .label = std::move(description), .name = "ScenarioDescription", .plain = true });
            const save::model::ObjectiveSet& set = f->park->objectives;
            const i32 playing = simulation::level_playing(&set);
            for (usize level = 0; level < kLevels.size(); ++level)
            {
                const auto at = static_cast<i32>(level);
                const bool locked = at > playing;
                page->lines.push_back({ .label = text(strings, kLevels[level].name), .name = std::string(kLevels[level].name), .icon = std::string(kLevels[level].icon), .value_icon = locked ? std::string(kLockIcon) : std::string { }, .large = true });
                if (locked)
                    continue;
                const auto objective = std::ranges::find_if(set.objectives, [&](const save::model::Objective& o) { return o.difficulty == at && o.objective_id == 0; });
                if (objective != set.objectives.end() && objective->prize_id > 0 && objective->prize_id < simulation::kApprenticePrize)
                    page->lines.push_back({ text(strings, "Objectives_Prize"), text(strings, simulation::prize_name(objective->prize_id)), false, "Objectives_Prize" });
                for (const save::model::Condition* c : set.conditions_for(at, 0))
                    goal_lines(page, c, f, strings, units);
            }
        }

        // ----- research -----

        void research(ManagementPage* page, usize tab, const ManagementFacts* f, const StringTable* strings, const info::InfoUnits* units)
        {
            if (f->research == nullptr)
            {
                page->note = text(strings, kNotRead);
                return;
            }
            const simulation::Research& r = *f->research;
            const auto name = [&](u64 id) {
                const std::u16string named = f->research_name ? text(strings, f->research_name(id)) : std::u16string { };
                return named.empty() ? std::u16string(kDash) : named;
            };
            // A row is told by its item's place in the park's content, which stays put while the park is open.
            const auto row_id = [&](u64 id) {
                const std::span<const save::model::AssetRequirement> entries = f->park != nullptr ? std::span(f->park->content.entries) : std::span<const save::model::AssetRequirement> { };
                return management_row_id({ ManagementRow::Kind::None, static_cast<usize>(std::ranges::find(entries, id, &save::model::AssetRequirement::id) - entries.begin()) });
            };

            if (tab == kInventedTab)
            {
                // What was invented since the park file was made, newest first.
                page->columns = {
                    { text(strings, "AttractionListDialogName"), 0, Align::Start, true },
                    { text(strings, "Research_TT_InventedOn"), 110, Align::Start, true },
                };
                for (usize i = 0; i < r.invented.size(); ++i)
                {
                    const f32 at = i < r.invented_at.size() ? r.invented_at[i] : 0;
                    const save::model::CalendarDate date = save::model::GameClock::date_at(at, f->zero_time);
                    page->rows.push_back({ { name(r.invented[i]), i < r.invented_at.size() ? date_text(strings, date.day, date.month, static_cast<i32>(date.year + 1)) : std::u16string(kDash) }, { std::nullopt, static_cast<f64>(i) }, row_id(r.invented[i]) });
                }
                page->sort = 1;
                page->sort_descending = true;
                if (r.invented.empty())
                    page->note = text(strings, kNothingYet);
                return;
            }
            // What is under way, how far it has got and about how long it has to go at this budget, or that nothing is
            // left.
            const auto progress = f->research_left ? simulation::research_progress(&r, *f->research_left) : std::nullopt;
            const bool done = f->research_left && f->research_left->empty();
            page->lines.push_back({ text(strings, r.focus ? kFocused : kResearching), done ? text(strings, kNothingLeft) : progress ? name(progress->id) : std::u16string(kDash), false, std::string(kResearching) });
            if (progress && !done)
            {
                std::u16string left = progress->months ? text(strings, *progress->months == 1 ? kMonthLeft : kMonthsLeft) : std::u16string(kDash);
                if (const auto at = left.find(u'#'); at != std::u16string::npos)
                    left.replace(at, 1, whole(*progress->months));
                page->lines.push_back({ .label = std::move(left), .value = share(progress->done), .name = std::string(kMonthsLeft), .bar = progress->done });
            }

            if (tab == kComingTab)
            {
                // The cheapest few of each area, which the player may focus research on at a higher cost.
                page->columns = {
                    { text(strings, "AttractionListDialogName"), 0, Align::Start, true },
                    { text(strings, "Rct3pp_Research_Area"), 130, Align::Start, true },
                    { text(strings, "Rct3pp_Research_Cost"), 60, Align::End, true },
                };
                const std::vector<simulation::ResearchItem> coming = f->research_left ? simulation::research_preview(&r, *f->research_left, kComingPerArea) : std::vector<simulation::ResearchItem> { };
                for (const simulation::ResearchItem& i : coming)
                    page->rows.push_back({ { name(i.id), text(strings, kResearchAreas.at(static_cast<usize>(i.area))), money(units, i.cost) }, { std::nullopt, static_cast<f64>(i.area), static_cast<f64>(i.cost.value) }, row_id(i.id) });
                const auto picked = std::ranges::find(coming, f->research_pick, [](const simulation::ResearchItem& i) { return std::optional(i.id); });
                std::u16string focus = text(strings, kFocus);
                if (const auto at = focus.find(u"%AMOUNT%"); at != std::u16string::npos)
                    focus.replace(at, 8, picked != coming.end() ? money(units, simulation::research_cost(&*picked, true)) : std::u16string(kDash));
                page->buttons.push_back({ .text = std::move(focus), .enabled = picked != coming.end(), .key = std::string(kFocus) });
                page->buttons.push_back({ .text = text(strings, kUnfocus), .enabled = r.focus.has_value(), .key = std::string(kUnfocus) });
                if (done)
                    page->note = text(strings, kNothingLeft);
                return;
            }

            page->controls.push_back({ .id = kResearchBudgetControl, .name = "Research_Label_Budget", .kind = info::InfoControlKind::Number, .label = text(strings, "Research_Label_Budget"), .value = static_cast<i32>(std::clamp<i64>(r.budget.value, 0, kMostResearchBudget)), .maximum = kMostResearchBudget, .step = kResearchBudgetStep, .shown = money(units, r.budget), .help = text(strings, "Research_TT_AdjustBudget") });
            page->controls.push_back({ .id = -1, .name = "Research_Label_TechTree", .kind = info::InfoControlKind::Words, .label = text(strings, "Research_Label_TechTree") });
            // The areas the park keeps a priority for, and any other that has something left to invent.
            for (usize i = 0; i < kResearchAreas.size(); ++i)
            {
                const bool left = f->research_left && std::ranges::any_of(*f->research_left, [&](const simulation::ResearchItem& item) { return static_cast<usize>(item.area) == i; });
                if (i >= r.priorities.size() && !left)
                    continue;
                const f32 priority = i < r.priorities.size() ? std::clamp(r.priorities[i], 0.0f, 1.0f) : 1.0f;
                page->controls.push_back({ .id = kFirstPriorityControl + static_cast<i32>(i), .name = std::string(kResearchAreas.at(i)), .kind = info::InfoControlKind::Bar, .label = text(strings, kResearchAreas.at(i)), .value = static_cast<i32>(std::lround(priority * 100)), .maximum = 100, .shown = share(priority), .help = text(strings, "Research_TT_PriorityBar") });
            }
        }

        // ----- challenges -----

        /// A challenge's text by `key`, whatever the case of the key's letters (the files spell some differently).
        std::u16string challenge_key_text(const StringTable* strings, std::string_view key)
        {
            const std::u16string_view found = strings->get_ignoring_case(key);
            return found.empty() ? strings::to_utf16(key) : std::u16string(found);
        }

        /// Whole days, as "# days".
        std::u16string days(i64 n, const StringTable* strings)
        {
            std::u16string shown = text(strings, n == 1 ? "OneDay" : "ManyDays");
            if (const auto at = shown.find(u'#'); at != std::u16string::npos)
                shown.replace(at, 1, whole(n));
            return shown;
        }

        void challenges(ManagementPage* page, const ManagementFacts* f, const StringTable* strings, const info::InfoUnits* units)
        {
            if (f->park == nullptr)
            {
                page->note = text(strings, kNotRead);
                return;
            }
            // The challenge running, how long it has left, and each of its goals as the objectives page shows one.
            const save::model::ObjectiveSet& set = f->park->objectives;
            const auto running = std::ranges::find(set.challenges, save::model::ChallengeState::Running, &save::model::Challenge::state);
            if (running == set.challenges.end())
            {
                page->note = text(strings, "ChallengeWindow_NoChallenge");
                return;
            }
            const save::model::Challenge& c = *running;
            page->lines.push_back({ text(strings, "ChallengeWindow_CurrentChallenge"), challenge_key_text(strings, c.name_key), false, "ChallengeWindow_CurrentChallenge" });
            page->lines.push_back({ text(strings, "ChallengeWindow_TimeLimit"), days(std::lround(c.time_limit), strings), false, "ChallengeWindow_TimeLimit" });
            page->lines.push_back({ text(strings, "ChallengeWindow_TimeRemaining"), days(std::max<i64>(0, static_cast<i64>(std::ceil(c.time_remaining / simulation::kChallengeDay))), strings), false, "ChallengeWindow_TimeRemaining" });
            for (const save::model::Condition& g : set.conditions)
                if (g.challenge == c.challenge_id)
                    goal_lines(page, &g, f, strings, units);
            page->note = challenge_text(&set, static_cast<usize>(running - set.challenges.begin()), strings, units);
        }
    } // namespace

    std::u16string park_name(const save::model::Park* park, const StringTable* strings)
    {
        if (const auto found = strings->get(park->name); !park->name.empty() && !found.empty())
            return std::u16string(found);
        // A sandbox's scenario is named by its own text.
        const std::string_view key = park->scenario_name == "#SANDBOX#" ? std::string_view("SandboxScenario_Name") : std::string_view(park->scenario_name);
        const auto found = strings->get(key);
        const std::u16string scenario = !key.empty() && !found.empty() ? std::u16string(found) : strings::to_utf16(park->scenario_name);
        if (park->name.empty())
            return scenario.empty() ? std::u16string(kDash) : scenario;
        std::u16string name = strings::to_utf16(park->name);
        constexpr std::u16string_view kMe = u"#ME#";
        for (auto at = name.find(kMe); at != std::u16string::npos; at = name.find(kMe, at + scenario.size()))
            name.replace(at, kMe.size(), scenario);
        return name;
    }

    std::u16string challenge_text(const save::model::ObjectiveSet* set, usize which, const StringTable* strings, const info::InfoUnits* units)
    {
        const save::model::Challenge& c = set->challenges.at(which);
        std::u16string description = challenge_key_text(strings, c.description_key);
        constexpr std::u16string_view kAmount = u"%AMOUNT1%";
        const auto first = std::ranges::find(set->conditions, std::optional(c.challenge_id), &save::model::Condition::challenge);
        if (const auto at = description.find(kAmount); at != std::u16string::npos && first != set->conditions.end())
            description.replace(at, kAmount.size(), condition_target(&*first, units));
        const std::u16string prizes = challenge_prizes_text(&c, PrizesTold::Offered, strings, units);
        return challenge_key_text(strings, c.name_key) + u"\n" + description + (prizes.empty() ? u"" : u"\n\n" + prizes);
    }

    std::u16string challenge_prizes_text(const save::model::Challenge* c, PrizesTold told, const StringTable* strings, const info::InfoUnits* units)
    {
        std::vector<std::u16string> lines;
        if (c->prize_cash > 0)
        {
            std::u16string cash = text(strings, "ChallengePrize_Cash");
            if (const auto at = cash.find(u'#'); at != std::u16string::npos)
                cash.replace(at, 1, money(units, units::Money { c->prize_cash }));
            lines.push_back(std::move(cash));
        }
        if (c->prize_research_boost > 0)
            lines.push_back(text(strings, "ChallengePrize_ResearchBoost"));
        constexpr std::array<std::string_view, 4> kPublicity = { "ChallengePrize_PublicitySmall", "ChallengePrize_PublicityMedium", "ChallengePrize_PublicityLarge", "ChallengePrize_PublicityHuge" };
        if (c->prize_publicity > 0)
            lines.push_back(text(strings, std::cmp_less_equal(c->prize_publicity, kPublicity.size()) ? kPublicity[static_cast<usize>(c->prize_publicity - 1)] : "ChallengePrize_PublicityUnspecified"));
        if (lines.empty())
            return { };
        std::u16string shown = told == PrizesTold::Offered ? text(strings, "ChallengeSetupDialog_Prizes") : text(strings, lines.size() == 1 ? "ChallengePrize_OnePrize" : "ChallengePrize_MultiplePrizes");
        for (const std::u16string& line : lines)
            shown += u"\n- " + line;
        return shown;
    }

    std::optional<ManagementTopic> management_topic(park_view::ToolItem item)
    {
        switch (item)
        {
            case park_view::ToolItem::ParkOperations:
                return ManagementTopic::ParkOperations;
            case park_view::ToolItem::Finances:
                return ManagementTopic::Finances;
            case park_view::ToolItem::Staff:
                return ManagementTopic::Staff;
            case park_view::ToolItem::Guests:
                return ManagementTopic::Guests;
            case park_view::ToolItem::Attractions:
                return ManagementTopic::Attractions;
            case park_view::ToolItem::Objectives:
                return ManagementTopic::Objectives;
            case park_view::ToolItem::Research:
                return ManagementTopic::Research;
            case park_view::ToolItem::Challenges:
                return ManagementTopic::Challenges;
            default:
                return std::nullopt;
        }
    }

    ManagementLayout management_layout(ManagementTopic topic)
    {
        switch (topic)
        {
            case ManagementTopic::ParkOperations:
                return { "Man_Park", "PID_Title", 481, 300 };
            case ManagementTopic::Finances:
                // Chosen by eye: room for the ledger's five month columns beside its line names.
                return { "Man_Finances", "FinancialManagement_Title", 640, 560 };
            case ManagementTopic::Staff:
                return { "Man_Staff", "Staff_Title", 520, 420 };
            case ManagementTopic::Guests:
                return { "Man_Guests", "Man_GuestsHelp", 480, 500 };
            case ManagementTopic::Attractions:
                // Chosen by eye: room for the rides' seven figures beside a long ride name.
                return { "Man_Rides", "AttractionListDialog_Title", 960, 420 };
            case ManagementTopic::Objectives:
                return { "Man_Objectives", "Objectives_DialogTitle", 480, 460 };
            case ManagementTopic::Research:
                return { "Man_Research", "Research_Title", 420, 380 };
            case ManagementTopic::Challenges:
            case ManagementTopic::Count_:
                break;
        }
        return { "Man_Challenges", "ChallengeWindow_Title", 460, 320 };
    }

    FinancePage finance_page(usize tab, bool original)
    {
        if (original)
            return kOriginalFinanceTabs.at(std::min(tab, kOriginalFinanceTabs.size() - 1)).page;
        return kFinanceTabs.at(std::min(tab, kFinanceTabs.size() - 1)).page;
    }

    std::vector<ManagementTab> management_tabs(ManagementTopic topic, const StringTable* strings, const info::InfoUnits* units)
    {
        switch (topic)
        {
            case ManagementTopic::ParkOperations:
                return tabs(&kParkTabs, strings);
            case ManagementTopic::Finances:
                return units->original_finances ? tabs(&kOriginalFinanceTabs, strings) : tabs(&kFinanceTabs, strings);
            case ManagementTopic::Guests:
                return tabs(&kGuestTabs, strings);
            case ManagementTopic::Attractions:
                return tabs(&kAttractionTabs, strings);
            case ManagementTopic::Objectives: // One page
                return { };
            case ManagementTopic::Research:
                return tabs(&kResearchTabs, strings);
            case ManagementTopic::Staff: // A window of its own (staff_roster.hpp)
                return { };
            case ManagementTopic::Challenges:
            case ManagementTopic::Count_:
                break;
        }
        return tabs(&kChallengeTabs, strings);
    }

    std::string ledger_csv(const ManagementFacts* f, const StringTable* strings)
    {
        const save::model::Finance* m = f->park != nullptr && f->park->has_finance ? &f->park->finance : nullptr;
        if (m == nullptr || m->ledger.empty())
            return { };
        // Text goes in quotes, any quote in it doubled, so commas in names keep to their cell.
        const auto quoted = [](std::u16string_view text) {
            std::string out = "\"";
            for (const char c : strings::to_utf8(text))
                out += c == '"' ? std::string("\"\"") : std::string(1, c);
            return out + "\"";
        };
        std::string csv = quoted(text(strings, kLedgerMonth));
        for (const LedgerRow& row : kLedger)
            csv += "," + quoted(text(strings, row.key));
        csv += "\n";
        const save::model::CalendarDate now = f->state != nullptr ? f->state->date : f->park->clock.date();
        for (usize p = m->ledger.size(); p-- > 0;)
        {
            csv += quoted(ledger_month(strings, now, p));
            for (const LedgerRow& row : kLedger)
            {
                csv += ",";
                // As a statement reads: money in above nought. A line the park does not have is left empty.
                if (const std::optional<i64> v = ledger_value(&m->ledger[p], &row))
                    csv += std::format("{}{}.{:02}", *v > 0 ? "-" : "", std::abs(*v) / 100, std::abs(*v) % 100);
            }
            csv += "\n";
        }
        return csv;
    }

    std::optional<save::model::CampaignKind> campaign_kind_shown(const ManagementFacts* facts)
    {
        const std::span<const save::model::Campaign> running = facts->park != nullptr ? std::span(facts->park->campaigns) : std::span<const save::model::Campaign> { };
        const auto free = [&](save::model::CampaignKind kind) { return !std::ranges::contains(running, kind, &save::model::Campaign::kind); };
        if (free(facts->campaign.kind))
            return facts->campaign.kind;
        for (usize i = 0; i < save::model::kCampaignKinds; ++i)
            if (free(static_cast<save::model::CampaignKind>(i)))
                return static_cast<save::model::CampaignKind>(i);
        return std::nullopt;
    }

    std::optional<simulation::park::CampaignOrder> campaign_order(const ManagementFacts* facts)
    {
        const std::optional<save::model::CampaignKind> kind = campaign_kind_shown(facts);
        if (!kind || facts->park == nullptr)
            return std::nullopt;
        simulation::park::CampaignOrder order { .kind = *kind, .weeks = facts->campaign.weeks };
        if (*kind == save::model::CampaignKind::AttractionVouchers && facts->rides != nullptr && !facts->rides->rides.empty())
            order.attraction = facts->rides->rides[std::min(facts->campaign.ride, facts->rides->rides.size() - 1)].base.id;
        if (!simulation::park::may_start_campaign(facts->park->campaigns, &order))
            return std::nullopt;
        return order;
    }

    ManagementPage management_page(ManagementTopic topic, usize tab, const ManagementFacts* facts, const StringTable* strings, const info::InfoUnits* units)
    {
        ManagementPage page;
        switch (topic)
        {
            case ManagementTopic::ParkOperations:
                if (tab == 0)
                    park_view(&page, facts, strings, units);
                else if (tab == 1)
                    park_graphs(&page, facts, strings, units);
                else if (tab == kCampaignsTab)
                    park_campaigns(&page, facts, strings, units);
                else if (tab == kAwardsTab)
                    park_awards(&page, facts, strings);
                else
                    park_rating(&page, facts, strings);
                break;
            case ManagementTopic::Finances:
                switch (finance_page(tab, units->original_finances))
                {
                    case FinancePage::Summary:
                        finance_summary(&page, facts, strings, units);
                        break;
                    case FinancePage::Ledger:
                        finance_ledger(&page, facts, strings, units);
                        break;
                    case FinancePage::Graphs:
                        finance_graphs(&page, facts, strings, units);
                        break;
                    case FinancePage::Loan:
                        finance_loan(&page, facts, strings, units);
                        break;
                    case FinancePage::Attractions:
                        finance_attractions(&page, facts, strings, units);
                        break;
                }
                break;
            case ManagementTopic::Staff: // A window of its own (staff_roster.hpp)
                break;
            case ManagementTopic::Guests:
                if (tab == 0)
                    guest_list(&page, facts, strings, units);
                else if (tab == 1)
                    guest_summary(&page, facts, strings);
                else if (tab == 2)
                    guest_stats(&page, facts, strings);
                else
                    guest_families(&page, facts, strings);
                break;
            case ManagementTopic::Attractions:
                attraction_list(&page, static_cast<AttractionListTab>(std::min<usize>(tab, kAttractionTabs.size() - 1)), facts, strings, units);
                break;
            case ManagementTopic::Objectives:
                objectives(&page, facts, strings, units);
                break;
            case ManagementTopic::Research:
                research(&page, tab, facts, strings, units);
                break;
            case ManagementTopic::Challenges:
            case ManagementTopic::Count_:
                challenges(&page, facts, strings, units);
                break;
        }
        return page;
    }

    usize management_row_id(ManagementRow row)
    {
        return (static_cast<usize>(row.kind) << kRowKindShift) | (row.index & ((usize { 1 } << kRowKindShift) - 1));
    }

    ManagementRow management_row(usize id)
    {
        const auto kind = static_cast<u8>(id >> kRowKindShift);
        if (kind > static_cast<u8>(ManagementRow::Kind::None))
            return { };
        return { static_cast<ManagementRow::Kind>(kind), id & ((usize { 1 } << kRowKindShift) - 1) };
    }

} // namespace rct3::ui::screens::management
