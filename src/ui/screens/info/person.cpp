// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/info/person.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "save/model/park.hpp"
#include "simulation/day_clock.hpp"
#include "strings/unicode.hpp"
#include "ui/money_text.hpp"
#include "ui/save_text.hpp"
#include "ui/screens/info/scenery.hpp"
#include "ui/thought_text.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <span>
#include <utility>

namespace rct3::ui::screens::info
{

    namespace
    {
        constexpr std::array<PersonTabInfo, 8> kGuestTabs { {
            { PersonTab::General, 0, "Guest_Options", "GuestDetails_ViewHelp" },
            { PersonTab::Thoughts, 1, "Guest_Thoughts", "GuestDetails_ThoughtsHelp" },
            { PersonTab::Rides, 2, "Guest_Rides", "GuestDetails_RidesVisitedHelp" },
            { PersonTab::Carrying, 3, "Guest_Carrying", "GuestDetails_CarryingHelp" },
            { PersonTab::Stats, 4, "Guest_Stats", "GuestDetails_StatsHelp" },
            { PersonTab::Cash, 5, "Guest_Cash", "GuestDetails_CashHelp" },
            { PersonTab::Passport, 6, "Guest_Passport", "GuestDetails_PassportHelp" },
            { PersonTab::Party, 7, "Guest_Group", "GuestDetails_GroupHelp" },
        } };
        constexpr std::array<PersonTabInfo, 3> kStaffTabs { {
            { PersonTab::General, 0, "Staff_InfoIcon", "Staff_Details" },
            { PersonTab::Thoughts, 1, "Guest_Thoughts", "Staff_Thoughts" },
            { PersonTab::Stats, 2, "Guest_Stats", "Staff_Stats" },
        } };
        constexpr std::string_view kPaintIcon = "Attraction_Colour";
        /// The Train button's picture by the levels bought: a square filled for each.
        constexpr std::array<std::string_view, 4> kTrainingIcons { "Staff_Training0IconLarge", "Staff_Training1IconLarge", "Staff_Training2IconLarge", "Staff_Training3IconLarge" };

        constexpr f32 kPatrolChoiceWidth = 56;  ///< Chosen by eye: a brush or zone list on the patrol row
        constexpr f32 kPatrolButtonWidth = 150; ///< Chosen by eye: fill and copy, side by side under them
        constexpr f32 kNameWidth = 150;         ///< Chosen by eye: a short box, room for a long name

        /// A job's task: its flag bit and words.
        struct Task
        {
            i32 bit = 0;
            std::string_view label;
            std::string_view help;
            std::string_view icon; ///< The toggle's skin family, pressed in while the task is on
            bool inverted = false; ///< The bit is set when the task is off
        };
        // Mending is our own task (simulation::kLeaveBrokenTask), on in every park the game saved.
        constexpr std::array<Task, 4> kHandymanTasks { {
            { 0, "StaffTasks_SweepPaths", "StaffTasks_SweepPathsHelp", "Staff_TaskButtonShovel" },
            { 1, "StaffTasks_WaterGardens", "StaffTasks_WaterGardensHelp", "Staff_TaskButtonWater" },
            { 2, "StaffTasks_EmptyBins", "StaffTasks_EmptyBinsHelp", "Staff_TaskButtonBins" },
            { 3, "Rct3pp_MendPathItems", "Rct3pp_MendPathItemsHelp", "Staff_TaskButtonRepair", true },
        } };
        constexpr std::array<Task, 2> kMechanicTasks { {
            { 0, "StaffTasks_InspectRides", "StaffTasks_InspectRidesHelp", "Staff_TaskButtonInspect" },
            { 1, "StaffTasks_FixRides", "StaffTasks_FixRidesHelp", "Staff_TaskButtonRepair" },
        } };
        constexpr std::array<Task, 8> kInspectorTasks { {
            { 0, "StaffTasks_Evaluate_FlatRides", "StaffTasks_Evaluate_FlatRidesHelp", "Staff_TaskButtonEvalFlatRides" },
            { 1, "StaffTasks_Evaluate_RollerCoasters", "StaffTasks_Evaluate_RollerCoastersHelp", "Staff_TaskButtonEvalCoasters" },
            { 2, "StaffTasks_Evaluate_FoodDrinkStalls", "StaffTasks_Evaluate_FoodDrinkStallsHelp", "Staff_TaskButtonEvalFoodDrinkStalls" },
            { 3, "StaffTasks_Evaluate_SouvenirStalls", "StaffTasks_Evaluate_SouvenirStallsHelp", "Staff_TaskButtonEvalSouvenirStalls" },
            { 4, "StaffTasks_Evaluate_Vista", "StaffTasks_Evaluate_VistaHelp", "Staff_TaskButtonEvalVistas" },
            { 5, "StaffTasks_Evaluate_Staff", "StaffTasks_Evaluate_StaffHelp", "Staff_TaskButtonEvalStaff" },
            { 6, "StaffTasks_Evaluate_Pools", "StaffTasks_Evaluate_PoolsHelp", "Staff_TaskButtonEvalPools" },
            { 7, "StaffTasks_Evaluate_ViewingGalleries", "StaffTasks_Evaluate_ViewingGalleriesHelp", "Staff_TaskButtonEvalViewingGalleries" },
        } };
        constexpr std::array<Task, 2> kKeeperTasks { {
            { 0, "AnimalKeeper_ClearDung", "AnimalKeeper_ClearDungTT", "Staff_TaskButtonShovel" },
            { 1, "AnimalKeeper_FillTroughs", "AnimalKeeper_FillTroughsTT", "Staff_TaskButtonRefilTroughs" },
        } };

        struct Costume
        {
            std::string_view name; ///< String key
            std::string_view icon; ///< Skin of its head, the face of the costume tab
        };
        /// The costumes in the order of an entertainer's saved costume number.
        constexpr std::array<Costume, 7> kCostumes { {
            { "Entertainer_SubType_Panda", "EntertainerCostume_Panda" },
            { "Entertainer_SubType_Elephant", "EntertainerCostume_Elephant" },
            { "Entertainer_SubType_PumpkinHead", "EntertainerCostume_Pumpkin" },
            { "Entertainer_SubType_Alien", "EntertainerCostume_Alien" },
            { "Entertainer_SubType_Cowgirl", "EntertainerCostume_Cowgirl" },
            { "Entertainer_SubType_Shark", "EntertainerCostume_Shark" },
            { "Entertainer_SubType_Tiger", "EntertainerCostume_Tiger" },
        } };

        std::span<const Task> tasks(save::model::StaffKind kind)
        {
            using enum save::model::StaffKind;
            switch (kind)
            {
                case Handyman:
                    return kHandymanTasks;
                case Mechanic:
                    return kMechanicTasks;
                case AnimalKeeper:
                    return kKeeperTasks;
                case ParkInspector:
                    return kInspectorTasks;
                default:
                    return { };
            }
        }

        /// How many clothes the uniform of `kind` has colours for; 0 for none.
        usize uniform_pots(save::model::StaffKind kind)
        {
            using enum save::model::StaffKind;
            switch (kind)
            {
                case Handyman:
                case SecurityGuard:
                case Entertainer:
                    return 2;
                case Mechanic:
                case AnimalKeeper:
                    return 1;
                default:
                    return 0;
            }
        }

        std::string_view uniform_help(save::model::StaffKind kind)
        {
            if (kind == save::model::StaffKind::Entertainer)
                return "Staff_Costume_Colours";
            return uniform_pots(kind) == 1 ? "Staff_Uniform_Colour" : "Staff_Uniform_Colours";
        }

        /// The string of each kind of staff's job, in the order of save::model::StaffKind.
        constexpr std::array<std::string_view, 8> kJobNames = {
            "HandymanName", "MechanicName", "SecurityGuardName", "EntertainerName", "VendorName", "AnimalKeeperName", "LifeguardName", "ParkInspectorName",
        };
        constexpr std::string_view kJobMark = "%ME%"; ///< Where a staff name has its job's

        /// Words for a guest's liking of intense rides and their stomach, gentlest first.
        constexpr std::array<std::string_view, 4> kIntensityWords = { "PersonEditor_Gentle", "PersonEditor_Normal", "PersonEditor_Wild", "PersonEditor_Crazy" };
        constexpr std::string_view kToleranceWord = "RideRating";

        /// Lines of rides gone on and of thoughts at most: as many as the page has room for.
        constexpr usize kListLines = 6;
        using units::kPercent;
        constexpr i32 kMinutesPerHour = 60;

        std::u16string ascii(std::string_view s)
        {
            return { s.begin(), s.end() };
        }

        std::u16string text(const StringTable* strings, std::string_view key)
        {
            return std::u16string(strings->get(key));
        }

        void add(InfoPage* page, const StringTable* strings, std::string_view label, std::u16string value)
        {
            page->lines.push_back({ text(strings, label), std::move(value), false, std::string(label) });
        }

        /// A line that shares its row with the one beside it.
        void add_half(InfoPage* page, const StringTable* strings, std::string_view label, std::u16string value)
        {
            page->lines.push_back({ text(strings, label), std::move(value), true, std::string(label) });
        }

        std::u16string percent(f32 fraction)
        {
            return ascii(std::format("{} %", std::lround(std::clamp(fraction, 0.0f, 1.0f) * kPercent)));
        }

        std::u16string count(i32 n)
        {
            return ascii(std::to_string(n));
        }

        /// The attraction with the id `id`, if the park has it.
        const save::model::AttractionCommon* attraction(const PersonFacts* f, save::model::PeopleObjectId id)
        {
            if (f->rides == nullptr || id == 0)
                return nullptr;
            for (const save::model::Ride& r : f->rides->rides)
            {
                if (r.base.id == id)
                    return &r.base;
            }
            for (const save::model::Stall& s : f->rides->stalls)
            {
                if (s.base.id == id)
                    return &s.base;
            }
            return nullptr;
        }

        std::u16string attraction_called(const PersonFacts* f, save::model::PeopleObjectId id, const StringTable* strings)
        {
            if (const save::model::AttractionCommon* a = attraction(f, id))
                return attraction_name(a, strings);
            // A thought about a path item, such as a loudspeaker, names it as its own window does.
            const auto object = id == 0 ? f->objects.end() : std::ranges::find(f->objects, id, &save::model::PlacedObject::id);
            if (object == f->objects.end())
                return { };
            const SceneryFacts scenery_facts { .symbol = object->symbol };
            return scenery_name(&scenery_facts, strings);
        }

        std::u16string job(const save::model::Staff* s, const StringTable* strings)
        {
            const auto kind = static_cast<usize>(s->kind);
            return kind < kJobNames.size() ? text(strings, kJobNames[kind]) : std::u16string { };
        }

        std::string_view state_key(const save::model::Person* p, bool guest)
        {
            using enum save::model::PersonState;
            switch (p->state)
            {
                case Decision:
                    return "PersonState_Decision";
                case Dangling:
                    return "PersonState_Dangling";
                case FallToGround:
                    return "PersonState_FallToGround";
                case Drowning:
                    return "PersonState_Drowning";
                case Wandering:
                    return "PersonState_Wandering";
                case SelectingPosition:
                    return "PersonState_PosSelect";
                case Queueing:
                    return "PersonState_Queueing";
                case OnRide:
                    return "PersonState_OnRide";
                case ExitingRide:
                    return "PersonState_ExitingRide";
                case AtAttraction:
                    return "PersonState_UsingAttraction";
                case HeadingFor:
                    return "PersonState_HeadingFor";
                case Lost:
                    return "PersonState_Lost";
                case Rescued:
                    return "PersonState_Rescued";
                case Swimming:
                    return "PersonState_Swimming";
                case HighDive:
                    return "PersonState_HighDivingBoard";
                case Jacuzzi:
                    return "PersonState_Jacuzzi";
                case Fleeing:
                    return "PersonState_Fleeing";
                case Passport:
                    return "PersonState_GettingPassport";
            }
            if (!guest)
                return { };
            const auto own = p->guest_state();
            if (!own)
                return { };
            using enum save::model::GuestState;
            switch (*own)
            {
                case HeadingForBench:
                    return "PersonState_HeadingForBench";
                case WalkingToPark:
                    return "PersonState_WalkingToPark";
                case WalkingHome:
                    return "PersonState_WalkingHome";
                case HeadingForBin:
                    return "PersonState_HeadingForBin";
                case FollowingGroup:
                    return "PersonState_FollowingGroup";
                case AdmiringView:
                    return "PersonState_AdmiringView";
                case GettingAutograph:
                    return "PersonState_GettingAutograph";
                case WatchingFireworks:
                    return "PersonState_WatchingFireworks";
                case WatchingEntertainer:
                    return "PersonState_WatchingEntertainer";
            }
            return { };
        }

        std::string_view activity_key(const StaffActivity* a)
        {
            if (a->keeper)
                switch (*a->keeper)
                {
                    case simulation::KeeperJob::Filling:
                        return "AnimalKeeper_State_RefilTroughs";
                    case simulation::KeeperJob::Clearing:
                        return "AnimalKeeper_State_ClearDung";
                    case simulation::KeeperJob::Swapping:
                        return "AnimalKeeper_State_Swapping";
                    case simulation::KeeperJob::Idle:
                    case simulation::KeeperJob::Strolling:
                        return "AnimalKeeper_State_ClearDung_Patrol";
                }
            using enum simulation::StaffJob;
            switch (a->job)
            {
                case Sweep:
                    return "PersonState_SweepingLitter";
                case EmptyBin:
                    return "PersonState_EmptyingBin";
                case Mend:
                    return "Rct3pp_PersonState_Mending";
                case Water:
                    return "PersonState_WateringGarden";
                case Fix:
                    return "PersonState_FixingBrokenRide";
                case Inspect:
                    return "PersonState_InspectingRide";
                case Watch:
                    return "PersonState_Patrol";
                case Rest:
                    return "PersonState_Decision";
                case None:
                    break;
            }
            if (a->ride_broken)
                return *a->ride_broken ? "PersonState_HeadForBrokenRide" : "PersonState_HeadForInspectRide";
            return a->showing ? "PersonState_Entertaining" : "PersonState_Wandering";
        }

        /// A saved stay of `steps`, as hours and minutes of the park clock.
        std::u16string time_in_park(i32 steps)
        {
            const i32 m = static_cast<i32>(static_cast<f32>(std::max(steps, 0)) * save::model::kStayStepSeconds / simulation::kSecondsPerHour * kMinutesPerHour);
            return ascii(std::format("{}:{:02}", m / kMinutesPerHour, m % kMinutesPerHour));
        }

        void thoughts(InfoPage* page, const PersonFacts* f, const StringTable* strings)
        {
            std::vector<const save::model::Thought*> latest;
            for (const save::model::Thought& t : f->person()->thoughts)
            {
                if (!t.empty())
                    latest.push_back(&t);
            }
            std::ranges::stable_sort(latest, std::ranges::greater { }, &save::model::Thought::time);
            for (const save::model::Thought* t : latest)
            {
                if (page->lines.size() == kListLines)
                    break;
                if (std::u16string said = thought_text(strings, t->id, t->variant, attraction_called(f, t->about.id, strings)); !said.empty())
                    page->lines.push_back({ .label = u"\"" + said + u"\"", .value = { }, .icon = mood_icon(thought_mood(t->id)) });
            }
        }

        void rides(InfoPage* page, const save::model::Guest* g, const PersonFacts* f, const StringTable* strings)
        {
            std::u16string favourite = attraction_called(f, g->favourite_ride.id, strings);
            add(page, strings, "Guest_FavouriteRide", favourite.empty() ? text(strings, "Guest_NoFavouriteRide") : std::move(favourite));
            add(page, strings, "Guest_RidesBeenOn", count(g->counters.rides));
            // The latest first, each once.
            std::vector<save::model::PeopleObjectId> listed;
            for (auto it = g->person.attractions_visited.rbegin(); it != g->person.attractions_visited.rend() && page->lines.size() < kListLines; ++it)
            {
                if (std::ranges::contains(listed, it->id))
                    continue;
                listed.push_back(it->id);
                if (std::u16string name = attraction_called(f, it->id, strings); !name.empty())
                    page->lines.push_back({ std::move(name), { } });
            }
        }

        std::u16string item_called(const PersonFacts* f, save::model::PeopleRef ref, const StringTable* strings)
        {
            if (f->people == nullptr || ref.is_none())
                return { };
            const auto item = std::ranges::find(f->people->carried_items, ref.id, &save::model::CarriedItem::id);
            if (item == f->people->carried_items.end())
                return { };
            if (const auto found = strings->get(item->name); !found.empty())
                return std::u16string(found);
            return strings::to_utf16(item->name);
        }

        void carrying(InfoPage* page, const save::model::Guest* g, const PersonFacts* f, const StringTable* strings)
        {
            const save::model::ItemHolder* holder = nullptr;
            if (f->people != nullptr && !g->person.holder.is_none())
            {
                const auto it = std::ranges::find(f->people->holders, g->person.holder.id, &save::model::ItemHolder::id);
                if (it != f->people->holders.end())
                    holder = &*it;
            }
            const std::array<std::pair<std::string_view, save::model::PeopleRef>, 5> slots { {
                { "Guest_HolderHead", holder ? holder->head : save::model::PeopleRef { } },
                { "Guest_HolderLHand", holder ? holder->left_hand : save::model::PeopleRef { } },
                { "Guest_HolderRHand", holder ? holder->right_hand : save::model::PeopleRef { } },
                { "Guest_HolderLPocket", holder ? holder->left_pocket : save::model::PeopleRef { } },
                { "Guest_HolderRPocket", holder ? holder->right_pocket : save::model::PeopleRef { } },
            } };
            for (const auto& [label, ref] : slots)
            {
                std::u16string name = item_called(f, ref, strings);
                add(page, strings, label, name.empty() ? text(strings, "Guest_CarryingNothing") : std::move(name));
            }
        }

        void guest_stats(InfoPage* page, const save::model::Guest* g, const StringTable* strings)
        {
            add_half(page, strings, "Guest_Happiness", percent(g->mood_now.happiness));
            add_half(page, strings, "Guest_Energy", percent(g->mood_now.energy));
            add_half(page, strings, "Guest_Hunger", percent(1 - g->needs.food));
            add_half(page, strings, "Guest_Thirst", percent(1 - g->needs.drink));
            add_half(page, strings, "Guest_Toilet", percent(g->needs.toilet));
            add_half(page, strings, "Guest_Nausea", percent(g->mood_now.nausea));
            if (g->mood_now.sunburn)
                add_half(page, strings, "Guest_SunBurn", percent(*g->mood_now.sunburn));
        }

        void guest_general(InfoPage* page, const save::model::Guest* g, const StringTable* strings)
        {
            const auto liking = static_cast<usize>(g->ride_preference.intensity);
            if (liking < kIntensityWords.size())
                add(page, strings, "Guest_PreferredRideIntensity", text(strings, kIntensityWords[liking]));
            add(page, strings, "Guest_NauseaTolerance", text(strings, std::format("{}{}", kToleranceWord, static_cast<i32>(g->nausea_tolerance))));
            add(page, strings, "Guest_TimeInPark", time_in_park(g->counters.stay_steps));
        }

        void staff_stats(InfoPage* page, const PersonFacts* f, const StringTable* strings, const InfoUnits* units)
        {
            const save::model::Staff& s = *f->staff;
            const std::optional<u32> items_mended = f->items_mended;
            // Staff a scenario starts with were hired before its calendar began: they show its first day.
            const save::model::CalendarDate hired = save::model::GameClock::date_at(s.person.start_time, f->zero_time);
            add(page, strings, "Employee_DateHired", date_text(strings, hired.day, hired.month, static_cast<i32>(hired.year + 1)));
            // The wage as money, stepped a level at a time by the arrows after it.
            InfoControl wage;
            wage.id = person_control(PersonControl::Wage);
            wage.name = "Employee_Wage";
            wage.kind = InfoControlKind::Number;
            wage.label = text(strings, "Employee_Wage");
            wage.value = std::clamp(s.wage_level, 0, 2);
            wage.maximum = 2;
            if (f->wage)
                wage.shown = money_text(&units->currency, *f->wage);
            page->controls.push_back(std::move(wage));
            page->controls_after = page->lines.size();
            add(page, strings, "StaffWindow_LazinessColumnHelp", percent(s.laziness));
            // How they feel, as a face, as the staff list shows it.
            constexpr std::array<std::string_view, 3> kFaces { "Staff_MoodOKIcon", "Staff_MoodHappyIcon", "Staff_MoodSadIcon" }; // By Mood
            const auto mood = std::to_underlying(happiness_mood(s.happiness));
            page->lines.push_back({ .label = text(strings, "Guest_Happiness"), .value = { }, .name = "Guest_Happiness", .value_icon = std::string(kFaces[mood]) });
            add(page, strings, "StaffWindow_SortBy_Warnings", count(s.warnings));
            if (const auto* w = std::get_if<save::model::HandymanWork>(&s.work))
            {
                add(page, strings, "Handyman_PathsSwept", count(w->paths_swept));
                add(page, strings, "Handyman_GardensWatered", count(w->gardens_watered));
                add(page, strings, "Handyman_BinsEmptied", count(w->bins_emptied));
                add(page, strings, "Handyman_GrassMown", count(w->grass_mown));
                if (items_mended)
                    add(page, strings, "Rct3pp_ItemsMended", count(static_cast<i32>(*items_mended)));
            }
            else if (const auto* m = std::get_if<save::model::MechanicWork>(&s.work))
            {
                add(page, strings, "Mechanic_RidesInspected", count(m->objects_inspected));
                add(page, strings, "Mechanic_RidesFixed", count(m->objects_fixed));
            }
            else if (const auto* k = std::get_if<save::model::KeeperWork>(&s.work))
            {
                add(page, strings, "AnimalKeeper_DungCleared", count(k->dung_cleared));
                add(page, strings, "AnimalKeeper_TroughsFilled", count(k->troughs_filled));
            }
            // The patrol area of one the simulation walks, and the paths no one in their job covers.
            if (f->patrol_tiles)
            {
                add(page, strings, "Rct3pp_PatrolTiles", *f->patrol_tiles > 0 ? ascii(std::to_string(*f->patrol_tiles)) : text(strings, "Rct3pp_PatrolWholePark"));
                if (f->uncovered_paths > 0)
                    add(page, strings, "Rct3pp_PatrolUncovered", ascii(std::to_string(f->uncovered_paths)));
            }
        }

        InfoControl name_control(const PersonFacts* f, const StringTable* strings)
        {
            InfoControl name;
            name.id = person_control(PersonControl::Name);
            name.name = "PersonName";
            name.kind = InfoControlKind::Text;
            name.text = person_name(f, strings);
            name.maximum = kLongestName;
            name.width = kNameWidth;
            return name;
        }

        /// Under the name, what they are doing; then the round buttons every person has: pick up, their thoughts
        /// to the messages and the highlight over them, the last two showing on or off.
        void person_buttons(InfoPage* page, const PersonFacts* f, const StringTable* strings, std::string_view pincer_help, std::string_view console_help)
        {
            const save::model::Person& p = *core::as_pointer(f->person());
            InfoControl& doing = page->controls.emplace_back();
            doing.name = "PersonDoing";
            doing.kind = InfoControlKind::Words;
            doing.label = person_doing(f, strings);
            const auto button = [&](PersonControl id, std::string name, std::string icon, std::string_view help) {
                InfoControl& b = page->controls.emplace_back();
                b.id = person_control(id);
                b.name = std::move(name);
                b.kind = InfoControlKind::Button;
                b.icon = std::move(icon);
                b.beside = id != PersonControl::PickUp;
                b.help = text(strings, help);
            };
            button(PersonControl::PickUp, "PickUp", "Staff_MovePincerLarge", pincer_help);
            button(PersonControl::ToConsole, std::string(console_help), p.thoughts_to_console ? "Staff_ThoughtsToConsoleLarge_On" : "Staff_ThoughtsToConsoleLarge_Off", console_help);
            button(PersonControl::Highlight, "Guest_ShowHighlightAbove", p.highlight ? "Person_AvatarStyleHighlight_On" : "Person_AvatarStyleHighlight_Off", "Guest_ShowHighlightAbove");
        }

        /// While their patrol area is painted, rows under the buttons: how wide a stroke is, the shared zone
        /// they are on, then buttons filling the area's box and giving it to the rest of their job.
        void patrol(InfoPage* page, const PersonFacts* facts, const StringTable* strings)
        {
            InfoControl brush;
            brush.id = person_control(PersonControl::PatrolBrush);
            brush.name = "Rct3pp_PatrolBrush";
            brush.kind = InfoControlKind::Choice;
            brush.label = text(strings, "Rct3pp_PatrolBrush");
            for (const i32 across : kPatrolBrushes)
                brush.items.push_back(ascii(std::format("{0} x {0}", across)));
            brush.value = facts->patrol_brush;
            brush.width = kPatrolChoiceWidth;
            page->controls.push_back(std::move(brush));
            InfoControl zone;
            zone.id = person_control(PersonControl::PatrolZone);
            zone.name = "Rct3pp_PatrolZone";
            zone.kind = InfoControlKind::Choice;
            zone.label = text(strings, "Rct3pp_PatrolZone");
            zone.items.push_back(text(strings, "Rct3pp_PatrolNoZone"));
            for (u32 z = 1; z <= kPatrolZones; ++z)
                zone.items.push_back(ascii(std::to_string(z)));
            zone.value = static_cast<i32>(facts->patrol_zone);
            zone.width = kPatrolChoiceWidth;
            zone.beside = true;
            page->controls.push_back(std::move(zone));
            for (const auto& [id, key] : { std::pair { PersonControl::PatrolFill, "Rct3pp_PatrolFill" }, std::pair { PersonControl::PatrolCopy, "Rct3pp_PatrolCopy" } })
            {
                InfoControl button;
                button.id = person_control(id);
                button.name = key;
                button.kind = InfoControlKind::Button;
                button.text = text(strings, key);
                button.width = kPatrolButtonWidth;
                button.beside = id == PersonControl::PatrolCopy; // A row of their own, under the lists
                page->controls.push_back(std::move(button));
            }
        }

        void staff_general(InfoPage* page, const PersonFacts* f, const StringTable* strings, const InfoUnits* units)
        {
            const save::model::Staff& s = *f->staff;
            page->bare = true;
            page->controls.push_back(name_control(f, strings));
            // One row of round buttons under the name and what they are doing.
            person_buttons(page, f, strings, "Employee_Name_Pincer", "Employee_Name_ThoughtsToConsole");
            const auto button = [&](PersonControl id, std::string_view icon, std::string_view help, bool enabled = true) -> InfoControl& { return page->controls.emplace_back(InfoControl { .id = person_control(id), .name = std::string(icon), .kind = InfoControlKind::Button, .icon = std::string(icon), .enabled = enabled, .beside = true, .help = text(strings, help) }); };
            // The park's inspector is not the player's to manage: no patrol, warning, sacking or training.
            if (s.kind == save::model::StaffKind::ParkInspector)
                return;
            // Held down while their area is being painted, with the button that clears it beside it.
            if (f->patrol_tiles)
                button(PersonControl::PatrolEdit, "Staff_PatrolAreaLarge", f->painting_patrol ? "StaffWindow_FinishEditingPatrolAreaHelp" : "StaffWindow_EditPatrolAreaHelp").value = f->painting_patrol ? 1 : 0;
            if (f->patrol_tiles && f->painting_patrol)
                button(PersonControl::PatrolClear, "PathEditor_Freeform", "StaffWindow_ClearPatrolAreaHelp");
            button(PersonControl::Warn, "Staff_WarnIconLarge", "StaffWindow_DisciplineHelp", s.warnings < kMostWarnings);
            button(PersonControl::Sack, "Staff_SackIconLarge", "StaffWindow_SackHelp");
            // Its squares fill a level at a time, as the training is bought.
            const i32 level = std::clamp(s.training, 0, kMostTraining);
            InfoControl& train = button(PersonControl::Train, kTrainingIcons[static_cast<usize>(level)], "StaffWindow_TrainHelp", level < kMostTraining);
            train.name = "StaffWindow_TrainHelp";
            if (level < kMostTraining)
            {
                std::u16string cost = text(strings, "StaffWindow_TrainingText1");
                if (const auto at = cost.find(u"%AMOUNT%"); at != std::u16string::npos)
                    cost.replace(at, std::u16string_view(u"%AMOUNT%").size(), money_text(&units->currency, f->training_cost));
                train.help += u" " + cost;
            }
            if (f->patrol_tiles && f->painting_patrol)
                patrol(page, f, strings);
        }

        void staff_tasks(InfoPage* page, const save::model::Staff* s, const StringTable* strings)
        {
            for (const Task& t : tasks(s->kind))
            {
                InfoControl tick;
                tick.id = person_control(PersonControl::Task, t.bit);
                tick.name = t.label;
                tick.kind = InfoControlKind::Tick;
                tick.label = text(strings, t.label);
                tick.icon = t.icon;
                tick.help = text(strings, t.help);
                tick.value = ((s->task_flags >> t.bit) & 1) != (t.inverted ? 1 : 0);
                page->controls.push_back(std::move(tick));
            }
        }

        void costume(InfoPage* page, const save::model::Staff* s, const StringTable* strings)
        {
            InfoControl c;
            c.id = person_control(PersonControl::Costume);
            c.name = "Entertainer_Costume_Text";
            c.kind = InfoControlKind::Choice;
            c.label = text(strings, "Entertainer_Costume_Text");
            for (const Costume& costume : kCostumes)
                c.items.push_back(text(strings, costume.name));
            c.value = s->person.sub_type < kCostumes.size() ? s->person.sub_type : -1;
            page->controls.push_back(std::move(c));
        }

        void passport(InfoPage* page, const PersonFacts::Passport* passport, const StringTable* strings)
        {
            // The page of stamps, then the gift: had, still so many stamps off, or no posts to get them at.
            page->stamps = passport->stamps;
            if (passport->gift)
                page->note = text(strings, "Passport_AlreadyGotGift");
            else if (!passport->posts)
                page->note = text(strings, "Passport_PlacePostsToGetStamps");
            else
            {
                page->note = text(strings, "Passport_NeedXMoreStampsToGetGift");
                const auto fill = [&](std::u16string_view mark, std::u16string_view value) {
                    if (const auto at = page->note.find(mark); at != std::u16string::npos)
                        page->note.replace(at, mark.size(), value);
                };
                fill(u"%GIFT%", strings->get(passport->gift_name));
                const std::string more = std::to_string(passport->stamps_for_gift - std::min(passport->stamps.size(), passport->stamps_for_gift));
                fill(u"%NUMBER%", std::u16string(more.begin(), more.end()));
            }
        }

    } // namespace

    std::vector<PersonTabInfo> person_tabs(const PersonFacts* facts)
    {
        if (facts->staff == nullptr)
            return { kGuestTabs.begin(), kGuestTabs.end() };
        std::vector<PersonTabInfo> tabs { kStaffTabs.begin(), kStaffTabs.end() };
        const save::model::StaffKind kind = facts->staff->kind;
        i32 slot = 3;
        if (!tasks(kind).empty())
            tabs.push_back({ PersonTab::Tasks, slot++, "Staff_Tools", "Staff_Tasks" });
        if (kind == save::model::StaffKind::Entertainer)
        {
            const usize worn = facts->staff->person.sub_type;
            tabs.push_back({ PersonTab::Costume, slot++, worn < kCostumes.size() ? kCostumes[worn].icon : kCostumes[0].icon, "Entertainer_Costume_Menu" });
        }
        if (const usize pots = uniform_pots(kind); pots > 0)
            tabs.push_back({ PersonTab::Uniform, slot++, kPaintIcon, uniform_help(kind), pots });
        return tabs;
    }

    std::u16string person_name(const PersonFacts* facts, const StringTable* strings)
    {
        const auto p = facts->person();
        if (!p)
            return { };
        const std::u16string work = facts->staff != nullptr ? job(facts->staff, strings) : std::u16string { };
        const std::string_view name = p->name;
        if (const auto mark = name.find(kJobMark); mark != std::string_view::npos)
            return strings::to_utf16(name.substr(0, mark)) + work + strings::to_utf16(name.substr(mark + kJobMark.size()));
        if (name.empty())
            return work;
        return strings::to_utf16(name);
    }

    std::u16string person_doing(const PersonFacts* facts, const StringTable* strings)
    {
        const auto p = facts->person();
        if (!p)
            return { };
        const std::string_view key = facts->activity ? activity_key(&*facts->activity) : state_key(&*p, facts->guest != nullptr);
        if (key.empty())
            return { };
        std::u16string doing = text(strings, key);
        if (p->state == save::model::PersonState::HeadingFor)
        {
            if (std::u16string where = attraction_called(facts, p->state_target.id, strings); !where.empty())
                doing += u" " + where;
        }
        return doing;
    }

    void cash_lines(InfoPage* page, std::span<const PersonFacts> who, const StringTable* strings, const InfoUnits* units)
    {
        const auto money = [&](i32 save::model::Cash::* field) {
            i64 sum = 0;
            for (const PersonFacts& f : who)
                sum += f.guest->cash.*field;
            return money_text(&units->currency, units::Money { sum });
        };
        add(page, strings, "Guest_CashInPocket", money(&save::model::Cash::current));
        add(page, strings, "Guest_CashSpent", money(&save::model::Cash::total_spent));
        // What the money went on, two to a row.
        add_half(page, strings, "Guest_SpentOnRides", money(&save::model::Cash::spent_rides));
        add_half(page, strings, "Guest_SpentOnFood", money(&save::model::Cash::spent_food));
        add_half(page, strings, "Guest_SpentOnDrink", money(&save::model::Cash::spent_drink));
        add_half(page, strings, "Guest_SpentOnSouvenirs", money(&save::model::Cash::spent_souvenirs));
        add(page, strings, "Guest_PaidToEnterPark", money(&save::model::Cash::spent_park_entry));
        add(page, strings, "Guest_CashWithdrawn", money(&save::model::Cash::withdrawn));
    }

    InfoPage person_page(PersonTab tab, const PersonFacts* facts, const StringTable* strings, const InfoUnits* units)
    {
        InfoPage page;
        if (!facts->person())
            return page;
        // A worker's window has no name over its pages, as the game's: the details page has it in its box.
        if (facts->staff == nullptr)
            page.title = person_name(facts, strings);
        switch (tab)
        {
            case PersonTab::General:
                if (facts->guest != nullptr)
                {
                    guest_general(&page, facts->guest, strings);
                    page.controls.push_back(name_control(facts, strings));
                    person_buttons(&page, facts, strings, "Guest_Name_Pincer", "Guest_Name_ThoughtsToConsole");
                }
                else if (facts->staff != nullptr)
                    staff_general(&page, facts, strings, units);
                break;
            case PersonTab::Thoughts:
                thoughts(&page, facts, strings);
                break;
            case PersonTab::Rides:
                if (facts->guest != nullptr)
                    rides(&page, facts->guest, facts, strings);
                break;
            case PersonTab::Carrying:
                if (facts->guest != nullptr)
                    carrying(&page, facts->guest, facts, strings);
                break;
            case PersonTab::Stats:
                if (facts->guest != nullptr)
                {
                    guest_stats(&page, facts->guest, strings);
                    if (facts->vip)
                    {
                        add_half(&page, strings, "VIP_Temprement", percent(facts->vip->first));
                        add_half(&page, strings, "VIP_ParkOpinion", percent(facts->vip->second));
                    }
                }
                else if (facts->staff != nullptr)
                    staff_stats(&page, facts, strings, units);
                break;
            case PersonTab::Cash:
                if (facts->guest != nullptr)
                    cash_lines(&page, { facts, 1 }, strings, units);
                break;
            case PersonTab::Passport:
                passport(&page, &facts->passport, strings);
                break;
            case PersonTab::Tasks:
                if (facts->staff != nullptr)
                    staff_tasks(&page, facts->staff, strings);
                break;
            case PersonTab::Costume:
                if (facts->staff != nullptr)
                    costume(&page, facts->staff, strings);
                break;
            case PersonTab::Uniform:
            case PersonTab::Party:
                break;
        }
        return page;
    }

} // namespace rct3::ui::screens::info
