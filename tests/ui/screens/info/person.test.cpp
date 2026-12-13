// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/info/person.hpp"

#include "core/types.hpp"
#include "save/model/park.hpp"

#include <algorithm>
#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::ui;
namespace units = rct3::units;
using namespace rct3::ui::screens;
using namespace rct3::ui::screens::info;

namespace
{
    StringTable table()
    {
        StringTable s;
        s.add("MechanicName", u"Fixer");
        s.add("PersonState_Queueing", u"Waiting");
        s.add("PersonState_HeadingFor", u"Off to");
        s.add("PersonState_Wandering", u"Strolling");
        s.add("PersonState_Patrol", u"On rounds");
        s.add("Guest_FavouriteRide", u"Best:");
        s.add("Guest_NoFavouriteRide", u"Nothing yet");
        s.add("Guest_RidesBeenOn", u"Rides:");
        s.add("Guest_HolderHead", u"Head:");
        s.add("Guest_HolderLHand", u"Left:");
        s.add("Guest_CarryingNothing", u"Empty");
        s.add("Guest_Happiness", u"Glad:");
        s.add("Guest_Hunger", u"Peckish:");
        s.add("Guest_CashInPocket", u"Purse:");
        s.add("Guest_SpentOnFood", u"Food");
        s.add("Mechanic_RidesFixed", u"Mended:");
        s.add("RideNameZoom", u"Zoom!");
        return s;
    }

    save::model::Ride ride(u64 id, std::string name)
    {
        save::model::Ride r;
        r.base.id = id;
        r.base.name = std::move(name);
        return r;
    }

    struct Park
    {
        save::model::PeopleModel people;
        save::model::RideModel rides;
    };

    Park sample_park()
    {
        Park p;
        p.rides.rides = { ride(7, "Twister"), ride(8, "#RideNameZoom#") };
        save::model::Guest& g = p.people.guests.emplace_back();
        g.person.name = "Ada";
        g.person.state = save::model::PersonState::HeadingFor;
        g.person.state_target = { 8 };
        g.person.holder = { 40 };
        g.person.attractions_visited = { { 7 }, { 8 }, { 7 } };
        g.favourite_ride = { 8 };
        g.counters.rides = 3;
        g.mood_now.happiness = 0.25f;
        g.needs.food = 0.9f;
        g.cash.current = 1250;
        save::model::ItemHolder& h = p.people.holders.emplace_back();
        h.id = 40;
        h.left_hand = { 41 };
        save::model::CarriedItem& item = p.people.carried_items.emplace_back();
        item.id = 41;
        item.name = "Balloon";
        save::model::Staff& s = p.people.staff.emplace_back();
        s.person.name = "%ME% 2";
        s.kind = save::model::StaffKind::Mechanic;
        s.work = save::model::MechanicWork { .info = { }, .objects_fixed = 5, .objects_inspected = 0, .state_timer = 0 };
        return p;
    }

    PersonFacts guest(const Park* p)
    {
        return { .guest = &p->people.guests[0], .people = &p->people, .rides = &p->rides };
    }

    PersonFacts staff(const Park* p)
    {
        return { .staff = &p->people.staff[0], .people = &p->people, .rides = &p->rides };
    }

    const InfoLine* line(const InfoPage* page, std::u16string_view label)
    {
        const auto it = std::ranges::find(page->lines, label, &InfoLine::label);
        return it == page->lines.end() ? nullptr : &*it;
    }

    std::u16string value(const InfoPage* page, std::u16string_view label)
    {
        const InfoLine* l = line(page, label);
        return l != nullptr ? l->value : u"(missing)";
    }
} // namespace

TEST_CASE("guests and staff have their own tabs, in the order of their places on the ring")
{
    const Park p = sample_park();
    const auto person_facts = guest(&p);
    const auto guests = person_tabs(&person_facts);
    const auto worker = staff(&p);
    const auto workers = person_tabs(&worker);
    CHECK(guests.size() > workers.size());
    CHECK(std::ranges::is_sorted(guests, { }, &PersonTabInfo::slot));
    CHECK(std::ranges::is_sorted(workers, { }, &PersonTabInfo::slot));
    CHECK_FALSE(std::ranges::contains(workers, PersonTab::Cash, &PersonTabInfo::tab));
}

TEST_CASE("a member of staff is named by their job where the save leaves its mark")
{
    const StringTable s = table();
    const Park p = sample_park();
    const auto person_facts = guest(&p);
    CHECK(person_name(&person_facts, &s) == u"Ada");
    const auto worker = staff(&p);
    CHECK(person_name(&worker, &s) == u"Fixer 2");
}

TEST_CASE("what a person is doing names where they are heading")
{
    const StringTable s = table();
    Park p = sample_park();
    const auto person_facts = guest(&p);
    CHECK(person_doing(&person_facts, &s) == u"Off to Zoom!");
    p.people.guests[0].person.state = save::model::PersonState::Wandering;
    const auto strolling_guest = guest(&p);
    CHECK(person_doing(&strolling_guest, &s) == u"Strolling");
    p.people.staff[0].person.state = save::model::PersonState::Wandering;
    const auto strolling_worker = staff(&p);
    CHECK(person_doing(&strolling_worker, &s) == u"Strolling"); // Workers rove as guests do
}

TEST_CASE("what a worker the simulation walks is doing comes from the job in hand, not the save")
{
    StringTable s = table();
    s.add("PersonState_SweepingLitter", u"Brushing");
    s.add("PersonState_FixingBrokenRide", u"Mending a ride");
    s.add("PersonState_HeadForBrokenRide", u"Off to a broken ride");
    s.add("PersonState_HeadForInspectRide", u"Off to check a ride");
    s.add("PersonState_Entertaining", u"Performing");
    Park p = sample_park();
    p.people.staff[0].person.state = save::model::PersonState::Queueing;
    PersonFacts f = staff(&p);
    const auto doing = [&](StaffActivity a) {
        f.activity = a;
        return person_doing(&f, &s);
    };
    CHECK(doing({ }) == u"Strolling");
    CHECK(doing({ .job = simulation::StaffJob::Sweep }) == u"Brushing");
    CHECK(doing({ .job = simulation::StaffJob::Fix, .ride_broken = true }) == u"Mending a ride");
    CHECK(doing({ .ride_broken = true }) == u"Off to a broken ride");
    CHECK(doing({ .ride_broken = false }) == u"Off to check a ride");
    CHECK(doing({ .showing = true }) == u"Performing");
    s.add("AnimalKeeper_State_Swapping", u"Changing tools");
    s.add("AnimalKeeper_State_RefilTroughs", u"Filling troughs");
    s.add("AnimalKeeper_State_ClearDung_Patrol", u"Looking about");
    CHECK(doing({ .keeper = simulation::KeeperJob::Swapping }) == u"Changing tools");
    CHECK(doing({ .keeper = simulation::KeeperJob::Filling }) == u"Filling troughs");
    CHECK(doing({ .keeper = simulation::KeeperJob::Strolling }) == u"Looking about");
}

TEST_CASE("a person's name box is short, not the page's width")
{
    const StringTable s = table();
    const InfoUnits units { };
    const Park p = sample_park();
    for (const PersonFacts& f : { guest(&p), staff(&p) })
    {
        const InfoPage page = person_page(PersonTab::General, &f, &s, &units);
        const auto name = std::ranges::find(page.controls, InfoControlKind::Text, &InfoControl::kind);
        REQUIRE(name != page.controls.end());
        CHECK(name->width > 0);
    }
}

TEST_CASE("a guest's pages tell their rides, what they carry, how they feel and their money")
{
    const StringTable s = table();
    const InfoUnits units { };
    const Park p = sample_park();

    const auto person_facts = guest(&p);
    const InfoPage rides = person_page(PersonTab::Rides, &person_facts, &s, &units);
    CHECK(rides.title == u"Ada");
    CHECK(rides.heading.empty()); // Only the general page says what they are doing
    CHECK(value(&rides, u"Best:") == u"Zoom!");
    CHECK(value(&rides, u"Rides:") == u"3");
    // The latest first, each once.
    REQUIRE(rides.lines.size() == 4);
    CHECK(rides.lines[2].label == u"Twister");
    CHECK(rides.lines[3].label == u"Zoom!");

    const auto carrying_guest = guest(&p);
    const InfoPage carrying = person_page(PersonTab::Carrying, &carrying_guest, &s, &units);
    CHECK(value(&carrying, u"Head:") == u"Empty");
    CHECK(value(&carrying, u"Left:") == u"Balloon");

    const auto stats_guest = guest(&p);
    const InfoPage stats = person_page(PersonTab::Stats, &stats_guest, &s, &units);
    CHECK(value(&stats, u"Glad:") == u"25 %");
    CHECK(value(&stats, u"Peckish:") == u"10 %");
    REQUIRE(line(&stats, u"Glad:") != nullptr);
    CHECK(line(&stats, u"Glad:")->half);

    const auto cash_guest = guest(&p);
    const InfoPage cash = person_page(PersonTab::Cash, &cash_guest, &s, &units);
    CHECK(value(&cash, u"Purse:") == money_text(&units.currency, units::Money { 1250 }));
    CHECK(value(&cash, u"Food") == money_text(&units.currency, units::Money { 0 }));
}

TEST_CASE("a guest without a favourite says so, and a member of staff shows their work")
{
    const StringTable s = table();
    const InfoUnits units { };
    Park p = sample_park();
    p.people.guests[0].favourite_ride = { };
    const auto person_facts = guest(&p);
    const auto info_page = person_page(PersonTab::Rides, &person_facts, &s, &units);
    CHECK(value(&info_page, u"Best:") == u"Nothing yet");
    const auto worker = staff(&p);
    const auto stats_page = person_page(PersonTab::Stats, &worker, &s, &units);
    CHECK(value(&stats_page, u"Mended:") == u"5");
    const auto general_worker = staff(&p);
    CHECK(person_page(PersonTab::General, &general_worker, &s, &units).controls.at(0).text == u"Fixer 2");
    // A person who is not there gets an empty page.
    const PersonFacts no_facts;
    CHECK(person_page(PersonTab::Stats, &no_facts, &s, &units).title.empty());
}

TEST_CASE("a worker's statistics show when they were hired, their mood, warnings, pay and the cost of training")
{
    StringTable s = table();
    s.add("Employee_DateHired", u"Since:");
    s.add("StaffWindow_SortBy_Warnings", u"Told off:");
    s.add("StaffWindow_TrainingText1", u"Costs %AMOUNT%.");
    s.add("Year", u"Year");
    const InfoUnits units { };
    Park p = sample_park();
    save::model::Staff& mechanic = p.people.staff[0];
    mechanic.person.start_time = 1000 + 2 * save::model::GameClock::kUnitsPerYear + save::model::GameClock::kUnitsPerMonth;
    mechanic.happiness = 0.1f;
    mechanic.warnings = 2;
    mechanic.training = 0;
    PersonFacts f = staff(&p);
    f.zero_time = 1000;
    f.wage = units::Money { 250 };
    f.training_cost = units::Money { 5000 };
    const InfoPage stats = person_page(PersonTab::Stats, &f, &s, &units);
    CHECK(value(&stats, u"Since:").ends_with(u", Year 3"));
    CHECK(value(&stats, u"Since:").starts_with(u"1 ")); // The first day of the month
    const auto mood = std::ranges::find(stats.lines, std::string("Guest_Happiness"), &InfoLine::name);
    REQUIRE(mood != stats.lines.end());
    CHECK(mood->value_icon == "Staff_MoodSadIcon");
    CHECK(value(&stats, u"Told off:") == u"2");
    REQUIRE(stats.controls.size() == 1); // The training is bought on the Details tab
    CHECK(stats.controls[0].shown == money_text(&units.currency, units::Money { 250 }));
    const InfoPage general = person_page(PersonTab::General, &f, &s, &units);
    const auto train = std::ranges::find(general.controls, person_control(PersonControl::Train), &InfoControl::id);
    REQUIRE(train != general.controls.end());
    CHECK(train->help.ends_with(u"Costs " + money_text(&units.currency, units::Money { 5000 }) + u"."));
    CHECK(train->icon == "Staff_Training0IconLarge");
}

TEST_CASE("each job has its own tabs, and its controls are written from the save")
{
    StringTable s = table();
    s.add("StaffTasks_FixRides", u"Mend");
    s.add("Entertainer_SubType_Alien", u"Martian");
    const InfoUnits units { };
    Park p = sample_park();
    save::model::Staff& mechanic = p.people.staff[0];
    mechanic.task_flags = 2;
    mechanic.wage_level = 2;
    mechanic.warnings = 1;

    const auto person_facts = staff(&p);
    const auto tabs = person_tabs(&person_facts);
    REQUIRE(tabs.size() == 5);
    CHECK(tabs[3].tab == PersonTab::Tasks);
    CHECK(tabs[4].tab == PersonTab::Uniform);
    CHECK(tabs[4].pots == 1);
    CHECK(std::ranges::is_sorted(tabs, { }, &PersonTabInfo::slot));

    const auto worker = staff(&p);
    const InfoPage work = person_page(PersonTab::Tasks, &worker, &s, &units);
    REQUIRE(work.controls.size() == 2);
    CHECK(work.controls[0].value == 0); // Inspecting is bit 0, not set
    CHECK(work.controls[1].label == u"Mend");
    CHECK(work.controls[1].id == person_control(PersonControl::Task, 1));
    CHECK(work.controls[1].value == 1);
    CHECK(work.controls[1].icon == "Staff_TaskButtonRepair");

    const InfoPage general = person_page(PersonTab::General, &worker, &s, &units);
    // The name, what they are doing under it, then the row of buttons in the game's order.
    REQUIRE(general.controls.size() == 8);
    CHECK(general.controls[0].kind == InfoControlKind::Text);
    CHECK(general.controls[1].kind == InfoControlKind::Words);
    CHECK(general.controls[1].label == person_doing(&worker, &s));
    CHECK(general.heading.empty());
    const std::array order { PersonControl::PickUp, PersonControl::ToConsole, PersonControl::Highlight, PersonControl::Warn, PersonControl::Sack, PersonControl::Train };
    for (usize i = 0; i < order.size(); ++i)
        CHECK(general.controls[i + 2].id == person_control(order[i]));
    CHECK(general.controls[5].enabled);
    mechanic.warnings = kMostWarnings;
    const auto warned = staff(&p);
    CHECK_FALSE(person_page(PersonTab::General, &warned, &s, &units).controls[5].enabled);
    mechanic.training = 2;
    const auto in_training = staff(&p);
    CHECK(person_page(PersonTab::General, &in_training, &s, &units).controls[7].icon == "Staff_Training2IconLarge");
    mechanic.training = kMostTraining;
    const auto trained = staff(&p);
    CHECK_FALSE(person_page(PersonTab::General, &trained, &s, &units).controls[7].enabled); // Fully trained

    const InfoPage stats = person_page(PersonTab::Stats, &trained, &s, &units);
    REQUIRE(stats.controls.size() == 1);
    CHECK(stats.controls[0].value == 2);

    mechanic.kind = save::model::StaffKind::Entertainer;
    mechanic.person.sub_type = 3;
    const auto entertainer = staff(&p);
    const auto shows = person_tabs(&entertainer);
    CHECK(std::ranges::contains(shows, PersonTab::Costume, &PersonTabInfo::tab));
    CHECK(shows.back().pots == 2);
    const InfoPage costume = person_page(PersonTab::Costume, &entertainer, &s, &units);
    REQUIRE(costume.controls.size() == 1);
    CHECK(costume.controls[0].items.size() == 7);
    CHECK(costume.controls[0].items[3] == u"Martian");
    CHECK(costume.controls[0].value == 3);
    // The costume tab's face is the head of the costume they wear.
    CHECK(std::ranges::find(shows, PersonTab::Costume, &PersonTabInfo::tab)->icon == "EntertainerCostume_Alien");

    mechanic.kind = save::model::StaffKind::LifeGuard;
    const auto lifeguard = staff(&p);
    CHECK(person_tabs(&lifeguard).size() == 3);

    // The park's inspector has only the buttons every person has.
    mechanic.kind = save::model::StaffKind::ParkInspector;
    PersonFacts walked = staff(&p);
    walked.patrol_tiles = 0;
    const InfoPage inspector = person_page(PersonTab::General, &walked, &s, &units);
    REQUIRE(inspector.controls.size() == 5);
    CHECK(inspector.controls.back().id == person_control(PersonControl::Highlight));
}

TEST_CASE("a worker's tasks page holds only their tasks, and no name over it")
{
    const StringTable s = table();
    const InfoUnits units { };
    const Park p = sample_park();
    PersonFacts f = staff(&p);
    f.patrol_tiles = 12;
    f.painting_patrol = true;
    const InfoPage page = person_page(PersonTab::Tasks, &f, &s, &units);
    CHECK(page.title.empty());
    CHECK(page.lines.empty());
    CHECK(std::ranges::all_of(page.controls, [](const InfoControl& c) { return c.kind == InfoControlKind::Tick && !c.icon.empty(); }));
    for (const PersonTab tab : { PersonTab::General, PersonTab::Thoughts, PersonTab::Stats })
        CHECK(person_page(tab, &f, &s, &units).title.empty());
    const auto person_facts = guest(&p);
    CHECK(person_page(PersonTab::General, &person_facts, &s, &units).title == u"Ada");
}

TEST_CASE("a member of staff the simulation walks has their patrol area on their statistics page")
{
    StringTable s = table();
    s.add("Rct3pp_PatrolTiles", u"Area:");
    s.add("Rct3pp_PatrolWholePark", u"All of it");
    const InfoUnits units { };
    Park p = sample_park();
    PersonFacts f = staff(&p);
    CHECK(std::ranges::none_of(person_page(PersonTab::Stats, &f, &s, &units).lines, [](const InfoLine& l) { return l.value == u"All of it"; }));
    f.patrol_tiles = 0;
    CHECK(std::ranges::any_of(person_page(PersonTab::Stats, &f, &s, &units).lines, [](const InfoLine& l) { return l.value == u"All of it"; }));
    f.patrol_tiles = 12;
    f.uncovered_paths = 3;
    const InfoPage page = person_page(PersonTab::Stats, &f, &s, &units);
    CHECK(std::ranges::any_of(page.lines, [](const InfoLine& l) { return l.value == u"12"; }));
    CHECK(std::ranges::any_of(page.lines, [](const InfoLine& l) { return l.value == u"3"; })); // Paths no one covers
}

TEST_CASE("while a worker's patrol area is painted, their details page has its tools after the buttons")
{
    const StringTable s = table();
    const InfoUnits units { };
    Park p = sample_park();
    PersonFacts f = staff(&p);
    f.patrol_tiles = 12;
    const auto has = [&](PersonControl c) {
        const InfoPage page = person_page(PersonTab::General, &f, &s, &units);
        return std::ranges::contains(page.controls, person_control(c), &InfoControl::id);
    };
    CHECK(has(PersonControl::PatrolEdit));
    for (const PersonControl c : { PersonControl::PatrolClear, PersonControl::PatrolBrush, PersonControl::PatrolZone, PersonControl::PatrolFill, PersonControl::PatrolCopy })
        CHECK_FALSE(has(c));
    f.painting_patrol = true;
    f.patrol_brush = 2;
    f.patrol_zone = 4;
    const InfoPage page = person_page(PersonTab::General, &f, &s, &units);
    const auto at = [&](PersonControl c) { return std::ranges::find(page.controls, person_control(c), &InfoControl::id); };
    REQUIRE(at(PersonControl::PatrolClear) != page.controls.end());
    CHECK(at(PersonControl::PatrolClear) == at(PersonControl::PatrolEdit) + 1); // Beside the patrol button
    CHECK(at(PersonControl::PatrolClear)->icon == "PathEditor_Freeform");
    REQUIRE(at(PersonControl::PatrolBrush) != page.controls.end());
    CHECK(at(PersonControl::PatrolBrush)->value == 2);
    CHECK(at(PersonControl::PatrolBrush)->items.size() == kPatrolBrushes.size());
    CHECK_FALSE(at(PersonControl::PatrolBrush)->beside); // A row of its own
    CHECK(at(PersonControl::PatrolZone)->value == 4);
    CHECK(at(PersonControl::PatrolZone)->items.size() == kPatrolZones + 1);
    CHECK(at(PersonControl::PatrolFill) != page.controls.end());
    CHECK(at(PersonControl::PatrolCopy) != page.controls.end());
    CHECK(person_control(PersonControl::Task) > person_control(PersonControl::PatrolClear));
}

TEST_CASE("a person's thoughts to the messages and highlight buttons show whether they are on")
{
    const StringTable s = table();
    const InfoUnits units { };
    Park p = sample_park();
    const auto icon = [&](const PersonFacts& f, PersonControl c) {
        const InfoPage page = person_page(PersonTab::General, &f, &s, &units);
        const auto found = std::ranges::find(page.controls, person_control(c), &InfoControl::id);
        REQUIRE(found != page.controls.end());
        CHECK(found->enabled);
        return found->icon;
    };
    CHECK(icon(guest(&p), PersonControl::ToConsole) == "Staff_ThoughtsToConsoleLarge_Off");
    CHECK(icon(guest(&p), PersonControl::Highlight) == "Person_AvatarStyleHighlight_Off");
    p.people.guests[0].person.thoughts_to_console = true;
    p.people.guests[0].person.highlight = true;
    CHECK(icon(guest(&p), PersonControl::ToConsole) == "Staff_ThoughtsToConsoleLarge_On");
    CHECK(icon(guest(&p), PersonControl::Highlight) == "Person_AvatarStyleHighlight_On");
    CHECK(icon(staff(&p), PersonControl::Highlight) == "Person_AvatarStyleHighlight_Off");
    p.people.staff[0].person.highlight = true;
    CHECK(icon(staff(&p), PersonControl::Highlight) == "Person_AvatarStyleHighlight_On");
}

TEST_CASE("a worker's patrol area button is held down while their area is painted")
{
    const StringTable s = table();
    const InfoUnits units { };
    Park p = sample_park();
    PersonFacts f = staff(&p);
    f.patrol_tiles = 0;
    const auto patrol = [&] {
        const InfoPage page = person_page(PersonTab::General, &f, &s, &units);
        const auto found = std::ranges::find(page.controls, person_control(PersonControl::PatrolEdit), &InfoControl::id);
        REQUIRE(found != page.controls.end());
        return found->value;
    };
    CHECK(patrol() == 0);
    f.painting_patrol = true;
    CHECK(patrol() == 1);
}

TEST_CASE("a guest's passport shows its stamps, and how many more the gift takes, or that they have it")
{
    StringTable s = table();
    s.add("Passport_NeedXMoreStampsToGetGift", u"%NUMBER% more for a %GIFT%.");
    s.add("Passport_AlreadyGotGift", u"Got it.");
    s.add("Passport_PlacePostsToGetStamps", u"No posts.");
    s.add("HatName", u"hat");
    const Park p = sample_park();
    PersonFacts f = guest(&p);
    const InfoUnits info_units;
    CHECK(person_page(PersonTab::Passport, &f, &s, &info_units).note == u"No posts.");

    f.passport = { .stamps = { { .colour = { 200, 40, 40, 255 }, .x = 0.25f, .y = 0.5f } }, .gift_name = "HatName", .stamps_for_gift = 3, .posts = true };
    const InfoPage page = person_page(PersonTab::Passport, &f, &s, &info_units);
    REQUIRE(page.stamps.size() == 1);
    CHECK(page.stamps[0].x == 0.25f);
    CHECK(page.stamps[0].colour.r == 200);
    CHECK(page.note == u"2 more for a hat.");

    f.passport.gift = true;
    CHECK(person_page(PersonTab::Passport, &f, &s, &info_units).note == u"Got it.");
}
