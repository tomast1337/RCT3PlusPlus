// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/build/picker.hpp"

#include "core/types.hpp"
#include "ui/desktop.hpp"
#include "ui/game_style.hpp"

#include <algorithm>
#include <doctest/doctest.h>
#include <format>
#include <vector>

using namespace rct3::ui;
namespace units = rct3::units;
using namespace rct3::ui::widgets;
using namespace rct3::ui::screens;
using namespace rct3::ui::screens::build;

namespace
{
    struct Fixture
    {
        StringTable strings;
        Desktop desktop;
        BuildPicker* picker = nullptr;

        explicit Fixture(std::vector<PickerRow> rows, std::vector<PickerTheme> themes = { })
        {
            picker = &desktop.root().add<BuildPicker>("list", game_skins::build_picker_style(&builtin_palette()), *build_picker_window(&rct3::ui::builtin_layout(), &builtin_palette()), &strings, u"Things", "ThingsIcon", std::move(rows), std::move(themes));
            picker->placement = top_left(10, 10, 380, 400);
            step();
        }

        void step()
        {
            desktop.layout({ 0, 0, 800, 600 });
            desktop.update({ });
            desktop.layout({ 0, 0, 800, 600 });
        }

        void press(const Widget* w)
        {
            const Rect r = w->rect();
            const Point p { (r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2 };
            desktop.update({ p, true });
            desktop.update({ p, false });
            step();
        }
    };

    PickerRow row(std::u16string name, usize item, std::vector<PickerRow> children = { })
    {
        PickerRow r;
        r.name = std::move(name);
        r.item = item;
        r.children = std::move(children);
        return r;
    }
} // namespace

TEST_CASE("picking a row marks it and gives its item once")
{
    Fixture f({ row(u"One", 7), row(u"Two", 9) });
    REQUIRE(f.picker->rows().size() == 2);
    const BuildPickerRow& two = *f.picker->rows()[1];
    CHECK(two.rect().x0 == f.picker->rows()[0]->rect().x0 + build_picker::kTile);
    f.press(&two);
    CHECK(f.picker->take_picked() == 9u);
    CHECK_FALSE(f.picker->take_picked().has_value());
    CHECK(two.picked);
    CHECK_FALSE(f.picker->rows()[0]->picked);
    CHECK(two.tooltip == u"Two");
}

TEST_CASE("a row is named by its key and picking it again gives its item again")
{
    PickerRow one = row(u"One", 7);
    one.key = "Bench";
    Fixture f({ one });
    const auto bench = f.picker->find("content/list/view/content/Bench");
    REQUIRE(bench.has_value());
    f.press(&*bench);
    CHECK(f.picker->take_picked() == 7u);
    f.press(&*bench);
    CHECK(f.picker->take_picked() == 7u);
}

TEST_CASE("an item's help tells its name, size and price, a line each")
{
    PickerRow r = row(u"Carousel", 1);
    r.size = u"3 x 3";
    r.price = u"$500";
    Fixture f({ r, row(u"Free", 2) });
    CHECK(f.picker->rows()[0]->tooltip == u"Carousel\n3 x 3\n$500");
    CHECK(f.picker->rows()[1]->tooltip == u"Free");
}

TEST_CASE("a heading opens to show its rows and is not picked")
{
    Fixture f({ row(u"Set", 1, { row(u"Piece", 2) }), row(u"After", 3) });
    REQUIRE(f.picker->rows().size() == 3);
    BuildPickerRow& heading = *f.picker->rows()[0];
    BuildPickerRow& piece = *f.picker->rows()[1];
    BuildPickerRow& after = *f.picker->rows()[2];
    CHECK_FALSE(piece.visible);
    CHECK(after.rect().x0 == heading.rect().x0 + build_picker::kTile);
    f.press(&heading);
    CHECK_FALSE(f.picker->take_picked().has_value());
    CHECK(heading.open);
    CHECK(piece.visible);
    CHECK(piece.rect().x0 == heading.rect().x0 + build_picker::kTile);
    CHECK(after.rect().x0 == heading.rect().x0 + 2 * build_picker::kTile);
}

TEST_CASE("showing an item marks it and opens its heading without picking it")
{
    Fixture f({ row(u"Set", 1, { row(u"Piece", 2) }), row(u"After", 3) });
    f.picker->show_item(2);
    f.step();
    CHECK(f.picker->rows()[0]->open);
    CHECK(f.picker->rows()[1]->visible);
    CHECK(f.picker->rows()[1]->picked);
    CHECK_FALSE(f.picker->rows()[0]->picked); // The heading has the same item number as its first row
    CHECK_FALSE(f.picker->take_picked().has_value());
}

TEST_CASE("the row under the pointer gives its item, a heading none")
{
    Fixture f({ row(u"Set", 1, { row(u"Piece", 2) }), row(u"After", 3) });
    const auto point_at = [&](const Widget* w) {
        const Rect r = w->rect();
        f.desktop.update({ { (r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2 }, false });
    };
    CHECK_FALSE(f.picker->hovered_item().has_value());
    point_at(f.picker->rows()[2]);
    CHECK(f.picker->hovered_item() == 3u);
    point_at(f.picker->rows()[0]);
    CHECK_FALSE(f.picker->hovered_item().has_value());
    f.desktop.update({ { 790, 590 }, false });
    CHECK_FALSE(f.picker->hovered_item().has_value());
}

TEST_CASE("showing an item far down the list rolls the list to its row")
{
    std::vector<PickerRow> rows;
    for (usize i = 0; i < 60; ++i)
        rows.push_back(row(std::u16string(1, static_cast<char16_t>(u'A' + i)), i));
    Fixture f(std::move(rows));
    const BuildPickerRow& last = **std::ranges::find_if(f.picker->rows(), [](const BuildPickerRow* r) { return r->row().item == 59; });
    const Rect window = f.picker->rect();
    REQUIRE(last.rect().y0 > window.y1); // Out of sight below
    f.picker->show_item(59);
    for (usize i = 0; i < 3; ++i)
        f.step();
    CHECK(last.picked);
    CHECK(last.rect().y0 >= window.y0);
    CHECK(last.rect().y1 <= window.y1);
}

TEST_CASE("a locked row is not picked")
{
    PickerRow locked = row(u"Later", 4);
    locked.locked = true;
    Fixture f({ locked });
    f.press(f.picker->rows()[0]);
    CHECK_FALSE(f.picker->take_picked().has_value());
    CHECK_FALSE(f.picker->rows()[0]->picked);
}

TEST_CASE("the items fill as many columns as the panel is wide")
{
    std::vector<PickerRow> rows;
    for (usize i = 0; i < 9; ++i)
        rows.push_back(row(u"Item", i));
    Fixture f(std::move(rows));
    f.step();
    const auto& tiles = f.picker->rows();
    const auto columns = static_cast<usize>(tiles[0]->parent()->rect().width() / build_picker::kTile);
    REQUIRE(columns >= 2);
    CHECK(tiles[columns - 1]->rect().y0 == tiles[0]->rect().y0);
    CHECK(tiles[columns]->rect().x0 == tiles[0]->rect().x0);
    CHECK(tiles[columns]->rect().y0 == tiles[0]->rect().y0 + build_picker::kTile);
}

TEST_CASE("items dearer than the cash are marked; none when money never runs out")
{
    PickerRow cheap = row(u"Cheap", 1);
    cheap.cost = units::Money { 500 };
    PickerRow dear = row(u"Dear", 2);
    dear.cost = units::Money { 5000 };
    Fixture f({ cheap, dear });
    CHECK_FALSE(f.picker->rows()[1]->dear);
    f.picker->cash = units::Money { 1000 };
    f.step();
    CHECK_FALSE(f.picker->rows()[0]->dear);
    CHECK(f.picker->rows()[1]->dear);
}

TEST_CASE("the search box keeps the items whose names hold it, and their headings open")
{
    Fixture f({ row(u"Carousel", 1), row(u"Café set", 2, { row(u"Café sign", 3), row(u"Bench", 4) }), row(u"Ferris wheel", 5) });
    const auto& rows = f.picker->rows();
    f.picker->search_box().text = u"CAFE";
    f.step();
    CHECK_FALSE(rows[0]->visible);
    CHECK(rows[1]->visible);
    CHECK(rows[2]->visible);
    CHECK_FALSE(rows[3]->visible);
    CHECK_FALSE(rows[4]->visible);
    f.picker->search_box().text = u"wheel";
    f.step();
    CHECK_FALSE(rows[1]->visible);
    CHECK(rows[4]->visible);
    CHECK(rows[4]->rect().y0 == f.picker->rows()[4]->parent()->rect().y0);
    const KeyboardState keyboard_state { .presses = { KeyPress { .key = Key::Escape } } };
    f.desktop.update({ }, &keyboard_state);
    f.step();
    CHECK(f.picker->search_box().text.empty());
    CHECK(rows[0]->visible);
    f.desktop.update({ }, &keyboard_state);
    f.step();
    CHECK(!f.desktop.root().find("list"));
}

TEST_CASE("theme filters show while on and hide their theme's items while off")
{
    PickerRow moon = row(u"Moon rocket", 1);
    moon.style = "Moon";
    PickerRow sea = row(u"Sea shell", 2);
    sea.style = "Sea";
    // A theme none of the items belong to still gets its filter, in the order given.
    Fixture f({ moon, sea, row(u"Plain", 3) }, { { "Moon", u"Lunar" }, { "Sea", u"Ocean" }, { "Dust", u"Desert" } });
    REQUIRE(f.picker->filters().size() == 3);
    CHECK(f.picker->filters()[2]->name() == "Dust");
    Button& moon_filter = *f.picker->filters()[0];
    CHECK(moon_filter.name() == "Moon");
    CHECK(moon_filter.on);
    CHECK(moon_filter.tooltip.starts_with(u"Lunar\n"));
    f.press(&moon_filter);
    CHECK_FALSE(moon_filter.on);
    CHECK(f.picker->styles_off.contains("Moon"));
    CHECK_FALSE(f.picker->rows()[0]->visible);
    CHECK(f.picker->rows()[1]->visible);
    CHECK(f.picker->rows()[2]->visible); // No theme: always shown
}

TEST_CASE("a pack filter that is on keeps only that pack's items")
{
    PickerRow wild = row(u"Lion", 1);
    wild.addon = 2;
    Fixture f({ wild, row(u"Bench", 2) }, { { "Moon", u"Lunar" } });
    REQUIRE(f.picker->filters().size() == 1); // One theme or none: no theme filters
    Button& pack = *f.picker->filters()[0];
    CHECK(pack.name() == "pack1");
    CHECK_FALSE(pack.on);
    CHECK(f.picker->rows()[1]->visible);
    f.press(&pack);
    CHECK(f.picker->packs_only.contains(2u));
    CHECK(f.picker->rows()[0]->visible);
    CHECK_FALSE(f.picker->rows()[1]->visible);
}

TEST_CASE("filters set by the owner before the first update hold")
{
    PickerRow moon = row(u"Moon rocket", 1);
    moon.style = "Moon";
    PickerRow sea = row(u"Sea shell", 2);
    sea.style = "Sea";
    StringTable strings;
    Desktop desktop;
    auto& picker = desktop.root().add<BuildPicker>("list", game_skins::build_picker_style(&builtin_palette()), *build_picker_window(&rct3::ui::builtin_layout(), &builtin_palette()), &strings, u"Things", "ThingsIcon", std::vector { moon, sea }, std::vector<PickerTheme> { { "Moon", u"Lunar" }, { "Sea", u"Ocean" } });
    picker.styles_off = { "Sea" };
    desktop.layout({ 0, 0, 800, 600 });
    desktop.update({ });
    desktop.layout({ 0, 0, 800, 600 });
    CHECK(picker.rows()[0]->visible);
    CHECK_FALSE(picker.rows()[1]->visible);
    CHECK_FALSE(picker.filters()[1]->on);
}

TEST_CASE("object filters come first and hide their kind's items while off")
{
    PickerRow steel = row(u"Steel", 1);
    steel.kind = "Coaster_Steel";
    PickerRow wood = row(u"Wood", 2);
    wood.kind = "Coaster_Wooden";
    PickerRow moon = row(u"Moon", 3);
    moon.style = "Moon";
    PickerRow sea = row(u"Sea", 4);
    sea.style = "Sea";
    Fixture f({ steel, wood, moon, sea }, { { "Moon", u"Lunar" }, { "Sea", u"Ocean" } });
    REQUIRE(f.picker->filters().size() == 4);
    Button& steel_filter = *f.picker->filters()[0];
    CHECK(steel_filter.name() == "Coaster_Steel");
    CHECK(f.picker->filters()[2]->name() == "Moon");
    CHECK(f.picker->filters()[2]->placement.offsets.x0 == 2 * build_picker::kFilter + build_picker::kGroupGap);
    f.press(&steel_filter);
    CHECK_FALSE(steel_filter.on);
    CHECK(steel_filter.icon == "ObjectFilter_Grey_Coaster_Steel");
    CHECK_FALSE(f.picker->rows()[0]->visible);
    CHECK(f.picker->rows()[1]->visible);
    CHECK(f.picker->rows()[2]->visible); // No kind: always shown
}

TEST_CASE("theme filters too many for the window's width wrap onto more rows, the grid below them")
{
    std::vector<PickerRow> rows;
    std::vector<PickerTheme> themes;
    for (usize i = 0; i < 20; ++i)
    {
        PickerTheme t { std::format("Theme{}", i), u"Theme" };
        PickerRow r = row(u"Thing", i);
        r.style = t.name;
        rows.push_back(std::move(r));
        themes.push_back(std::move(t));
    }
    Fixture f(std::move(rows), std::move(themes));
    const Rect body = f.picker->content().rect();
    f32 bottom = 0;
    for (const Button* b : f.picker->filters())
    {
        CHECK(b->rect().x1 <= body.x1);
        bottom = std::max(bottom, b->rect().y1);
    }
    CHECK(bottom > f.picker->filters()[0]->rect().y1); // More than one row
    CHECK(f.picker->rows()[0]->rect().y0 >= bottom);
    // Wider, they take fewer rows.
    f.picker->placement = top_left(10, 10, 760, 400);
    f.step();
    f.step();
    f32 wide_bottom = 0;
    for (const Button* b : f.picker->filters())
        wide_bottom = std::max(wide_bottom, b->rect().y1);
    CHECK(wide_bottom < bottom);
}

TEST_CASE("the layout file's picker puts the search box and the list where the window has them on a 1280 by 720 screen")
{
    StringTable strings;
    Desktop desktop;
    const auto picker_style = game_skins::build_picker_style(&builtin_palette());
    auto& picker = desktop.root().add<BuildPicker>("list", picker_style, *build_picker_window(&rct3::ui::builtin_layout(), &builtin_palette()), &strings, u"Things", "ThingsIcon", std::vector { row(u"Thing", 0) });
    desktop.layout({ 0, 0, 1280, 720 });
    desktop.update({ });
    desktop.layout({ 0, 0, 1280, 720 });

    CHECK(picker.rect() == Rect { 450, 160, 830, 560 });
    CHECK(picker.min_size.x == 59 + 3 * build_picker::kTile);
    CHECK(picker.min_size.y == 200);
    const Rect body = picker.content().rect();
    CHECK(body.width() == 359);
    CHECK(picker.search_box().rect() == Rect { body.x0 + 59, body.y0, body.x1, body.y0 + 20 });
    CHECK(picker.content().find("list")->rect() == Rect { body.x0, body.y0 + 24, body.x1, body.y1 });

    // Both follow the window's edges, and a note takes the list's foot.
    picker.placement = top_left(10, 10, 500, 300);
    picker.note = u"All shown";
    desktop.layout({ 0, 0, 1280, 720 });
    desktop.update({ });
    desktop.layout({ 0, 0, 1280, 720 });
    const Rect wide = picker.content().rect();
    CHECK(picker.search_box().rect() == Rect { wide.x0 + 59, wide.y0, wide.x1, wide.y0 + 20 });
    CHECK(picker.content().find("list")->rect() == Rect { wide.x0, wide.y0 + 24, wide.x1, wide.y1 - build_picker::kNote });
}

TEST_CASE("a picker part without its list is an error")
{
    const auto without = rct3::ui::parse_layout(R"({ "build.picker": { "kind": "group", "size": [300, 200], "children": [ { "kind": "text_input", "name": "search" } ] } })", rct3::ui::builtin_layout());
    REQUIRE(without);
    const auto held = build_picker_window(&*without, &builtin_palette());
    REQUIRE(!held);
    CHECK(held.error() == "build.picker needs a scroll named list, with a bar down");
}
