// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/info/attraction.hpp"

#include "core/types.hpp"
#include "simulation/park/finance.hpp"

#include <algorithm>
#include <cmath>
#include <doctest/doctest.h>
#include <optional>
#include <span>
#include <utility>
#include <vector>

using namespace rct3;
using namespace rct3::ui;
namespace units = rct3::units;
using namespace rct3::ui::widgets;
using namespace rct3::ui::screens;
using namespace rct3::ui::screens::info;

namespace
{
    StringTable table()
    {
        StringTable s;
        s.add("SpinnerRideName", u"Spinner");
        s.add("SweetShopStallName", u"Sweets");
        s.add("TwirlerRideName", u"Twirl");
        s.add("RideNameZoom", u"Zoom!");
        s.add("TT_AttractionInstance_UnnamedAttraction", u"Nameless");
        s.add("RideRating0", u"Low");
        s.add("RideRating1", u"Medium");
        s.add("RideRating6", u"Off the scale");
        s.add("AttractionStatusOpen", u"Open");
        s.add("AttractionStatusClosed", u"Closed");
        s.add("AttractionFinancesDialogLabel_TotalProfit", u"Profit");
        s.add("AttractionResultsDialogLabel_NotAssessed", u"Not yet");
        s.add("AttractionResultsDialogLabel_Excitement", u"Fun");
        s.add("AttractionResultsDialogLabel_MaxSpeed", u"Fastest");
        s.add("RideMaintenanceDialogLabel_Reliability", u"Sound");
        return s;
    }

    bool has(std::vector<AttractionTabInfo> tabs, AttractionTab tab)
    {
        return std::ranges::any_of(tabs, [&](const AttractionTabInfo& t) { return t.tab == tab; });
    }
} // namespace

namespace
{
    /// The state words the view page shows under the name.
    std::u16string status_words(const InfoPage* page)
    {
        const auto found = std::ranges::find(page->controls, std::string("status"), &InfoControl::name);
        return found == page->controls.end() ? std::u16string { } : found->label;
    }
} // namespace

TEST_CASE("each kind of attraction has its own tabs, in the order of their places on the ring")
{
    const auto tracked = attraction_tabs(AttractionKind::Tracked, save::model::AttractionState::Open);
    CHECK(tracked.size() == 11);
    CHECK(has(tracked, AttractionTab::Graphs));
    CHECK(std::ranges::is_sorted(tracked, { }, &AttractionTabInfo::slot));
    const auto flat = attraction_tabs(AttractionKind::Flat, save::model::AttractionState::Closed);
    CHECK(flat.size() == 9);
    CHECK_FALSE(has(flat, AttractionTab::Construction));
    const auto facility = attraction_tabs(AttractionKind::Facility, save::model::AttractionState::Closed);
    CHECK(facility.size() == 5);
    // A viewing gallery has the maintenance tab besides, for its enclosure's fence.
    const auto gallery = attraction_tabs(AttractionKind::Gallery, save::model::AttractionState::Closed);
    CHECK(gallery.size() == 6);
    CHECK(has(gallery, AttractionTab::Maintenance));
    CHECK(std::ranges::is_sorted(gallery, { }, &AttractionTabInfo::slot));
    save::model::Ride viewing;
    viewing.kind = save::model::RideKind::Gallery;
    CHECK(attraction_kind(&viewing) == AttractionKind::Gallery);
    const auto stall = attraction_tabs(AttractionKind::Stall, save::model::AttractionState::Closed);
    CHECK(has(stall, AttractionTab::Items));
    CHECK_FALSE(has(stall, AttractionTab::Tests));
    // The open-or-close tab shows the state.
    const auto state = [](const std::vector<AttractionTabInfo>& tabs) { return std::ranges::find(tabs, AttractionTab::State, &AttractionTabInfo::tab)->icon; };
    CHECK(state(tracked) != state(flat));
}

TEST_CASE("an attraction's name is its own, a named string, or its kind and number")
{
    const StringTable s = table();
    save::model::AttractionCommon a;
    a.name = "Loop the loop";
    CHECK(attraction_name(&a, &s) == u"Loop the loop");
    a.name = "#RideNameZoom#";
    CHECK(attraction_name(&a, &s) == u"Zoom!");
    a.name = "%ME% 03";
    a.symbol = "spinnerride:anr";
    CHECK(attraction_name(&a, &s) == u"Spinner 3");
    a.symbol = "SweetShopstall:sta";
    a.name = "%ME% 01";
    CHECK(attraction_name(&a, &s) == u"Sweets 1");
    a.symbol = "Twirler:anr"; // Its name's string has "Ride" before "Name"
    CHECK(attraction_name(&a, &s) == u"Twirl 1");
    a.symbol = "Unknown:sta";
    CHECK(attraction_name(&a, &s) == u"Nameless");
}

TEST_CASE("ratings are put in words by how high they are")
{
    const StringTable s = table();
    CHECK(rating_word(0.5f, &s) == u"Low");
    CHECK(rating_word(3, &s) == u"Medium");
    CHECK(rating_word(99, &s) == u"Off the scale");
}

TEST_CASE("why a ride was not opened shows in place of its state")
{
    StringTable s = table();
    s.add("RideHasNoStation", u"No station");
    save::model::Ride ride;
    ride.base.name = "Ride";
    AttractionFacts f;
    f.common = &ride.base;
    f.ride = &ride;
    f.refusal = "RideHasNoStation";
    const InfoUnits info_units;
    CHECK(attraction_page(AttractionTab::State, &f, &s, &info_units).note == u"No station");
    const auto info_page = attraction_page(AttractionTab::View, &f, &s, &info_units);
    CHECK(status_words(&info_page) == u"No station");
    f.refusal = { };
    CHECK(attraction_page(AttractionTab::State, &f, &s, &info_units).note == u"Closed");
}

TEST_CASE("pages are written from the attraction's state")
{
    const StringTable s = table();
    save::model::Ride ride;
    ride.base.name = "Ride";
    ride.base.state = save::model::AttractionState::Open;
    ride.base.total_profit = { 1234 };
    const AttractionFacts f { &ride.base, &ride, nullptr };
    const InfoUnits units;

    const InfoPage view = attraction_page(AttractionTab::View, &f, &s, &units);
    CHECK(view.title == u"Ride");
    CHECK(status_words(&view) == u"Open");
    // Running, how many are on it follows.
    StringTable counted = s;
    counted.add("PeopleOnRide0", u"# aboard");
    counted.add("PeopleOnRide1", u"# alone");
    AttractionFacts running = f;
    running.flow = RideFlow { .riding = 3 };
    const auto info_page = attraction_page(AttractionTab::View, &running, &counted, &units);
    CHECK(status_words(&info_page) == u"Open, 3 aboard");
    running.flow->riding = 1;
    const auto one_alone = attraction_page(AttractionTab::View, &running, &counted, &units);
    CHECK(status_words(&one_alone) == u"Open, 1 alone");
    // With no one on it, how many queue; with neither, its state alone.
    counted.add("PeopleQueueing0", u"# waiting");
    running.flow = RideFlow { .queued = 4 };
    const auto four_waiting = attraction_page(AttractionTab::View, &running, &counted, &units);
    CHECK(status_words(&four_waiting) == u"Open, 4 waiting");
    running.flow->queued = 0;
    const auto open_page = attraction_page(AttractionTab::View, &running, &counted, &units);
    CHECK(status_words(&open_page) == u"Open");
    // Only while it is open.
    ride.base.state = save::model::AttractionState::Closed;
    running.flow->riding = 2;
    const auto closed_page = attraction_page(AttractionTab::View, &running, &counted, &units);
    CHECK(status_words(&closed_page) == u"Closed");
    ride.base.state = save::model::AttractionState::Open;

    const InfoPage money = attraction_page(AttractionTab::Finances, &f, &s, &units);
    const auto profit = std::ranges::find(money.lines, std::u16string(u"Profit"), &InfoLine::label);
    REQUIRE(profit != money.lines.end());
    CHECK(profit->value == money_text(&units.currency, units::Money { 1234 }));

    InfoPage tests = attraction_page(AttractionTab::Tests, &f, &s, &units);
    CHECK(tests.lines.empty());
    CHECK(tests.note == u"Not yet");
    ride.assessment.valid = true;
    ride.assessment.excitement = 0.25f;
    save::model::TestResults lap;
    lap.valid = true;
    lap.max_speed = 10;
    ride.stats.last_lap = lap;
    tests = attraction_page(AttractionTab::Tests, &f, &s, &units);
    CHECK(tests.lines[0].value == u"0.25 (Low)");
    tests = attraction_page(AttractionTab::Tests, &f, &s, &units, 1);
    const auto fastest = std::ranges::find(tests.lines, std::u16string(u"Fastest"), &InfoLine::label);
    REQUIRE(fastest != tests.lines.end());
    CHECK(fastest->value == u"36.0 km/h");
    InfoUnits imperial;
    imperial.distance = DistanceUnits::Imperial;
    const InfoPage slow = attraction_page(AttractionTab::Tests, &f, &s, &imperial, 1);
    CHECK(std::ranges::find(slow.lines, std::u16string(u"Fastest"), &InfoLine::label)->value == u"22.4 mph");

    ride.breakdown.reliability = 87.4f;
    CHECK(attraction_page(AttractionTab::Maintenance, &f, &s, &units).lines[0].value == u"87 %");
    CHECK(attraction_page(AttractionTab::Maintenance, &f, &s, &units).lines[0].bar == doctest::Approx(0.874f));
}

TEST_CASE("rides can be tested as well as opened and closed, other attractions only opened and closed")
{
    CHECK(state_choices(AttractionKind::Tracked).size() == 3);
    CHECK(state_choices(AttractionKind::Flat).size() == 3);
    const auto stall = state_choices(AttractionKind::Stall);
    REQUIRE(stall.size() == 2);
    CHECK(stall[0].state == save::model::AttractionState::Open);
    CHECK(stall[1].state == save::model::AttractionState::Closed);
    CHECK(state_choices(AttractionKind::Facility).size() == 2);
    CHECK(state_choices(AttractionKind::Tracked, false).size() == 2);
}

TEST_CASE("a tracked ride's test results come in sections, a flat ride's in one")
{
    StringTable s = table();
    s.add("RideTest_Force", u"Forces");
    s.add("AttractionResultsDialogLabel_MaxLateralG", u"Sideways");
    save::model::Ride ride;
    ride.kind = save::model::RideKind::Tracked;
    save::model::TestResults lap;
    lap.valid = true;
    lap.max_lateral = 9.81f * 2;
    ride.stats.last_lap = lap;
    const AttractionFacts f { &ride.base, &ride, nullptr };
    const InfoUnits info_units;
    const InfoPage forces = attraction_page(AttractionTab::Tests, &f, &s, &info_units, 2);
    CHECK(forces.sections.size() == 4);
    CHECK(forces.section_list);
    CHECK(forces.section == 2);
    CHECK(forces.sections[2] == u"Forces");
    CHECK(std::ranges::find(forces.lines, std::u16string(u"Sideways"), &InfoLine::label)->value == u"2.00 g");
    // Asking past the last section shows the last.
    CHECK(attraction_page(AttractionTab::Tests, &f, &s, &info_units, 9).section == 3);

    ride.kind = save::model::RideKind::Flat;
    CHECK(attraction_page(AttractionTab::Tests, &f, &s, &info_units, 2).sections.empty());
}

TEST_CASE("vehicles, operating mode and graphs are written from the ride")
{
    StringTable s = table();
    s.add("AttractionVehicleDialogLabelNumTrains", u"Trains");
    s.add("RideOpModeDialog_OpModeMiniGolf", u"Mini golf");
    s.add("RideOpModeDialog_MinWaitTime", u"Least wait");
    s.add("Graph_Speed", u"Speed");
    save::model::Ride ride;
    ride.kind = save::model::RideKind::Tracked;
    ride.base.symbol = "SpinnerRide:trr";
    ride.trains.resize(3);
    ride.mode = save::model::OperatingMode::MiniGolf;
    ride.options.min_wait.emplace(12);
    const AttractionFacts f { &ride.base, &ride, nullptr };

    const InfoUnits info_units;
    const InfoPage vehicles = attraction_page(AttractionTab::Vehicles, &f, &s, &info_units);
    CHECK(vehicles.heading == u"Spinner");
    // Named after its cars where they have a name.
    {
        StringTable named = s;
        named.add("TeacupCarName", u"Teacup car");
        save::model::Ride cups = ride;
        cups.trains[0].symbol = "Teacup:rit";
        const AttractionFacts attraction_facts { &cups.base, &cups, nullptr };
        CHECK(attraction_page(AttractionTab::Vehicles, &attraction_facts, &named, &info_units).heading == u"Teacup car");
    }
    // Number boxes even once its trains are fixed, greyed then; the car button greyed too.
    const auto trains = std::ranges::find(vehicles.controls, control_id(AttractionControl::Trains), &InfoControl::id);
    REQUIRE(trains != vehicles.controls.end());
    CHECK(trains->label == u"Trains");
    CHECK(trains->value == 3);
    CHECK_FALSE(trains->enabled);
    const auto car_kind = std::ranges::find(vehicles.controls, control_id(AttractionControl::CarKind), &InfoControl::id);
    REQUIRE(car_kind != vehicles.controls.end());
    CHECK_FALSE(car_kind->enabled);
    // Its cars' pots beside the car button, one a slot.
    REQUIRE(car_kind + 1 != vehicles.controls.end());
    CHECK(car_kind[1].id == control_id(AttractionControl::CarColours));
    CHECK(car_kind[1].paints.size() == 3);
    CHECK(car_kind[1].beside);
    // With its track, the track's pots first, the button that paints all of it in them, then its tunnel lights' one,
    // the car button and the cars', in one row.
    {
        StringTable painted = s;
        painted.add("AttractionVehicleDialogHelpPaintTrack", u"Track");
        painted.add("AttractionVehicleDialogHelpPaintAll", u"All of it");
        save::model::Ride tracked = ride;
        tracked.track.emplace();
        tracked.track->tunnel_light = 6;
        tracked.car_colours = { 1, 2, 3 };
        AttractionFacts with_track { &tracked.base, &tracked, nullptr };
        with_track.colours = { 4, 5, 6 };
        const InfoPage page = attraction_page(AttractionTab::Vehicles, &with_track, &painted, &info_units);
        const auto first = std::ranges::find(page.controls, control_id(AttractionControl::Colours), &InfoControl::id);
        REQUIRE(std::distance(first, page.controls.end()) == 5);
        CHECK(first->help == u"Track");
        CHECK_FALSE(first->beside);
        CHECK(first[1].id == control_id(AttractionControl::PaintAll));
        CHECK(first[1].kind == InfoControlKind::Button);
        CHECK(first[1].help == u"All of it");
        CHECK(first[2].id == control_id(AttractionControl::TunnelLights));
        CHECK(first[2].paints == std::vector<usize> { 6 });
        CHECK(first[3].id == control_id(AttractionControl::CarKind));
        CHECK(first[4].paints == std::vector<usize> { 1, 2, 3 });
        CHECK(std::ranges::all_of(first + 1, page.controls.end(), &InfoControl::beside));
    }
    CHECK(std::ranges::contains(vehicles.controls, control_id(AttractionControl::Cars), &InfoControl::id));
    // A kind of single cars has no cars to a train: its trains are counted as cars.
    {
        StringTable single = s;
        single.add("AttractionVehicleDialogLabelNumberOfCars", u"Cars");
        AttractionFacts mice = f;
        mice.single_car = true;
        const InfoPage page = attraction_page(AttractionTab::Vehicles, &mice, &single, &info_units);
        CHECK_FALSE(std::ranges::contains(page.controls, control_id(AttractionControl::Cars), &InfoControl::id));
        const auto cars = std::ranges::find(page.controls, control_id(AttractionControl::Trains), &InfoControl::id);
        REQUIRE(cars != page.controls.end());
        CHECK(cars->label == u"Cars");
        CHECK(cars->value == 3);
    }

    // Its mode, greyed, and how it runs down the left; when its trains leave down the right.
    const InfoPage mode = attraction_page(AttractionTab::Mode, &f, &s, &info_units);
    const auto find = [&](AttractionControl id) {
        const auto found = std::ranges::find(mode.controls, control_id(id), &InfoControl::id);
        REQUIRE(found != mode.controls.end());
        return *found;
    };
    CHECK(mode.width > 0);
    // A kind whose modes are not known lists the ride's own alone, greyed; one the park does not run says so.
    CHECK(find(AttractionControl::Mode).items == std::vector<std::u16string> { u"Mini golf" });
    CHECK(find(AttractionControl::Mode).value == 0);
    CHECK_FALSE(find(AttractionControl::Mode).enabled);
    CHECK(find(AttractionControl::BlockSection).column == 0);
    CHECK(find(AttractionControl::WaitFor).items.size() == 5);
    CHECK(find(AttractionControl::WaitFor).value == 4); // Any load, the list's last
    CHECK(find(AttractionControl::WaitFor).column == 1);
    CHECK(find(AttractionControl::MinWaitOn).label == u"Least wait");
    CHECK(find(AttractionControl::MinWaitOn).value == 1);
    CHECK(find(AttractionControl::MinWait).value == 12);
    CHECK(find(AttractionControl::MinWait).beside);
    CHECK(find(AttractionControl::MaxWaitOn).value == 0); // No longest wait: unticked, its seconds greyed
    CHECK_FALSE(find(AttractionControl::MaxWait).enabled);
    CHECK(find(AttractionControl::LowFriction).column == 1);
    // No departure interval on a ride that is not a pool ride and was never set one.
    CHECK_FALSE(std::ranges::contains(mode.controls, control_id(AttractionControl::DepartureIntervalOn), &InfoControl::id));
    // A pool slide's, ticked with its seconds, beside the waits.
    {
        StringTable slide_strings = s;
        slide_strings.add("RideOpModeDialog_DepartureInterval", u"Departure interval");
        save::model::Ride slide = ride;
        slide.options.departure_interval = 5;
        AttractionFacts slide_facts { &slide.base, &slide, nullptr };
        slide_facts.pool_ride = true;
        const InfoPage page = attraction_page(AttractionTab::Mode, &slide_facts, &slide_strings, &info_units);
        const auto on = std::ranges::find(page.controls, control_id(AttractionControl::DepartureIntervalOn), &InfoControl::id);
        REQUIRE(std::distance(on, page.controls.end()) >= 2);
        CHECK(on->label == u"Departure interval");
        CHECK(on->value == 1);
        CHECK(on->column == 1);
        CHECK(on[1].id == control_id(AttractionControl::DepartureInterval));
        CHECK(on[1].value == 5);
        CHECK(on[1].maximum == 250);
        CHECK(on[1].step == 5);
    }

    // A launch's speed is set in the player's unit, in hundredths.
    ride.mode = save::model::OperatingMode::PoweredLaunch;
    ride.options.launch_speed = { 10 };
    InfoUnits imperial;
    imperial.distance = DistanceUnits::Imperial;
    const InfoPage launch = attraction_page(AttractionTab::Mode, &f, &s, &imperial);
    const auto speed = std::ranges::find(launch.controls, control_id(AttractionControl::LaunchSpeed), &InfoControl::id);
    REQUIRE(speed != launch.controls.end());
    CHECK(speed->value == 2237);
    CHECK(speed->text == u" mph");
    CHECK(speed->decimals == 2);
    CHECK(static_cast<f32>(speed->value) / 100 / speed_scale(DistanceUnits::Imperial) == doctest::Approx(10).epsilon(0.001));
    // With the speed cheat on, it goes far past its usual range either way.
    AttractionFacts cheat = f;
    cheat.any_speed = true;
    const InfoPage any_speed = attraction_page(AttractionTab::Mode, &cheat, &s, &imperial);
    const auto cheat_speed = std::ranges::find(any_speed.controls, control_id(AttractionControl::LaunchSpeed), &InfoControl::id);
    REQUIRE(cheat_speed != any_speed.controls.end());
    CHECK(cheat_speed->maximum > 2 * speed->maximum);
    CHECK(cheat_speed->minimum < speed->minimum);

    CHECK(attraction_page(AttractionTab::Graphs, &f, &s, &info_units).graph.empty());
    ride.graphs.speed = { 1, 2, 3 };
    const InfoPage graphs = attraction_page(AttractionTab::Graphs, &f, &s, &info_units);
    REQUIRE(graphs.graph.size() == 4);
    CHECK(graphs.graph[0].name == u"Speed");
    // Saved newest first, drawn oldest first.
    REQUIRE(graphs.graph[0].values.size() == 3);
    CHECK(graphs.graph[0].values.front() == doctest::Approx(3 * 3.6f));
    CHECK(graphs.graph[0].full == doctest::Approx(20));
    // A mark each second, the first one timed.
    REQUIRE(graphs.graph_ticks.size() == 1);
    CHECK(graphs.graph_ticks[0].back == 2);
    CHECK(graphs.graph_ticks[0].label == u"0:00");
    // The first train's place on its lap marks the last lap's graph, while it is on it.
    CHECK_FALSE(graphs.graph_now);
    AttractionFacts running = f;
    running.lap_to_go = 2;
    CHECK(attraction_page(AttractionTab::Graphs, &running, &s, &info_units).graph_now == 2);
    running.lap_to_go = 3; // Before the part of a long lap the graph keeps
    CHECK_FALSE(attraction_page(AttractionTab::Graphs, &running, &s, &info_units).graph_now);
    // Speed alone shows at first, its numbers up the left in km/h from its round full value; a tick for each
    // series.
    CHECK(graphs.graph[0].shown);
    CHECK_FALSE(graphs.graph[1].shown);
    REQUIRE(graphs.graph_axis.size() == 5);
    CHECK(graphs.graph_axis.front() == u"20 km/h");
    CHECK(graphs.graph_axis.back() == u"0 km/h");
    REQUIRE(graphs.controls.size() == 4);
    CHECK(graphs.controls[0].id == control_id(AttractionControl::AltitudeSeries));
    CHECK(graphs.controls[0].series == 1u);
    CHECK(graphs.controls[2].id == control_id(AttractionControl::LateralSeries));
    CHECK(graphs.controls[2].column == 1);
    CHECK(graphs.controls[1].value == 1); // Speed, ticked
    AttractionFacts heights = f;
    heights.graph_series = 0b10;
    ride.graphs.altitude = { 2, 4 };
    CHECK(attraction_page(AttractionTab::Graphs, &heights, &s, &info_units).graph_axis.front() == u"5.0 m");
}

TEST_CASE("a tracked ride's mode list holds the modes its kind allows, lowest first, changed only while it is not open")
{
    using enum save::model::OperatingMode;
    CHECK(mode_offers(0b101, Shuttle) == std::vector { ContinuousCircuit, ReverseInclinedLaunch, Shuttle });
    CHECK(mode_offers(0, PoweredLaunch) == std::vector { PoweredLaunch });
    CHECK(mode_offers(0b1, LazyRiver) == std::vector { ContinuousCircuit, LazyRiver });

    StringTable s = table();
    s.add("RideOpModeDialog_OpModeContinuousCircuit", u"Round");
    s.add("RideOpModeDialog_OpModePoweredLaunch", u"Launched");
    s.add("RideOpModeDialog_OpModeMiniGolf", u"Mini golf");
    s.add("CannotMakeChangeWhileAttractionOpen", u"Not while %NAME% is open");
    save::model::Ride ride;
    ride.kind = save::model::RideKind::Tracked;
    ride.base.name = "Zoom";
    ride.mode = PoweredLaunch;
    AttractionFacts f { &ride.base, &ride, nullptr };
    f.modes = 1u << std::to_underlying(ContinuousCircuit) | 1u << std::to_underlying(PoweredLaunch) | 1u << std::to_underlying(MiniGolf);
    const InfoUnits info_units;
    const auto list = [&] {
        const InfoPage page = attraction_page(AttractionTab::Mode, &f, &s, &info_units);
        const auto found = std::ranges::find(page.controls, control_id(AttractionControl::Mode), &InfoControl::id);
        REQUIRE(found != page.controls.end());
        return *found;
    };
    CHECK(list().items == std::vector<std::u16string> { u"Round", u"Launched", u"Mini golf" });
    CHECK(list().value == 1);
    CHECK(list().enabled);
    ride.base.state = save::model::AttractionState::Open;
    CHECK_FALSE(list().enabled);
    CHECK(list().help == u"Not while Zoom is open");
}

TEST_CASE("a flat ride's operating mode page sets what a go waits for, then how many times round it runs")
{
    StringTable s = table();
    s.add("RideOpModeDialog_NumCircuits", u"Circuits");
    save::model::Ride ride;
    ride.kind = save::model::RideKind::Flat;
    ride.loop_count = 0; // Never set: runs once
    ride.options.wait_for_load = 4;
    ride.options.min_wait = 10;
    const AttractionFacts f { &ride.base, &ride, nullptr };
    const InfoUnits info_units;
    const InfoPage page = attraction_page(AttractionTab::Mode, &f, &s, &info_units);
    CHECK(page.sections.empty());
    CHECK(page.heading.empty()); // No mode to name: a go is a go
    // The load, each wait's tick and seconds, then the circuits, all down one column.
    REQUIRE(page.controls.size() == 6);
    CHECK(page.controls[0].id == control_id(AttractionControl::WaitFor));
    CHECK(page.controls[0].value == 4);
    CHECK(page.controls[1].id == control_id(AttractionControl::MinWaitOn));
    CHECK(page.controls[1].value == 1);
    CHECK(page.controls[2].value == 10);
    CHECK(page.controls[3].id == control_id(AttractionControl::MaxWaitOn));
    CHECK(page.controls[3].value == 0); // Never set: no longest wait
    CHECK(std::ranges::all_of(page.controls, [](const InfoControl& c) { return c.column == 0; }));
    const InfoControl& circuits = page.controls[5];
    CHECK(circuits.id == control_id(AttractionControl::Circuits));
    CHECK(circuits.label == u"Circuits");
    CHECK(circuits.value == 1);
    CHECK(circuits.minimum == 1);
    CHECK(circuits.maximum == kMostCircuits);
}

TEST_CASE("a show ride's operating mode page sets its show trick by trick")
{
    StringTable s = table();
    s.add("PonyHop", u"Hop");
    s.add("PonySpin", u"Spin");
    save::model::Ride ride;
    ride.kind = save::model::RideKind::Flat;
    const save::model::RideShow show { .ride = 1, .tricks = { { .name = "PonyIdle", .seconds = 5, .available = true, .invented = true }, { .name = "PonyHop", .seconds = 30, .available = true, .invented = true }, { .name = "PonySecret", .seconds = 9, .hidden = true, .available = true, .invented = true }, { .name = "PonySpin", .seconds = 45, .available = true, .invented = true }, { .name = "PonyNew", .seconds = 9, .available = true } }, .order = { 3, 1 } };
    CHECK(show_offers(&show) == std::vector<u32> { 1, 3 }); // Not the idle one, a hidden one or one not researched
    AttractionFacts f { &ride.base, &ride, nullptr };
    f.show = &show;
    const InfoUnits info_units;
    const InfoPage second = attraction_page(AttractionTab::Mode, &f, &s, &info_units, 1);
    CHECK(second.sections == std::vector<std::u16string> { u"1", u"2", u"+" });
    REQUIRE(second.lines.size() == 1);
    CHECK(second.lines[0].value == u"1:15");
    REQUIRE(second.controls.size() == 2);
    CHECK(second.controls[0].id == control_id(AttractionControl::ShowTrick));
    CHECK(second.controls[0].items == std::vector<std::u16string> { u"Hop", u"Spin" });
    CHECK(second.controls[0].value == 0);
    CHECK(second.controls[1].id == control_id(AttractionControl::ShowDelete));
    const InfoPage adding = attraction_page(AttractionTab::Mode, &f, &s, &info_units, 9);
    CHECK(adding.section == 2);
    REQUIRE(adding.controls.size() == 1); // Nothing to delete
    CHECK(adding.controls[0].value == -1);
}

TEST_CASE("the thoughts page shows the latest thoughts about the attraction first")
{
    StringTable s = table();
    s.add("Thought_ImLost1", u"Lost at %NAME%");
    s.add("Thought_ImTired1", u"Tired");
    save::model::Ride ride;
    ride.base.name = "Big One";
    ride.thoughts = { { 0, 1, 10, 0 }, { 0, 0, -1, 0 }, { 0, 2, 20, 5 }, { 0, 1, 5, 0 } };
    const AttractionFacts f { &ride.base, &ride, nullptr };
    const InfoUnits info_units;
    const InfoPage page = attraction_page(AttractionTab::Thoughts, &f, &s, &info_units);
    REQUIRE(page.lines.size() == 3);
    CHECK(page.lines[0].label == u"Tired");
    CHECK(page.lines[1].label == u"Lost at Big One");
    CHECK(page.lines[0].value.empty());
}

TEST_CASE("a thought one of the park's guests had is put in quotes after their name")
{
    StringTable s = table();
    s.add("Thought_ImTired1", u"Tired");
    save::model::Ride ride;
    ride.thoughts = { { .guest = 7, .thought = 2, .time = 20 }, { .guest = 8, .thought = 2, .time = 10 } };
    std::vector<save::model::Guest> guests(1);
    guests[0].person = { .id = 7, .name = "Anna B" };
    const AttractionFacts f { .common = &ride.base, .ride = &ride, .guests = guests };
    const InfoUnits info_units;
    const InfoPage page = attraction_page(AttractionTab::Thoughts, &f, &s, &info_units);
    REQUIRE(page.lines.size() == 2);
    CHECK(page.lines[0].label == u"Anna B:\"Tired\"");
    CHECK(page.lines[1].label == u"Tired"); // A guest no longer in the park
}

TEST_CASE("a stall's thought about an item it sells names the item; one about nothing it sells names the stall")
{
    StringTable s = table();
    s.add("Thought_ImLost1", u"Lost at %NAME%");
    save::model::Stall stall;
    stall.base.name = "Corner Shop";
    stall.items = { { .id = 301, .name = "Cola" } };
    stall.thoughts = { { .guest = 4, .thought = 1, .time = 10, .variant = 0, .about = 301 }, { .guest = 4, .thought = 1, .time = 5, .variant = 0, .about = 999 } };
    const AttractionFacts f { &stall.base, nullptr, &stall };
    const InfoUnits info_units;
    const InfoPage page = attraction_page(AttractionTab::Thoughts, &f, &s, &info_units);
    REQUIRE(page.lines.size() == 2);
    CHECK(page.lines[0].label == u"Lost at Cola");
    CHECK(page.lines[1].label == u"Lost at Corner Shop");
}

TEST_CASE("values the save does not hold are shown as missing, and what it holds can be changed")
{
    StringTable s = table();
    s.add("RideInspectionIntervalEvery30Mins", u"Half hourly");
    s.add("AttractionCustomersDialogLabel_Sold", u"%NAME% sold");
    s.add("AttractionCustomersDialogLabel_Customers", u"Per hour");
    save::model::Ride ride;
    ride.kind = save::model::RideKind::Flat;
    ride.ticket_price = { 150 };
    ride.breakdown.inspection_interval = 2;
    const AttractionFacts f { &ride.base, &ride, nullptr, { 3, 4, 5 } };

    const InfoUnits info_units;
    const InfoPage money = attraction_page(AttractionTab::Finances, &f, &s, &info_units);
    REQUIRE(money.controls.size() == 1);
    CHECK(money.controls[0].id == control_id(AttractionControl::Price));
    CHECK(money.controls[0].value == 150);
    CHECK(money.controls[0].decimals == 2);
    CHECK(money.controls[0].maximum == kMostRidePrice);
    CHECK(money.controls_after == 0u);

    const InfoPage people = attraction_page(AttractionTab::Customers, &f, &s, &info_units);
    CHECK(std::ranges::find(people.lines, std::u16string(u"Per hour"), &InfoLine::label)->value == kMissingValue);

    const InfoPage care = attraction_page(AttractionTab::Maintenance, &f, &s, &info_units);
    REQUIRE(care.controls.size() == 2); // The interval, and the mechanic's button beside it
    CHECK(care.controls[1].enabled);    // Never greyed
    CHECK(care.controls[0].items.size() == 7);
    CHECK(care.controls[0].items[2] == u"Half hourly");
    CHECK(care.controls[0].value == 2);

    const InfoPage cars = attraction_page(AttractionTab::Vehicles, &f, &s, &info_units);
    REQUIRE(cars.controls.size() == 1);
    CHECK(cars.controls[0].kind == InfoControlKind::Paint);
    CHECK(cars.controls[0].paints == std::vector<usize> { 3, 4, 5 });
    // The name, the tune, the state, then the buttons: pulling down, finding it and riding along.
    const InfoPage details = attraction_page(AttractionTab::View, &f, &s, &info_units);
    REQUIRE(details.controls.size() == 6);
    CHECK(details.controls[0].kind == InfoControlKind::Text);
    CHECK(details.controls[0].text == details.title);
    CHECK(details.controls[1].id == control_id(AttractionControl::Music));
    CHECK(details.controls[1].beside);
    CHECK(details.controls[1].value == 0);
    CHECK_FALSE(details.controls[3].beside);
    CHECK(details.controls[3].id == control_id(AttractionControl::Demolish));
    CHECK(details.controls[3].enabled);
    CHECK(details.controls[4].id == control_id(AttractionControl::Locate));
    CHECK(details.controls[4].beside);

    save::model::Stall stall;
    stall.base.symbol = "SweetShopStall:shs";
    save::model::StallItem sweets;
    sweets.price = { 90 };
    sweets.total_sold = 41;
    stall.items = { sweets, sweets };
    const AttractionFacts shop { &stall.base, nullptr, &stall, { 1 } };
    const InfoPage items = attraction_page(AttractionTab::Items, &shop, &s, &info_units);
    // The menu: a line for each item, with its name and price.
    REQUIRE(items.menu.has_value());
    REQUIRE(items.menu->lines.size() == 2);
    CHECK(items.menu->lines[1].name == u"Sweets");
    CHECK(items.menu->lines[1].price.value == 90);
    CHECK(items.menu->ids[std::to_underlying(MenuAction::Price)] == control_id(AttractionControl::ItemPrice));
    const InfoPage sold = attraction_page(AttractionTab::Customers, &shop, &s, &info_units);
    CHECK(std::ranges::find(sold.lines, std::u16string(u"Sweets sold"), &InfoLine::label)->value == u"41");
    // A stall has no tune; its name, state, two buttons and its paint.
    CHECK(attraction_page(AttractionTab::View, &shop, &s, &info_units).controls.size() == 5);
}

TEST_CASE("a placed ride's fence button is greyed until it is placed, and held down while its looks are out")
{
    save::model::Ride ride;
    ride.kind = save::model::RideKind::Flat;
    AttractionFacts f { &ride.base, &ride, nullptr, { } };
    f.station = true;
    const StringTable s = table();
    const auto find = [](const InfoPage& page, AttractionControl id) { return std::ranges::find(page.controls, control_id(id), &InfoControl::id); };

    const InfoUnits info_units;
    const InfoPage page = attraction_page(AttractionTab::View, &f, &s, &info_units);
    REQUIRE(find(page, AttractionControl::Fence) != page.controls.end());
    CHECK(find(page, AttractionControl::Fence)->enabled);
    CHECK(find(page, AttractionControl::Fence)->value == 0);
    // Next to it, the button that takes the fence away.
    const auto no_fence = find(page, AttractionControl::NoFence);
    REQUIRE(no_fence == find(page, AttractionControl::Fence) + 1);
    CHECK(no_fence->enabled);

    // Its panel of looks open: held down, the doors' buttons not.
    f.held_control = control_id(AttractionControl::Fence);
    const InfoPage held = attraction_page(AttractionTab::View, &f, &s, &info_units);
    CHECK(find(held, AttractionControl::Fence)->value == 1);
    CHECK(find(held, AttractionControl::Entrance)->value == 0);

    f.station = false; // Not placed: greyed
    const InfoPage unplaced = attraction_page(AttractionTab::View, &f, &s, &info_units);
    CHECK_FALSE(find(unplaced, AttractionControl::Fence)->enabled);
    CHECK_FALSE(find(unplaced, AttractionControl::NoFence)->enabled);
}

TEST_CASE("a stall's items page offers what its kind sells and is not yet on its menu")
{
    save::model::Stall stall;
    stall.base.symbol = "BurgerStall:sta";
    stall.sync = true;
    stall.items = { save::model::StallItem { .kind_symbol = "Burger:cid", .price = { 150 } } };
    AttractionFacts f { &stall.base, nullptr, &stall, { } };
    f.offers = { "Burger:cid", "MedBurger:cid", "LrgBurger:cid" };
    const park::CarriedKind burger { .symbol = "Burger:cid", .name_text = "CarriedItem_Hamburger", .icon = "BurgerIcon", .extras = { "Ketchup:ced", "Relish:ced" } };
    f.carried = std::span(&burger, 1);
    stall.extras = { save::model::StallExtra { .kind_symbol = "Ketchup:ced", .level = 1 } };
    stall.items[0].extras = 1;
    StringTable s = table();
    s.add("CarriedItem_Hamburger", u"Hamburger");
    const InfoUnits info_units;
    const InfoPage page = attraction_page(AttractionTab::Items, &f, &s, &info_units);
    REQUIRE(page.menu.has_value());
    const StallMenuView& menu = *page.menu;
    CHECK(menu.sync);
    CHECK(menu.most_price == kMostRidePrice);
    CHECK(menu.price_step == kItemPriceStep);
    // Every good the kind sells stays on the strip, named as its item is when known.
    REQUIRE(menu.goods.size() == 3);
    CHECK(menu.goods[0].name == u"Hamburger");
    CHECK(menu.goods[0].icon == "BurgerIcon");
    CHECK(menu.goods[1].name == u"MedBurger");
    REQUIRE(menu.lines.size() == 1);
    CHECK(menu.lines[0].icon == "BurgerIcon");
    CHECK(menu.lines[0].ticked == 1);
    // The item's first extra is the stall's first; its second the stall does not offer.
    REQUIRE(menu.lines[0].extras.size() == 2);
    CHECK(menu.lines[0].extras[0] == std::optional<usize>(0));
    CHECK_FALSE(menu.lines[0].extras[1].has_value());
}

TEST_CASE("a stall's extras page sets how much of each extra goes on")
{
    StringTable s = table();
    s.add("GUITextSymbol_ShopExtraSetting_NotProvided", u"Not Provided");
    s.add("GUITextSymbol_ShopExtraSetting_GuestChoice", u"Guest Choice");
    save::model::Stall stall;
    stall.extras = { save::model::StallExtra { .kind_symbol = "Ketchup:ced", .level = 5 } };
    const InfoUnits info_units;
    const AttractionFacts attraction_facts { &stall.base, nullptr, &stall, { } };
    const InfoPage page = attraction_page(AttractionTab::Extras, &attraction_facts, &s, &info_units);
    REQUIRE(page.controls.size() == 1);
    CHECK(page.controls[0].id == control_id(AttractionControl::ExtraLevel, 0));
    CHECK(page.controls[0].label == u"Ketchup");
    REQUIRE(page.controls[0].items.size() == 6);
    CHECK(page.controls[0].items.front() == u"Not Provided");
    CHECK(page.controls[0].items[5] == u"Guest Choice");
    CHECK(page.controls[0].value == 5);
}

TEST_CASE("a running ride shows its riders an hour, the wait its queue now has and its seats")
{
    StringTable s = table();
    s.add("AttractionCustomersDialogLabel_Customers", u"Per hour");
    s.add("AttractionCustomersDialogLabel_QueueTime", u"Queue");
    s.add("AttractionVehicleDialogLabelCapacity", u"Seats");
    s.add("ZeroMinutes", u"# mins");
    s.add("ManyMinutes", u"# minutes");
    save::model::Ride ride;
    ride.kind = save::model::RideKind::Tracked;
    ride.stations.emplace_back().queue_time = { 600 }; // What the save kept, shown till the ride's rate is measured
    AttractionFacts f { &ride.base, &ride, nullptr };
    f.flow = RideFlow { .seats = 24, .queued = 60, .per_hour = 720 };
    const auto value = [](const InfoPage& page, std::u16string_view label) { return std::ranges::find(page.lines, std::u16string(label), &InfoLine::label)->value; };

    const InfoUnits info_units;
    const InfoPage people = attraction_page(AttractionTab::Customers, &f, &s, &info_units);
    CHECK(value(people, u"Per hour") == u"720");
    CHECK(value(people, u"Queue") == u"5 minutes"); // 60 in line at 12 a minute, in whole minutes
    s.add("AttractionVehicleDialogLabelPassengersPerRide", u"%NUMBER% a go");
    CHECK(value(attraction_page(AttractionTab::Vehicles, &f, &s, &info_units), u"Seats") == u"24 a go");
    ride.seats = { { .car = 0, .seat = 0 }, { .car = 0, .seat = 1 }, { .car = 1, .seat = 0 } };
    s.add("AttractionVehicleDialogLabelPassengersPerCar", u"%NUMBER% a car");
    CHECK(value(attraction_page(AttractionTab::Vehicles, &f, &s, &info_units), u"Seats") == u"2 a car");
    // A kind that runs no cars, which guests walk, takes any number.
    {
        s.add("Cash_Unlimited", u"no end");
        save::model::Ride walk = ride;
        walk.seats.clear();
        AttractionFacts walked { &walk.base, &walk, nullptr };
        walked.flow = f.flow;
        walked.carless = true;
        CHECK(value(attraction_page(AttractionTab::Vehicles, &walked, &s, &info_units), u"Seats") == u"no end");
    }

    f.flow->per_hour = 0; // Not yet measured: the wait the park was saved with, and none without one
    CHECK(value(attraction_page(AttractionTab::Customers, &f, &s, &info_units), u"Queue") == u"10 minutes");
    ride.stations.front().queue_time = { };
    CHECK(value(attraction_page(AttractionTab::Customers, &f, &s, &info_units), u"Queue") == kMissingValue);
    // Its goes not yet measured, what it takes tells the wait instead.
    f.takings = Takings { .customers_per_hour = 720 };
    CHECK(value(attraction_page(AttractionTab::Customers, &f, &s, &info_units), u"Queue") == u"5 minutes");
    f.takings.reset();
    f.flow->queued = 0;
    CHECK(value(attraction_page(AttractionTab::Customers, &f, &s, &info_units), u"Queue") == u"0 mins");
}

TEST_CASE("a running attraction's finances and customers follow what it takes, its age and the guests' favourites")
{
    StringTable s = table();
    s.add("AttractionNumberArea_PerHour", u"# an hour");
    s.add("AttractionFinancesDialogLabel_Income", u"Income");
    s.add("AttractionFinancesDialogLabel_RunningCost", u"Upkeep");
    s.add("AttractionFinancesDialogLabel_Profit", u"Gain");
    s.add("AttractionFinancesDialogLabel_CostPerInspection", u"Inspection");
    s.add("AttractionCustomersDialogLabel_Customers", u"Riders");
    s.add("AttractionCustomersDialogLabel_TotalCustomers", u"All riders");
    s.add("AttractionCustomersDialogLabel_AgeYears", u"Built");
    s.add("AttractionCustomersDialogLabel_FavouriteRide", u"Favourite of");
    s.add("AttractionCustomersDialogLabel_Popularity", u"Liked");
    s.add("AttractionCustomersDialogLabel_Satisfaction", u"Pleased");
    s.add("AttractionCustomersDialogLabel_QueueTime", u"Queue");
    s.add("TwoGuests", u"# guests");
    s.add("ZeroYearsAgo", u"This year");
    s.add("OneYearAgo", u"# year ago");
    s.add("ManyYearsAgo", u"# years ago");
    const auto value = [](const InfoPage& page, std::u16string_view label) {
        const auto line = std::ranges::find(page.lines, std::u16string(label), &InfoLine::label);
        REQUIRE(line != page.lines.end());
        return line->value;
    };
    const InfoUnits units;
    const auto money = [&](i64 hundredths) { return money_text(&units.currency, units::Money { hundredths }); };

    save::model::Ride ride;
    ride.kind = save::model::RideKind::Flat;
    ride.base.id = 7;
    ride.base.total_profit = { 10'000 };
    ride.base.total_guests = 50;
    ride.base.running_cost = { 100 }; // A week
    ride.base.build_time = { 2 * save::model::GameClock::kUnitsPerYear + 10 };
    ride.stations.emplace_back();
    std::vector<save::model::Guest> guests(3);
    guests[0].favourite_ride = { 7 };
    guests[2].favourite_ride = { 7 };
    AttractionFacts f { &ride.base, &ride, nullptr };
    f.guests = guests;

    // Not running: only what the save keeps, the costs an hour, and no age without a calendar.
    InfoPage page = attraction_page(AttractionTab::Finances, &f, &s, &units);
    const auto weekly = static_cast<i64>(std::llround(units::kHour.value / simulation::park::kWeekSeconds.value));
    CHECK(value(page, u"Income") == kMissingValue);
    CHECK(value(page, u"Upkeep") == money(100 * weekly) + u" an hour");
    CHECK(value(page, u"Gain") == kMissingValue);
    CHECK(value(page, u"Profit") == money(10'000));
    // Laid out as the game does: the price over the projections, a gap, the total; no inspection line, as mechanics
    // inspect for their wages alone.
    REQUIRE(page.lines.size() == 5);
    CHECK(page.controls_after == 0u);
    CHECK(page.lines[3].label.empty());
    CHECK_FALSE(std::ranges::contains(page.lines, std::u16string(u"Inspection"), &InfoLine::label));
    page = attraction_page(AttractionTab::Customers, &f, &s, &units);
    CHECK(value(page, u"Built") == kMissingValue);
    CHECK(value(page, u"Favourite of") == u"2 guests");
    // In the game's order, the short ones two to a row.
    {
        std::vector<std::u16string> labels;
        for (const InfoLine& l : page.lines)
            labels.push_back(l.label);
        CHECK(labels == std::vector<std::u16string> { u"Riders", u"Liked", u"Pleased", u"Queue", u"All riders", u"Favourite of", u"Built" });
        std::vector<bool> halves;
        for (const InfoLine& l : page.lines)
            halves.push_back(l.half);
        CHECK(halves == std::vector<bool> { false, true, true, true, true, false, false }); // Favourites are too wide for half
    }

    // Running: what it took since loaded adds to the totals, and the hour's rates fill the projections.
    f.flow = RideFlow { .per_hour = 360 };
    f.takings = Takings { .income = { 500 }, .customers = 5, .income_per_hour = { 3600 }, .customers_per_hour = 36 };
    f.now = ride.base.build_time.value;
    page = attraction_page(AttractionTab::Finances, &f, &s, &units);
    CHECK(value(page, u"Income") == money(3600) + u" an hour");
    CHECK(value(page, u"Gain") == money(3600 - 100 * weekly) + u" an hour");
    CHECK(value(page, u"Profit") == money(10'500));
    page = attraction_page(AttractionTab::Customers, &f, &s, &units);
    CHECK(value(page, u"Riders") == u"360 an hour"); // A ride's as its goes leave
    f.flow = RideFlow { };
    CHECK(value(attraction_page(AttractionTab::Customers, &f, &s, &units), u"Riders") == u"36 an hour"); // Not yet measured so
    CHECK(value(page, u"All riders") == u"55");
    CHECK(value(page, u"Built") == u"This year");
    f.now = *f.now + save::model::GameClock::kUnitsPerYear;
    CHECK(value(attraction_page(AttractionTab::Customers, &f, &s, &units), u"Built") == u"1 year ago");
    f.now = *f.now + 2.5f * save::model::GameClock::kUnitsPerYear;
    CHECK(value(attraction_page(AttractionTab::Customers, &f, &s, &units), u"Built") == u"3 years ago");

    // A stall's customers an hour are as the park measures it taking them, and its cost is not a ride's.
    save::model::Stall stall;
    AttractionFacts shop { &stall.base, nullptr, &stall };
    shop.takings = Takings { .customers_per_hour = 41.6f };
    CHECK(value(attraction_page(AttractionTab::Customers, &shop, &s, &units), u"Riders") == u"42 an hour");
    {
        // With no queue, no wait nor favourites.
        const InfoPage sold = attraction_page(AttractionTab::Customers, &shop, &s, &units);
        REQUIRE(sold.lines.size() >= 4);
        CHECK(sold.lines[2].label == u"Pleased");
        CHECK(sold.lines[3].label == u"All riders");
    }
    CHECK(value(attraction_page(AttractionTab::Finances, &shop, &s, &units), u"Upkeep") == money(0) + u" an hour");
    CHECK(attraction_page(AttractionTab::Finances, &shop, &s, &units).lines.front().label.empty()); // Where a price would be
}

TEST_CASE("saved messages name tabs by number: a breakdown opens maintenance, a long queue the operating mode")
{
    CHECK(message_tab(8) == AttractionTab::Maintenance);
    CHECK(message_tab(6) == AttractionTab::Mode);
    CHECK(message_tab(4) == AttractionTab::Items);
    CHECK(message_tab(0) == AttractionTab::View);
    CHECK_FALSE(message_tab(-1));
    CHECK(message_tab(11) == AttractionTab::Items);
    CHECK_FALSE(message_tab(99));
    CHECK(message_panel(AttractionTab::Maintenance) == 8);
    CHECK(message_panel(AttractionTab::Items) == 4);
    CHECK(message_panel(AttractionTab::Thoughts) == 10);
}

TEST_CASE("a distance shows in whole metres, or whole feet in imperial units")
{
    CHECK(distance_text(12.4f, DistanceUnits::Metric) == u"12 m");
    CHECK(distance_text(12.4f, DistanceUnits::SI) == u"12 m");
    CHECK(distance_text(10.0f, DistanceUnits::Imperial) == u"33 ft");
}

TEST_CASE("in a park with free rides a ride's and a gallery's finances say so in place of a price, a facility's do not")
{
    StringTable s = table();
    s.add("FinancialSummary_FreeRides", u"Free");
    save::model::Ride ride;
    ride.base.symbol = "Spinner:rid";
    AttractionFacts f { &ride.base, &ride, nullptr };
    f.free_rides = true;
    const auto free_line = [&](save::model::RideKind kind) {
        ride.kind = kind;
        const InfoUnits info_units;
        const InfoPage page = attraction_page(AttractionTab::Finances, &f, &s, &info_units);
        return page.lines.front().label == u"Free" && page.controls.empty(); // In place of the price, over the sums
    };
    CHECK(free_line(save::model::RideKind::Tracked));
    CHECK(free_line(save::model::RideKind::Flat));
    CHECK(free_line(save::model::RideKind::Gallery));
    CHECK_FALSE(free_line(save::model::RideKind::Special));
}

TEST_CASE("a viewing gallery's maintenance page tells of its enclosure's fence and calls a mechanic to it")
{
    StringTable s = table();
    s.add("EnclosureMaintenanceDialogLabel_Stability", u"Reliable");
    s.add("EnclosureMaintenanceDialogLabel_Condition", u"Whole");
    s.add("EnclosureMaintenanceDialogLabel_TimeSinceLastInspection", u"Since a look");
    s.add("EnclosureMaintenanceDialogLabel_TimeSinceLastBreakdown", u"Since a break");
    s.add("RideInspectionIntervalNever", u"Not yet");
    save::model::Ride ride;
    ride.kind = save::model::RideKind::Gallery;
    ride.breakdown.reliability = 10; // The gallery's own, which the page does not show
    AttractionFacts f { .common = &ride.base, .ride = &ride };
    f.fence = AttractionFacts::Fence { .care = { .reliability = units::Share { 0.75f }, .inspect_every = 4, .since_inspection = units::Seconds { 600 } }, .condition = units::Share { 0.5f } };
    const InfoUnits info_units;
    const InfoPage care = attraction_page(AttractionTab::Maintenance, &f, &s, &info_units);
    REQUIRE(care.lines.size() == 4);
    CHECK(care.lines[0].label == u"Reliable");
    CHECK(care.lines[0].bar == doctest::Approx(0.75f));
    CHECK(care.lines[1].label == u"Whole");
    CHECK(care.lines[1].bar == doctest::Approx(0.5f));
    CHECK(care.lines[2].value == u"10");      // Minutes
    CHECK(care.lines[3].value == u"Not yet"); // Never broken
    REQUIRE(care.controls.size() == 2);
    CHECK(care.controls[0].id == control_id(AttractionControl::Inspection));
    CHECK(care.controls[0].value == 4);
    CHECK(care.controls[1].id == control_id(AttractionControl::Mechanic));

    f.fence->care.since_breakdown = units::Seconds { 1800 };
    CHECK(attraction_page(AttractionTab::Maintenance, &f, &s, &info_units).lines[3].value == u"30");
}
