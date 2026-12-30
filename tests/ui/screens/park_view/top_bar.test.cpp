// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/park_view/top_bar.hpp"

#include "core/types.hpp"
#include "ui/desktop.hpp"
#include "ui/game_style.hpp"

#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::ui;
namespace units = rct3::units;
using namespace rct3::ui::screens;
using namespace rct3::ui::screens::park_view;

namespace
{
    struct Fixture
    {
        StringTable strings;
        Desktop desktop;
        ParkBar* bar = nullptr;

        Fixture()
        {
            strings.add("Playing_PauseHelp", u"Halt");
            strings.add("WeatherType_Cloudy_TT", u"Wolken");
            strings.add("Toolbar_TT_DayNight", u"Tag und Nacht");
            bar = &desktop.root().add<ParkBar>("bar", game_skins::park_bar_style(), *build_park_bar(&rct3::ui::builtin_layout(), &builtin_palette(), &strings), &strings);
            desktop.layout({ 0, 0, 1000, 700 });
            desktop.update({ });
        }

        void click(const Widget* w)
        {
            const Point p { (w->rect().x0 + w->rect().x1) / 2, (w->rect().y0 + w->rect().y1) / 2 };
            desktop.update({ p, true });
            desktop.update({ p, false });
        }
    };
} // namespace

TEST_CASE("the bar's date names the month and year, then the time")
{
    StringTable strings;
    strings.add("Month0", u"March");
    strings.add("Year", u"Year");
    CHECK(park_bar_date(&strings, 0, 2, 13 * 60 + 5, true) == u"March, Year 2  1:05 pm");
    CHECK(park_bar_date(&strings, 0, 2, 13 * 60 + 5, false) == u"March, Year 2  13:05");
}

TEST_CASE("the bar sits centred along the top, its items inside it and in order")
{
    Fixture f;
    const Rect r = f.bar->rect();
    CHECK(r.x0 == doctest::Approx((1000 - park_bar::kWidth) / 2));
    CHECK(r.y0 == 0);
    CHECK(r.height() == park_bar::kHeight);
    f32 last = r.x0;
    for (const auto& child : f.bar->children())
    {
        // Hidden ones may share a place with another, as the money's two arrows do. The escaped animals button
        // sits over the empty end of the date's room, as the game has it.
        if (!child->visible || child->name() == "escaped_animals")
            continue;
        const Rect c = child->rect();
        CHECK(c.x0 >= last);
        CHECK(c.x1 <= r.x1);
        CHECK(c.y0 >= r.y0);
        CHECK(c.y1 <= r.y1 - park_bar::kLowerEdge);
        last = c.x1;
    }
    CHECK(f.bar->speed_button(0).tooltip == u"Halt");
}

TEST_CASE("the speed buttons ask for a speed, and the bar shows the one it is given")
{
    Fixture f;
    CHECK_FALSE(f.bar->take_speed());
    f.click(&f.bar->speed_button(3));
    CHECK(f.bar->take_speed() == simulation::GameSpeed { simulation::Speed::Fastest, false });
    CHECK_FALSE(f.bar->take_speed());
    CHECK(f.bar->speed_button(3).icon == "Top_SuperFastForward"); // not shown until given

    ParkBarValues v;
    v.speed = { simulation::Speed::Fastest, false };
    f.bar->show(&v);
    CHECK(f.bar->speed_button(3).icon == "Top_SuperFastForwardSelected");
    CHECK(f.bar->speed_button(1).icon == "Top_Play");

    // Pause keeps the speed it pauses.
    f.click(&f.bar->speed_button(0));
    CHECK(f.bar->take_speed() == simulation::GameSpeed { simulation::Speed::Fastest, true });
    v.speed.paused = true;
    f.bar->show(&v);
    CHECK(f.bar->speed_button(0).icon == "Top_PauseSelected");
    CHECK(f.bar->speed_button(3).icon == "Top_SuperFastForward");
}

TEST_CASE("the bar's values are written from the park's state")
{
    StringTable strings;
    strings.add("Month1", u"April");
    strings.add("Year", u"Year");
    strings.add("Cash_Unlimited", u"no limit");
    simulation::park::ParkState state;
    state.cash = units::Money { -150075 };
    state.guests = 312;
    state.rating = 0.5f;
    state.temperature = units::Degrees { 30.2f };
    state.date.month = 1;
    state.date.year = 2;
    state.weather = save::model::WeatherType::Sunny;
    ParkBarUnits units;
    units.currency = { u"$", u"", u"." };
    const ParkBarValues v = park_bar_values(&state, 0.75f, &strings, &units);
    CHECK(v.money == u"-$1,500.75");
    CHECK(v.guests == u"312");
    CHECK(v.rating == 0.5f);
    CHECK(v.temperature == u"30\u00b0C");
    CHECK(v.date == u"April, Year 3  6:00 pm");
    CHECK(v.weather == save::model::WeatherType::Sunny);
    CHECK(v.money_help.empty()); // No month ended yet

    // After a month, an arrow the way it went, and its profit under the pointer.
    strings.add("Rct3pp_LastMonthProfit", u"Last month:");
    CHECK_FALSE(v.money_rose);
    CHECK(park_bar_values(&state, 0.75f, &strings, &units, 2500).money_rose == true);
    CHECK(park_bar_values(&state, 0.75f, &strings, &units, 2500).money == u"-$1,500.75");
    CHECK(park_bar_values(&state, 0.75f, &strings, &units, 2500).money_help == u"Last month: $25.00");
    CHECK(park_bar_values(&state, 0.75f, &strings, &units, -2500).money_rose == false);
    CHECK_FALSE(park_bar_values(&state, 0.75f, &strings, &units, 0).money_rose);

    state.cash.reset();
    units.fahrenheit = true;
    units.twelve_hour = false;
    const ParkBarValues w = park_bar_values(&state, 0.75f, &strings, &units);
    CHECK(w.money == u"no limit");
    CHECK(w.temperature == u"86\u00b0F");
    CHECK(w.date == u"April, Year 3  18:00");
}

TEST_CASE("the weather shows with its help, and the forecast only when it changes")
{
    Fixture f;
    CHECK_FALSE(f.bar->weather().visible);
    ParkBarValues v;
    v.weather = save::model::WeatherType::Cloudy;
    v.forecast = save::model::WeatherType::Cloudy;
    v.date = u"May";
    f.bar->show(&v);
    CHECK(f.bar->weather().visible);
    CHECK(f.bar->weather().skin == "IconCloud");
    CHECK(f.bar->weather().tooltip == u"Wolken");
    CHECK_FALSE(f.bar->forecast().visible);
    CHECK(f.bar->date().text == u"May");

    v.forecast = save::model::WeatherType::Snowstorm;
    f.bar->show(&v);
    CHECK(f.bar->forecast().visible);
    CHECK(f.bar->forecast().skin == "IconSnow");
}

TEST_CASE("the rating's help gives its number, then its parts once a week has been rated")
{
    StringTable strings;
    strings.add("Toolbar_TT_ParkRating", u"Rating:");
    strings.add("Rct3pp_RatingHappiness", u"Happy:");
    strings.add("Rct3pp_RatingRides", u"Rides:");
    strings.add("Rct3pp_RatingReliability", u"Up:");
    strings.add("Rct3pp_RatingGuests", u"Guests:");
    strings.add("Rct3pp_RatingLitter", u"Litter:");
    strings.add("Rct3pp_RatingHarder", u"Harder:");
    strings.add("Rct3pp_RatingScore", u"Score:");
    CHECK(park_rating_help(&strings, 0.4f, std::nullopt) == u"Rating: 400");

    simulation::park::RatingParts parts;
    parts.happiness = 300;
    parts.rides = 50;
    parts.reliability = 40;
    parts.guests = 30;
    parts.litter = -20;
    parts.total = 400;
    CHECK(park_rating_help(&strings, 0.4f, parts) == u"Rating: 400\nHappy: +300\nRides: +50\nUp: +40\nGuests: +30\nLitter: -20\nScore: 400");
}

TEST_CASE("the day mode button shows only with a mode, and makes room for itself")
{
    Fixture f;
    CHECK_FALSE(f.bar->day_mode_button().visible);
    const f32 money = f.bar->money().rect().width();

    ParkBarValues v;
    v.day_mode = simulation::DayMode::AlwaysNight;
    f.bar->show(&v);
    f.desktop.update({ });
    CHECK(f.bar->day_mode_button().visible);
    CHECK(f.bar->day_mode_button().icon == "GUI2_DayNightCycle_Night");
    CHECK(f.bar->day_mode_button().tooltip == u"Tag und Nacht");
    CHECK(f.bar->day_mode_button().rect().x0 > f.bar->objective_button().rect().x1);
    CHECK(f.bar->speed_button(0).rect().x0 > f.bar->day_mode_button().rect().x1);
    CHECK(f.bar->money().rect().width() < money);

    v.day_mode.reset();
    f.bar->show(&v);
    f.desktop.update({ });
    CHECK_FALSE(f.bar->day_mode_button().visible);
    CHECK(f.bar->money().rect().width() == doctest::Approx(money));
}

TEST_CASE("the day mode button opens the modes below it, and picking one asks for it")
{
    Fixture f;
    ParkBarValues v;
    v.day_mode = simulation::DayMode::ParkHours;
    f.bar->show(&v);
    f.desktop.update({ });
    CHECK_FALSE(f.bar->day_mode_choice(1).visible);

    f.click(&f.bar->day_mode_button());
    f.desktop.update({ });
    const Rect button = f.bar->day_mode_button().rect();
    const Rect day = f.bar->day_mode_choice(1).rect();
    const Rect both = f.bar->day_mode_choice(0).rect();
    const Rect night = f.bar->day_mode_choice(2).rect();
    REQUIRE(f.bar->day_mode_choice(1).visible);
    CHECK(both.y0 >= button.y1); // Below the button, the bar's edge down
    CHECK(day.x1 <= both.x0 + 1);
    CHECK(night.x0 >= both.x1 - 1);
    CHECK_FALSE(f.bar->take_day_mode());

    f.click(&f.bar->day_mode_choice(2));
    CHECK(f.bar->take_day_mode() == simulation::DayMode::AlwaysNight);
    CHECK_FALSE(f.bar->take_day_mode());
    CHECK_FALSE(f.bar->day_mode_choice(2).visible);
}

TEST_CASE("a double click on the money asks for the finances")
{
    Fixture f;
    f.click(&f.bar->money());
    CHECK_FALSE(f.bar->take_finances());
    f.click(&f.bar->money());
    CHECK(f.bar->take_finances());
    CHECK_FALSE(f.bar->take_finances());

    // Two clicks far apart are two single clicks.
    f.desktop.update({ }, UpdateContext { .elapsed = units::Seconds { 1 } });
    f.click(&f.bar->money());
    f.desktop.update({ }, UpdateContext { .elapsed = units::Seconds { 1 } });
    f.click(&f.bar->money());
    CHECK_FALSE(f.bar->take_finances());
}

TEST_CASE("the bar's last button turns the people's highlights on and off, off at first")
{
    Fixture f;
    CHECK_FALSE(f.bar->highlights());
    CHECK(f.bar->highlight_button().icon == "Guest_Group_Disabled");
    f.click(&f.bar->highlight_button());
    f.desktop.update({ });
    CHECK(f.bar->highlights());
    CHECK(f.bar->highlight_button().icon == "Guest_Group");
    f.click(&f.bar->highlight_button());
    f.desktop.update({ });
    CHECK_FALSE(f.bar->highlights());
}

TEST_CASE("the escaped animals button may be pressed only while animals are loose, telling which")
{
    Fixture f;
    f.strings.add("DartCam_DoTheDartCam", u"Los");
    f.strings.add("DartCam_NoAnimalsEscaped", u"Ruhig");
    widgets::Button& button = f.bar->escaped_button();
    CHECK(button.icon == "DartCam_TopButton");
    CHECK(button.rect().x1 < f.bar->highlight_button().rect().x0);
    const ParkBarValues park_bar_values;
    f.bar->show(&park_bar_values);
    CHECK_FALSE(button.enabled);
    CHECK(button.tooltip == u"Ruhig");
    f.click(&button);
    CHECK_FALSE(button.take_click());
    const ParkBarValues animals_loose { .animals_loose = true };
    f.bar->show(&animals_loose);
    CHECK(button.enabled);
    CHECK(button.tooltip == u"Los");
    f.click(&button);
    CHECK(button.take_click());
}

TEST_CASE("an arrow before the money shows which way last month went")
{
    Fixture f;
    const auto shown = [&](std::string_view name) { return f.bar->find(name)->visible; };
    CHECK_FALSE(shown("money_rose"));
    CHECK_FALSE(shown("money_fell"));
    ParkBarValues v;
    v.money_rose = true;
    v.money_help = u"Last month: $25.00";
    f.bar->show(&v);
    CHECK(shown("money_rose"));
    CHECK_FALSE(shown("money_fell"));
    CHECK(f.bar->find("money_rose")->tooltip == u"Last month: $25.00");
    CHECK(f.bar->find("money_rose")->rect().x1 <= f.bar->money().rect().x0);
    v.money_rose = false;
    f.bar->show(&v);
    CHECK_FALSE(shown("money_rose"));
    CHECK(shown("money_fell"));
    v.money_rose.reset();
    f.bar->show(&v);
    CHECK_FALSE(shown("money_fell"));
}

TEST_CASE("the layout file's park bar puts each item where the bar has it on a 1280 by 720 screen")
{
    StringTable strings;
    Desktop desktop;
    auto& bar = desktop.root().add<ParkBar>("bar", game_skins::park_bar_style(), *build_park_bar(&rct3::ui::builtin_layout(), &builtin_palette(), &strings), &strings);
    desktop.layout({ 0, 0, 1280, 720 });
    desktop.update({ });
    desktop.layout({ 0, 0, 1280, 720 });

    CHECK(bar.rect().x0 == 300);
    CHECK(bar.rect().x1 == 980);
    CHECK(bar.rect().y1 == 28);
    struct Want
    {
        std::string_view name;
        Rect rect; ///< From the bar's top-left corner
    };
    const std::array wants {
        Want { "objective", { 5, 5, 21, 21 } },   Want { "Top_Pause", { 26, 6, 34, 19 } },     Want { "Top_Play", { 39, 6, 47, 19 } },  Want { "Top_FastForward", { 52, 6, 65, 19 } },  Want { "Top_SuperFastForward", { 70, 6, 87, 19 } }, Want { "money_rose", { 89, 8, 98, 17 } }, Want { "money_fell", { 89, 8, 98, 17 } },        Want { "money", { 98, 0, 189, 25 } },          Want { "guests", { 191, 0, 231, 25 } },    Want { "thumb_down", { 236, 5, 248, 20 } }, Want { "rating", { 250, 8, 275, 18 } },
        Want { "thumb_up", { 277, 5, 289, 20 } }, Want { "temperature", { 342, 0, 377, 25 } }, Want { "weather", { 377, 3, 397, 23 } }, Want { "forecast_arrow", { 397, 3, 406, 23 } }, Want { "forecast", { 406, 3, 426, 23 } },           Want { "date", { 426, 0, 636, 25 } },     Want { "escaped_animals", { 621, 5, 637, 21 } }, Want { "watch_display", { 639, 5, 655, 21 } }, Want { "highlight", { 657, 5, 673, 21 } },
    };
    for (const Want& want : wants)
    {
        CAPTURE(want.name);
        const auto found = bar.find(want.name);
        REQUIRE(found);
        CHECK(found->rect().x0 == 300 + want.rect.x0);
        CHECK(found->rect().y0 == want.rect.y0);
        CHECK(found->rect().x1 == 300 + want.rect.x1);
        CHECK(found->rect().y1 == want.rect.y1);
    }

    // With the day mode button: it and what follows it up to the divider, the money 10 narrower.
    ParkBarValues v;
    v.day_mode = simulation::DayMode::AlwaysDay;
    bar.show(&v);
    desktop.layout({ 0, 0, 1280, 720 });
    CHECK(bar.day_mode_button().rect().x0 == 326);
    CHECK(bar.day_mode_button().rect().x1 == 342);
    CHECK(bar.speed_button(0).rect().x0 == 347);
    CHECK(bar.money().rect().x0 == 419);
    CHECK(bar.money().rect().x1 == 500);
    CHECK(bar.find("thumb_up")->rect().x1 == 600);
    CHECK(bar.find("temperature")->rect().x0 == 642);
}

TEST_CASE("a park bar part without a widget the bar finds by name is an error, and so is one of another kind")
{
    const auto without = rct3::ui::parse_layout(R"({ "park.bar": { "kind": "group", "children": [ { "kind": "button", "name": "objective", "place": { "anchor": "top_left", "size": 16 } } ] } })", rct3::ui::builtin_layout());
    REQUIRE(without);
    const auto bar = build_park_bar(&*without, &builtin_palette(), nullptr);
    REQUIRE(!bar);
    CHECK(bar.error() == "park.bar needs a button named day_mode");

    const auto other = rct3::ui::parse_layout(R"({ "park.bar": { "kind": "group", "children": [ { "kind": "panel", "name": "objective", "place": { "anchor": "top_left", "size": 16 } } ] } })", rct3::ui::builtin_layout());
    REQUIRE(other);
    const auto wrong = build_park_bar(&*other, &builtin_palette(), nullptr);
    REQUIRE(!wrong);
    CHECK(wrong.error() == "park.bar needs a button named objective");
}
