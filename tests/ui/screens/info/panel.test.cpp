// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/info/panel.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "ui/desktop.hpp"
#include "ui/game_style.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <doctest/doctest.h>
#include <format>

using namespace rct3::ui;
using namespace rct3::ui::widgets;
using namespace rct3::ui::screens;
using namespace rct3::ui::screens::info;
using namespace rct3::ui::skin;
using namespace rct3::ui::font;

namespace
{
    struct Fixture
    {
        Desktop desktop;
        InfoPanel* panel = nullptr;

        Fixture()
        {
            panel = &desktop.root().add<InfoPanel>("info", game_skins::info_panel_style(&builtin_palette()));
            desktop.layout({ 0, 0, 1000, 700 });
            desktop.update({ });
        }

        void click(Point p)
        {
            PointerState s;
            s.position = p;
            desktop.update(s);
            s.down = true;
            desktop.update(s);
            s.down = false;
            desktop.update(s);
        }

        static Point middle(Rect r)
        {
            return { (r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2 };
        }
    };

    // Letters 10 wide.
    Font test_font()
    {
        rct3::ovl::Font f;
        f.metrics = { 0.1f, 1.5f, 0.5f };
        f.has_code_table = true;
        for (char16_t c = u'a'; c <= u'z'; ++c)
            f.glyphs.push_back({ c, 1, 0, { 0, 0, 0.1f, 0.1f }, { 0, 0 }, 0 });
        const std::array<Font::Page, 1> pages = { { { 4, 100, 100 } } };
        return Font::from(&f, pages);
    }

    std::vector<InfoTab> three()
    {
        return { { "A", u"a", 0, { }, false, { } }, { "B", u"b", 3, { }, false, { } }, { "C", u"c", 6, { }, false, { } } };
    }
} // namespace

TEST_CASE("tabs go round the ring from up and to the right, the fourth mirroring the first")
{
    const Point first = info_tab_offset(0);
    CHECK(first.x > 0);
    CHECK(first.y < 0);
    const Point up = info_tab_offset(1);
    CHECK(up.y < first.y);
    const Point left = info_tab_offset(3);
    CHECK(left.x == -first.x);
    CHECK(left.y == first.y);
}

TEST_CASE("the panel sits in the bottom-right corner, hidden until shown")
{
    Fixture f;
    CHECK_FALSE(f.panel->showing());
    f.panel->show(three(), 1);
    f.desktop.update({ });
    CHECK(f.panel->showing());
    const Rect disc = f.panel->disc();
    CHECK(disc.x1 == 1000 - info_panel::kDiscMargin);
    CHECK(disc.y1 == 700 - info_panel::kDiscMargin);
    CHECK(f.panel->tab_count() == 3);
    CHECK(f.panel->picked() == 1);
    CHECK(f.panel->tab(1).on);
    CHECK_FALSE(f.panel->tab(0).on);
    // The pointer goes through beside the disc, but not on it.
    CHECK(f.panel->covers(Fixture::middle(disc)));
    CHECK_FALSE(f.panel->covers({ disc.x1 - 2, disc.y0 + 2 }));
    CHECK_FALSE(f.panel->covers({ 10, 10 }));
    // With no page there is no strip to take the pointer, left of the disc either.
    CHECK_FALSE(f.panel->covers({ disc.x0 - 40, (disc.y0 + disc.y1) / 2 }));
}

TEST_CASE("picking a tab is told once, and the close button hides the panel")
{
    Fixture f;
    f.panel->show(three(), 0);
    f.desktop.update({ });
    f.click(Fixture::middle(f.panel->tab(2).rect()));
    CHECK(f.panel->take_picked() == 2u);
    CHECK_FALSE(f.panel->take_picked());
    CHECK(f.panel->tab(2).on);
    CHECK_FALSE(f.panel->tab(0).on);

    f.click({ 1000 - info_panel::kCloseRight - info_panel::kCloseSize / 2, 700 - info_panel::kCloseBottom - info_panel::kCloseSize / 2 });
    CHECK_FALSE(f.panel->showing());
    CHECK(f.panel->take_closed());
    CHECK_FALSE(f.panel->take_closed());
}

TEST_CASE("the arrow in the band puts the strip away until a tab is picked, and a page of lines is dark")
{
    Fixture f;
    f.panel->show(three(), 0);
    InfoPage page;
    page.title = u"Title";
    page.lines = { { u"One", u"1", false, "one" } };
    f.panel->show_page(&page);
    f.desktop.update({ });
    CHECK(static_cast<Label&>(*f.panel->body().find("one_label")).style.colour == builtin_palette().text);
    const Rect strip = f.panel->strip();
    const Point beside { strip.x0 + 40, (strip.y0 + strip.y1) / 2 };
    CHECK(f.panel->covers(beside));
    f.click(Fixture::middle(f.panel->find("hide")->rect()));
    CHECK_FALSE(f.panel->strip_shown());
    CHECK_FALSE(f.panel->covers(beside));
    CHECK_FALSE(f.panel->body().visible);
    f.click(Fixture::middle(f.panel->tab(0).rect()));
    CHECK(f.panel->strip_shown());
    CHECK(f.panel->body().visible);
}

TEST_CASE("the strip fits round the page's width beside the disc, and stands full height behind it")
{
    Fixture f;
    f.panel->show(three(), 0);
    InfoPage page;
    page.title = u"Title";
    page.lines = { { u"One", u"1" }, { u"Two", u"2" } };
    f.panel->show_page(&page);
    f.desktop.update({ });
    const Rect strip = f.panel->strip();
    CHECK(strip.x1 == f.panel->disc().x0 + info_panel::kStripOverlap);
    CHECK(strip.width() == info_panel::kPageWidth + info_panel::kStripExtra);
    CHECK(f.panel->body().children().size() == 4);
    CHECK(strip.height() == info_panel::kStripHeight);
    CHECK(strip.y0 == f.panel->disc().y0);
    // A new page replaces the old one; an empty one has no strip.
    const InfoPage info_page;
    f.panel->show_page(&info_page);
    CHECK(f.panel->body().children().empty());
    f.desktop.update({ });
    CHECK(f.panel->body().rect().width() == 0);
}

TEST_CASE("the title sits in the band above the lines, and the values clear the widest label")
{
    Fixture f;
    f.panel->show(three(), 0);
    InfoPage page;
    page.title = u"Title";
    page.lines = { { u"one", u"1", false, "one" }, { u"two", u"2", false, "two" } };
    f.panel->show_page(&page);
    FontSet fonts;
    fonts.set(FontRole::Small, test_font());
    f.desktop.update({ }, { .fonts = &fonts });
    f.desktop.update({ }, { .fonts = &fonts });
    const Rect body = f.panel->body().rect();
    const Rect title = f.panel->find("title")->rect();
    CHECK(title.y0 == f.panel->strip().y0);
    CHECK(title.y1 <= body.y0);
    CHECK(f.panel->body().find("one_value")->rect().x0 == body.x0 + info_panel::kValueColumn);

    // 20 letters, 200 wide: past the usual column, so the values move right of it.
    page.lines[1].label = u"abcdefghijabcdefghij";
    f.panel->show_page(&page);
    f.desktop.update({ }, { .fonts = &fonts });
    f.desktop.update({ }, { .fonts = &fonts });
    const f32 column = 200 + 2 * info_panel::kPairGap;
    CHECK(f.panel->body().find("one_value")->rect().x0 == body.x0 + column);
    CHECK(f.panel->body().find("two_label")->rect().width() == column);

    // A control moves clear of its own label, keeping its size; a tick box comes before its label instead.
    InfoControl number;
    number.name = "number";
    number.kind = InfoControlKind::Number;
    number.label = u"abcdefghijabcdefghijabc";
    InfoControl tick = number;
    tick.name = "tick";
    tick.kind = InfoControlKind::Tick;
    page.controls = { number, tick };
    f.panel->show_page(&page);
    f.desktop.update({ }, { .fonts = &fonts });
    f.desktop.update({ }, { .fonts = &fonts });
    const Rect spinner = f.panel->body().find("number")->rect();
    CHECK(spinner.x0 == body.x0 + 230 + 2 * info_panel::kPairGap);
    CHECK(spinner.width() == info_panel::kNumberWidth);
    CHECK(f.panel->body().find("tick")->rect().x0 == body.x0);
    CHECK(f.panel->body().find("tick_label")->rect().x0 == body.x0 + info_panel::kTickSize + info_panel::kPairGap);
}

TEST_CASE("controls share a row when beside, and a page of halves stacks its right half on its own")
{
    Fixture f;
    f.panel->show(three(), 0);
    FontSet fonts;
    fonts.set(FontRole::Small, test_font());
    InfoPage page;
    page.width = 400;
    const auto control = [](std::string name, InfoControlKind kind, std::u16string label, i32 column, bool beside) {
        InfoControl c;
        c.name = std::move(name);
        c.kind = kind;
        c.label = std::move(label);
        c.column = column;
        c.beside = beside;
        return c;
    };
    // Left: a list without a label, then a tick with a number after it on its row. Right: words, then a number.
    page.controls = {
        control("mode", InfoControlKind::Choice, u"", 0, false), control("wait", InfoControlKind::Tick, u"abcde", 0, false), control("seconds", InfoControlKind::Number, u"", 0, true), control("note", InfoControlKind::Words, u"abc", 1, false), control("speed", InfoControlKind::Number, u"abcdefgh", 1, false),
    };
    f.panel->show_page(&page);
    f.desktop.update({ }, { .fonts = &fonts });
    f.desktop.update({ }, { .fonts = &fonts });
    const Widget& body = f.panel->body();
    const auto at = [&](std::string_view name) {
        const Rect r = body.find(name)->rect();
        return Rect { r.x0 - body.rect().x0, r.y0 - body.rect().y0, r.x1 - body.rect().x0, r.y1 - body.rect().y0 };
    };
    CHECK(body.rect().width() == 400);
    CHECK(at("mode").x0 == 0);
    const f32 end = 400 - info_panel::kRingReach;
    const f32 half = end / 2 - info_panel::kPairGap;
    CHECK(at("mode").x1 == doctest::Approx(std::min(info_panel::kChoiceWidth, half)));
    // The tick's row: the box, its label (50 wide and a gap either side) and the number after them.
    CHECK(at("wait").x0 == 0);
    CHECK(at("wait").y0 > at("mode").y0);
    CHECK(at("seconds").x0 == info_panel::kTickSize + info_panel::kPairGap + 50 + 2 * info_panel::kPairGap);
    CHECK(at("seconds").y0 < at("wait").y1);
    // The right half starts back at the top.
    const f32 right = end / 2 + info_panel::kPairGap;
    CHECK(at("note_label").x0 == right);
    CHECK(at("note_label").y0 == at("mode").y0);
    CHECK(at("speed").x0 == right + 80 + 2 * info_panel::kPairGap);
}

TEST_CASE("a row of picture buttons wider than the page widens the page and its strip, clear of the ring's tabs")
{
    Fixture f;
    f.panel->show(three(), 0);
    InfoPage page;
    page.title = u"Title";
    // Fourteen round buttons in one row: more than the usual page holds.
    for (i32 i = 0; i < 14; ++i)
        page.controls.push_back({ .name = std::format("button{}", i), .kind = InfoControlKind::Button, .icon = "icon", .beside = i > 0 });
    f.panel->show_page(&page);
    f.desktop.update({ });
    const Rect strip = f.panel->strip();
    const Rect body = f.panel->body().rect();
    const f32 paper_end = body.x1 - info_panel::kRingReach;
    CHECK(body.width() > info_panel::kPageWidth);
    for (i32 i = 0; i < 14; ++i)
    {
        const Rect b = f.panel->body().find(std::format("button{}", i))->rect();
        CHECK(b.x0 >= strip.x0);
        CHECK(b.x1 <= paper_end);
        CHECK(b.x1 <= strip.x1);
    }
}

TEST_CASE("an action tab is reported when pressed but never opens, and the panel may open with no tab open")
{
    Fixture f;
    std::vector<InfoTab> tabs = three();
    tabs[0].action = true;
    f.panel->show(std::move(tabs), 3);
    f.desktop.update({ });
    CHECK_FALSE(f.panel->tab(1).on);
    const Rect r = f.panel->tab(0).rect();
    const Point p { (r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2 };
    f.desktop.update({ p, true });
    f.desktop.update({ p, false });
    CHECK(f.panel->take_action() == 0u);
    CHECK_FALSE(f.panel->take_action());
    CHECK_FALSE(f.panel->take_picked());
    CHECK_FALSE(f.panel->tab(0).on);
}

TEST_CASE("a tab with choices fans them out round itself and tells the one picked")
{
    Fixture f;
    std::vector<InfoTab> tabs = three();
    tabs[1].choices = { { "Go", u"go", true }, { "Stop", u"stop", false } };
    f.panel->show(std::move(tabs), 0);
    f.desktop.update({ });
    CHECK_FALSE(f.panel->choosing());
    f.click(Fixture::middle(f.panel->tab(1).rect()));
    REQUIRE(f.panel->choosing() == 1u);
    // It is not opened as a page.
    CHECK_FALSE(f.panel->take_picked());
    CHECK(f.panel->picked() == 0);
    CHECK_FALSE(f.panel->choice(1).enabled);
    const Rect go = f.panel->choice(0).rect();
    CHECK(go.width() == info_panel::kChoiceSize);
    f.click(Fixture::middle(go));
    const auto made = f.panel->take_choice();
    REQUIRE(made);
    CHECK(made->tab == 1);
    CHECK(made->choice == 0);
    CHECK_FALSE(f.panel->choosing());
}

TEST_CASE("choices spread evenly either side of the line out through their tab")
{
    const Point one = info_choice_offset(0, 0, 1);
    CHECK(one.x > 0);
    CHECK(one.y < 0);
    const Point left = info_choice_offset(0, 0, 3);
    const Point middle = info_choice_offset(0, 1, 3);
    const Point right = info_choice_offset(0, 2, 3);
    CHECK(middle.x == one.x);
    CHECK(middle.y == one.y);
    CHECK(std::hypot(left.x - one.x, left.y - one.y) == doctest::Approx(std::hypot(right.x - one.x, right.y - one.y)).epsilon(0.02)); // Whole units
}

TEST_CASE("a page's sections are buttons that ask for another section")
{
    Fixture f;
    f.panel->show(three(), 0);
    InfoPage page;
    page.sections = { u"First", u"Second part" };
    page.section = 1;
    f.panel->show_page(&page);
    f.desktop.update({ });
    auto second = f.panel->body().find("section1");
    auto first = f.panel->body().find("section0");
    REQUIRE(first);
    REQUIRE(second);
    CHECK(second->rect().width() > first->rect().width());
    f.click(Fixture::middle(first->rect()));
    CHECK(f.panel->take_section() == 0u);

    // A single section needs no buttons.
    page.sections = { u"Only" };
    f.panel->show_page(&page);
    CHECK(!f.panel->body().find("section0"));
}

TEST_CASE("a page may pick its sections from a list instead")
{
    Fixture f;
    f.panel->show(three(), 0);
    InfoPage page;
    page.sections = { u"First", u"Second" };
    page.section = 1;
    page.section_list = true;
    f.panel->show_page(&page);
    f.desktop.update({ });
    CHECK(!f.panel->body().find("section0"));
    auto list = f.panel->body().find_as<Dropdown>("sections");
    REQUIRE(list);
    CHECK(list->selected() == 1u);
    f.desktop.set_keyboard_focus(&*list);
    KeyboardState keys;
    keys.presses = { { Key::Up } };
    f.desktop.update({ }, &keys);
    f.desktop.update({ });
    CHECK(f.panel->take_section() == 0u);
}

TEST_CASE("a page's graph is plotted with each series named under it")
{
    Fixture f;
    f.panel->show(three(), 0);
    InfoPage page;
    page.graph = { { u"Up", { 0, 1, 2 } }, { u"Down", { 2, 1, 0 } } };
    f.panel->show_page(&page);
    CHECK(f.panel->body().find("graph"));
    CHECK(f.panel->body().find("series1"));
}

TEST_CASE("a graph's times stand over the plot, as the game's ride graphs have them")
{
    Fixture f;
    f.panel->show(three(), 0);
    InfoPage page;
    page.graph = { { u"Speed", { 0, 1, 2, 3 } } };
    page.graph_axis = { u"0", u"1", u"2" };
    page.graph_ticks = { { 3, u"0:00" }, { 1, { } } };
    f.panel->show_page(&page);
    f.desktop.update({ });
    const auto plot = f.panel->body().find("graph");
    const auto time = f.panel->body().find("mark0");
    REQUIRE(plot);
    REQUIRE(time);
    CHECK(time->rect().y1 <= plot->rect().y0);
    CHECK(!f.panel->body().find("mark1")); // An unnamed mark has no words
}

TEST_CASE("a page of only controls sits on paper too, in dark text")
{
    Fixture f;
    f.panel->show(three(), 0);
    InfoPage page;
    InfoControl words;
    words.name = "status";
    words.kind = InfoControlKind::Words;
    words.label = u"Open";
    page.controls.push_back(words);
    f.panel->show_page(&page);
    f.desktop.update({ });
    CHECK(static_cast<Label&>(*f.panel->body().find("status_label")).style.colour == builtin_palette().text);
}

TEST_CASE("the round view sits in the middle of the disc")
{
    Fixture f;
    f.panel->show(three(), 0);
    f.desktop.update({ });
    const Rect d = f.panel->disc();
    const Rect v = f.panel->view();
    CHECK(v.width() == info_panel::kView);
    CHECK(v.height() == info_panel::kView);
    CHECK(v.x0 + v.x1 == doctest::Approx(d.x0 + d.x1));
    CHECK(v.y0 + v.y1 == doctest::Approx(d.y0 + d.y1));
}

TEST_CASE("a paint tab opens colours above itself for the pot pressed, and tells the colour picked")
{
    Fixture f;
    std::vector<InfoTab> tabs = three();
    tabs[1].paints = { 4, 9 };
    f.panel->show(std::move(tabs), 0);
    f.desktop.update({ });
    CHECK_FALSE(f.panel->tab(1).toggle);
    CHECK_FALSE(f.panel->painting());

    f.click(Fixture::middle(f.panel->tab(1).rect()));
    REQUIRE(f.panel->painting() == 1);
    REQUIRE(f.panel->palette());
    ColourPalette& palette = *rct3::core::as_pointer(f.panel->palette());
    CHECK(palette.count() == game_skins::info_panel_style(&builtin_palette()).palette_count);
    CHECK(palette.rect().y1 < f.panel->tab(1).rect().y0);
    CHECK(palette.rect().x1 <= 1000);
    const usize pot = palette.current() == 4 ? 0 : 1;
    CHECK(palette.current() == (pot == 0 ? 4U : 9U));

    f.click(Fixture::middle(palette.swatch(21).rect()));
    const auto paint = f.panel->take_paint();
    REQUIRE(paint);
    CHECK(paint->tab == 1);
    CHECK(paint->pot == pot);
    CHECK(paint->colour == 21);
    CHECK_FALSE(f.panel->take_paint());
    // Picking puts the colours away.
    CHECK_FALSE(f.panel->painting());
    CHECK(!f.panel->palette());
}

TEST_CASE("the colours go away when their tab is pressed again, another tab is, or the owner asks")
{
    Fixture f;
    std::vector<InfoTab> tabs = three();
    tabs[1].paints = { 4 };
    f.panel->show(std::move(tabs), 0);
    f.desktop.update({ });
    const Point paint = Fixture::middle(f.panel->tab(1).rect());
    f.click(paint);
    CHECK(f.panel->painting());
    f.click(paint);
    CHECK_FALSE(f.panel->painting());
    f.click(paint);
    f.click(Fixture::middle(f.panel->tab(2).rect()));
    CHECK_FALSE(f.panel->painting());
    f.click(paint);
    f.panel->close_palette();
    CHECK_FALSE(f.panel->painting());
    CHECK_FALSE(f.panel->take_paint());
}

TEST_CASE("the frame is drawn either from the skins or as shapes in code")
{
    Fixture f;
    f.panel->show(three(), 0);
    f.panel->set_body_size(info_panel::kPageWidth, 40);
    f.desktop.update({ });
    const SkinLibrary skins;
    const FontSet fonts;

    SUBCASE("in code, only shapes, all within the strip and the disc and their shadows")
    {
        InfoPanelStyle style = game_skins::info_panel_style(&builtin_palette());
        style.look = PanelLook::Coded;
        InfoPanel& coded = f.desktop.root().add<InfoPanel>("coded", style);
        coded.show(three(), 0);
        coded.set_body_size(info_panel::kPageWidth, 40);
        f.desktop.update({ });
        DrawList list;
        DrawContext context { list, skins, fonts };
        coded.draw(context);
        CHECK(list.vertices().empty());
        REQUIRE_FALSE(list.shape_vertices().empty());
        const Rect s = coded.strip();
        const Rect d = coded.disc();
        // One pixel of smoothing past the shadows.
        const f32 reach = info_panel::kShadowOffset + 1;
        for (const ShapeVertex& v : list.shape_vertices())
        {
            CHECK(v.x >= s.x0 - 1);
            CHECK(v.x <= d.x1 + reach);
            CHECK(v.y >= std::min(s.y0, d.y0) - 1);
            CHECK(v.y <= std::max(s.y1, d.y1) + reach);
        }
    }
    SUBCASE("from the skins, no shapes")
    {
        InfoPanelStyle style = game_skins::info_panel_style(&builtin_palette());
        style.look = PanelLook::Texture;
        InfoPanel& textured = f.desktop.root().add<InfoPanel>("textured", style);
        textured.show(three(), 0);
        f.desktop.update({ });
        DrawList list;
        DrawContext context { list, skins, fonts };
        textured.draw(context);
        CHECK(list.shape_vertices().empty());
    }
}

TEST_CASE("a page's controls tell the changes made to them by their ids")
{
    Fixture f;
    f.panel->show(three(), 0);
    InfoPage page;
    InfoControl tick;
    tick.id = 5;
    tick.kind = InfoControlKind::Tick;
    tick.label = u"Wait";
    InfoControl pots;
    pots.id = 7;
    pots.kind = InfoControlKind::Paint;
    pots.paints = { 3, 4 };
    page.controls = { tick, pots };
    f.panel->show_page(&page);
    f.desktop.update({ });
    REQUIRE(f.panel->control(5));
    CHECK(!f.panel->control(6));

    f.click(Fixture::middle(f.panel->control(5)->rect()));
    auto change = f.panel->take_change();
    REQUIRE(change);
    CHECK(change->id == 5);
    CHECK(change->value == 1);
    CHECK_FALSE(f.panel->take_change());

    f.click(Fixture::middle(f.panel->control(7)->rect()));
    REQUIRE(f.panel->palette());
    CHECK(f.panel->palette()->rect().y1 < f.panel->control(7)->rect().y0);
    f.click(Fixture::middle(f.panel->palette()->swatch(21).rect()));
    change = f.panel->take_change();
    REQUIRE(change);
    CHECK(change->id == 7);
    CHECK(change->value == 21);
    CHECK(!f.panel->palette());
}

TEST_CASE("an info widget is named by its string key and part, or by its place without one")
{
    CHECK(keyed_name("Park_Name", "value", 3) == "Park_Name_value");
    CHECK(keyed_name("Park_Name", "", 3) == "Park_Name");
    CHECK(keyed_name("", "value", 3) == "value3");
}

TEST_CASE("turned the other way, the panel stands in the bottom-left corner with its tabs mirrored")
{
    Desktop desktop;
    InfoPanelStyle style = game_skins::info_panel_style(&builtin_palette());
    style.left = true;
    style.raise = 50;
    auto& panel = desktop.root().add<InfoPanel>("placing", style);
    desktop.layout({ 0, 0, 1000, 700 });
    panel.show(three(), 3);
    desktop.update({ });
    const Rect d = panel.disc();
    CHECK(d.x0 == doctest::Approx(info_panel::kDiscMargin));
    CHECK(d.y1 == doctest::Approx(700 - info_panel::kDiscMargin - 50));
    const Rect tab = desktop.root().find("placing/A")->rect();
    CHECK((tab.x0 + tab.x1) / 2 - (d.x0 + d.x1) / 2 == doctest::Approx(-info_tab_offset(0).x));
    // With no page there is no strip to take the pointer.
    CHECK_FALSE(panel.covers({ d.x1 + 40, (d.y0 + d.y1) / 2 }));
}

TEST_CASE("a new look moves the panel to its corner and keeps what it shows")
{
    Fixture f;
    f.panel->show(three(), 1);
    f.desktop.update({ });
    InfoPanelStyle style = game_skins::info_panel_style(&builtin_palette());
    style.left = true;
    f.panel->restyle(style);
    f.desktop.update({ });
    CHECK(f.panel->showing());
    CHECK(f.panel->disc().x0 == doctest::Approx(info_panel::kDiscMargin));
    CHECK(f.desktop.root().find("info/close")->rect().x0 < 500);
}

TEST_CASE("a page taller than the strip scrolls with the wheel, and its bar shows")
{
    Fixture f;
    f.panel->show(three(), 0);
    InfoPage page;
    for (i32 i = 0; i < 20; ++i)
        page.lines.push_back({ .label = u"line", .value = u"1", .name = std::format("row{}", i) });
    f.panel->show_page(&page);
    f.desktop.update({ });
    const auto bar = f.desktop.root().find_as<ScrollBar>("info/scroll");
    REQUIRE(bar);
    CHECK(static_cast<const Widget&>(*bar).visible);
    const auto first = f.desktop.root().find("info/body/row0_label");
    REQUIRE(first);
    const f32 top = first->rect().y0;
    PointerState s;
    s.position = Fixture::middle(f.desktop.root().find("info/body")->rect());
    f.desktop.update(s);
    s.wheel = { 0, -2 };
    f.desktop.update(s);
    s.wheel = { };
    f.desktop.update(s);
    CHECK(first->rect().y0 == doctest::Approx(top - 2 * info_panel::kScrollStep));
    // Shown again as the park runs, it stays scrolled.
    f.panel->show(three(), 0);
    f.panel->show_page(&page);
    f.desktop.update(s);
    CHECK(f.desktop.root().find("info/body/row0_label")->rect().y0 == doctest::Approx(top - 2 * info_panel::kScrollStep));
}

TEST_CASE("the layout file puts each round panel's disc in its corner on a 1280 by 720 screen")
{
    struct Want
    {
        std::string_view part;
        Rect disc;
    };
    for (const Want& want : { Want { kInfoPanelPart, { 1134, 574, 1262, 702 } }, Want { kPlacingPanelPart, { 18, 574, 146, 702 } }, Want { kDesignPlacingPanelPart, { 18, 574, 146, 702 } } })
    {
        CAPTURE(want.part);
        InfoPanelStyle style = game_skins::info_panel_style(&builtin_palette());
        REQUIRE(read_info_panel(&rct3::ui::builtin_layout(), want.part, &style));
        Desktop desktop;
        auto& panel = desktop.root().add<InfoPanel>("panel", style);
        desktop.layout({ 0, 0, 1280, 720 });
        panel.show(three(), 1);
        desktop.update({ });
        const Rect disc = panel.disc();
        CHECK(disc.x0 == want.disc.x0);
        CHECK(disc.y0 == want.disc.y0);
        CHECK(disc.x1 == want.disc.x1);
        CHECK(disc.y1 == want.disc.y1);
    }
}

TEST_CASE("a round panel part takes a bottom corner and an offset, and nothing it does not know")
{
    InfoPanelStyle style;
    const auto moved = rct3::ui::parse_layout(R"({ "park.info_panel": { "kind": "round_panel", "place": { "anchor": "bottom_left", "offset": [30, 40] } } })", rct3::ui::builtin_layout());
    REQUIRE(moved);
    REQUIRE(read_info_panel(&*moved, kInfoPanelPart, &style));
    CHECK(style.left);
    CHECK(style.margin.x == 30);
    CHECK(style.margin.y == 40);

    const auto top = rct3::ui::parse_layout(R"({ "park.info_panel": { "kind": "round_panel", "place": { "anchor": "top" } } })", rct3::ui::builtin_layout());
    REQUIRE(top);
    CHECK(read_info_panel(&*top, kInfoPanelPart, &style).error() == "park.info_panel: a round_panel's anchor is bottom_left or bottom_right");
    const auto extra = rct3::ui::parse_layout(R"({ "park.info_panel": { "kind": "round_panel", "place": { "anchor": "bottom_right" }, "tabs": 3 } })", rct3::ui::builtin_layout());
    REQUIRE(extra);
    CHECK(read_info_panel(&*extra, kInfoPanelPart, &style).error() == "park.info_panel: a round_panel has no setting named tabs, or it is not text");
    const auto stack = rct3::ui::parse_layout(R"({ "park.info_panel": { "kind": "stack" } })", rct3::ui::builtin_layout());
    REQUIRE(stack);
    CHECK(read_info_panel(&*stack, kInfoPanelPart, &style).error() == "park.info_panel: its kind is round_panel, with a place");
    // Settings of the wrong type are turned away, not thrown.
    const auto number_kind = rct3::ui::parse_layout(R"({ "park.info_panel": { "kind": 3, "place": { "anchor": "bottom_left" } } })", rct3::ui::builtin_layout());
    REQUIRE(number_kind);
    CHECK(read_info_panel(&*number_kind, kInfoPanelPart, &style).error() == "park.info_panel: its kind is round_panel, with a place");
    const auto number_anchor = rct3::ui::parse_layout(R"({ "park.info_panel": { "kind": "round_panel", "place": { "anchor": 1 } } })", rct3::ui::builtin_layout());
    REQUIRE(number_anchor);
    CHECK(read_info_panel(&*number_anchor, kInfoPanelPart, &style).error() == "park.info_panel: a round_panel's anchor is bottom_left or bottom_right");
}
