// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/layout.hpp"

#include "action_context.hpp"
#include "core/maybe.hpp"
#include "core/types.hpp"
#include "ui/desktop.hpp"
#include "ui/game_style.hpp"
#include "ui/screens/loading_screen.hpp"
#include "ui/screens/park_view/tool_row.hpp"
#include "ui/widgets/button.hpp"
#include "ui/widgets/edit_box.hpp"
#include "ui/widgets/label.hpp"
#include "ui/widgets/rows.hpp"
#include "ui/widgets/scroll_area.hpp"
#include "ui/widgets/stack.hpp"
#include "ui/widgets/tickbox.hpp"

#include <algorithm>
#include <array>
#include <doctest/doctest.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

using namespace rct3::ui;
using namespace rct3::ui::screens;
using namespace rct3::ui::screens::park_view;

namespace
{
    i32 runs = 0;
    std::string last_arg;

    // The park's actions by name, each counting its runs.
    ActionTable park_actions()
    {
        ActionTable table;
        for (const char* name : { "park.leave", "park.toggle_map", "park.toggle_paths" })
            table.add(name, [](ActionCall* call) {
                ++runs;
                last_arg = call->arg;
                ++call->context->runs;
            });
        return table;
    }

    rct3::config::Json json(std::string_view text)
    {
        return *rct3::config::parse_json_object(text);
    }

    std::string error_of(std::string_view node, const BuildContext* context = nullptr)
    {
        const BuildContext none;
        const rct3::config::Json parsed = json(node);
        const auto built = build_widget(&parsed, context ? context : &none, "part");
        return built ? std::string { } : built.error();
    }

    bool mentions(const std::string& error, std::string_view what)
    {
        return error.find(what) != std::string::npos;
    }
} // namespace

TEST_CASE("the built-in layout file builds, and its trees put everything where it was laid out in code")
{
    ActionTable actions = park_actions();
    const auto checked = check_layout(&builtin_layout(), &actions);
    CHECK_MESSAGE(checked, checked.error());

    SUBCASE("the tool row: in the middle of the bottom edge, half a button's gap before the leave button")
    {
        rct3::ui::StringTable strings;
        Desktop desktop;
        const BuildContext with { .actions = &actions };
        auto built = build_part(&builtin_layout(), kToolRowPart, &with);
        REQUIRE(built);
        auto& row = desktop.root().add<ToolRow>("tools", game_skins::tool_row_style(&builtin_palette()), std::move(*built), *read_tool_menus(&builtin_layout()), &strings);
        desktop.layout({ 0, 0, 1280, 720 });
        desktop.update({ });
        CHECK(row.button(ParkTool::Delete).rect() == Rect { 410, 672, 450, 712 });
        CHECK(row.button(ParkTool::Management).rect() == Rect { 650, 672, 690, 712 });
        CHECK(row.button(ParkTool::Leave).rect() == Rect { 710, 672, 750, 712 });
        CHECK(row.button(ParkTool::Map).rect() == Rect { 830, 672, 870, 712 });
        CHECK(row.button(ParkTool::Rides).icon == "Obj_Rides");
        CHECK(row.edge() == ToolRowEdge::Bottom);
    }
    SUBCASE("the loading screen: one column in the middle, its parts 14 apart")
    {
        auto view = loading_screen::build_view(&builtin_layout(), &builtin_palette());
        REQUIRE(view);
        REQUIRE(view->logo);
        REQUIRE(view->stages);
        view->logo->picture = loading_screen::Picture { 5, 512, 256 };
        const std::array<loading_screen::Stage, 4> stages { };
        const loading_screen::Content content { u"a", stages, u"a", u"a", 0.5f };
        const rct3::ui::font::FontSet fonts;
        DrawList list;
        loading_screen::draw(&list, { 0, 0, 1280, 720 }, &*view, &builtin_palette(), &fonts, &content);
        const Widget& column = *view->column;
        CHECK(view->logo->rect() == Rect { 420, 123, 860, 343 });
        CHECK(rct3::core::as_pointer(column.find("heading"))->rect() == Rect { 360, 357, 920, 391 });
        CHECK(rct3::core::as_pointer(column.find("heading/share"))->rect() == Rect { 640, 357, 920, 391 });
        CHECK(rct3::core::as_pointer(column.find("bar"))->rect() == Rect { 360, 405, 920, 421 });
        CHECK(view->stages->rect() == Rect { 360, 435, 920, 539 });
        CHECK(rct3::core::as_pointer(column.find("details"))->rect() == Rect { 360, 553, 920, 597 });
        CHECK(rct3::core::as_pointer(column.find("details/warning"))->rect() == Rect { 360, 575, 920, 597 });
    }
}

TEST_CASE("every part the code lists is in the built-in files, each once")
{
    const auto parts = layout_parts();
    CHECK(std::ranges::contains(parts, kToolRowPart));
    for (usize i = 0; i < parts.size(); ++i)
    {
        CAPTURE(parts[i]);
        CHECK(builtin_layout().parts.contains(std::string(parts[i])));
        CHECK(std::ranges::count(parts, parts[i]) == 1);
    }
}

TEST_CASE("a node starts from the template it uses, and its own settings win")
{
    const rct3::config::Json templates = json(R"({ "wide": { "kind": "spacer", "size": [80, 10], "name": "from_template" } })");
    const BuildContext with { .templates = &templates };
    const rct3::config::Json node = json(R"({ "use": "wide", "name": "own", "size": [30, 10] })");
    const auto built = build_widget(&node, &with, "part");
    REQUIRE(built);
    CHECK((*built)->name() == "own");
    CHECK((*built)->placement.offsets.width() == 30);
    CHECK((*built)->placement.offsets.height() == 10);

    CHECK(mentions(error_of(R"({ "use": "narrow" })", &with), "part: no template named \"narrow\""));
    CHECK(mentions(error_of(R"({ "use": "wide" })"), "no template named"));
}

TEST_CASE("a kind, a setting or a shape the builder does not know is an error that says where")
{
    CHECK(mentions(error_of(R"({ "kind": "carousel" })"), "part: no kind named \"carousel\""));
    CHECK(mentions(error_of(R"({ "name": "a" })"), "no kind named"));
    CHECK(mentions(error_of(R"({ "kind": "spacer", "icon": "Map" })"), "a spacer has no setting named icon"));
    CHECK(mentions(error_of(R"({ "kind": "spacer", "size": "big" })"), "size is not a number or a pair of numbers"));
    CHECK(mentions(error_of(R"({ "kind": "stack", "direction": "diagonal" })"), "direction"));
    CHECK(mentions(error_of(R"({ "kind": "stack", "direction": "row", "place": { "anchor": "middle" } })"), "no anchor named \"middle\""));
    CHECK(mentions(error_of(R"({ "kind": "label", "colour": "mauve" })"), "no colour named mauve"));
    // The path leads to the child at fault, by its name or its place.
    CHECK(mentions(error_of(R"({ "kind": "stack", "direction": "row", "children": [ { "kind": "spacer" }, { "kind": "wheel", "name": "big" } ] })"), "part/big: no kind"));
    CHECK(mentions(error_of(R"({ "kind": "stack", "direction": "row", "children": [ { "kind": "spacer" }, { "kind": "wheel" } ] })"), "part/1: no kind"));
}

TEST_CASE("a place ties a widget to its parent as the placement helpers do")
{
    const BuildContext none;
    const rct3::config::Json middle = json(R"({ "kind": "spacer", "size": [100, 40], "place": { "anchor": "centre", "offset": [5, -5] } })");
    const Placement centre = (*build_widget(&middle, &none, "part"))->placement;
    CHECK(centre.anchors == centred(100, 40, 5, -5).anchors);
    CHECK(centre.offsets == centred(100, 40, 5, -5).offsets);
    const rct3::config::Json corner = json(R"({ "kind": "spacer", "place": { "anchor": "bottom_right", "offset": [8, 12], "size": [100, 40] } })");
    const Placement low = (*build_widget(&corner, &none, "part"))->placement;
    CHECK(low.anchors == bottom_right(8, 12, 100, 40).anchors);
    CHECK(low.offsets == bottom_right(8, 12, 100, 40).offsets);
    CHECK(mentions(error_of(R"({ "kind": "spacer", "place": { "anchor": "top" } })"), "a place needs a size"));
    const rct3::config::Json stretched = json(R"({ "kind": "spacer", "place": { "anchors": [0, 0, 0.5, 1], "offsets": [4, 8, -2, -30] } })");
    const Placement follows = (*build_widget(&stretched, &none, "part"))->placement;
    CHECK(follows.anchors == Rect { 0, 0, 0.5f, 1 });
    CHECK(follows.offsets == Rect { 4, 8, -2, -30 });
    CHECK(mentions(error_of(R"({ "kind": "spacer", "place": { "anchors": [0, 0, 1] } })"), "anchors is not four numbers"));
    CHECK(mentions(error_of(R"({ "kind": "spacer", "place": { "anchors": [0, 0, 1, 1], "size": 4 } })"), "place has anchors and offsets, or"));
}

TEST_CASE("a press runs the action its button names, found when the button is built")
{
    ActionTable actions = park_actions();
    const BuildContext with { .actions = &actions };
    const rct3::config::Json node = json(R"({ "kind": "image_button", "name": "Map", "icon": "Map", "on": { "press": { "do": "park.toggle_map", "with": "rides" } } })");
    auto built = build_widget(&node, &with, "part");
    REQUIRE(built);
    // The widget named in the file holds the button, named by its icon.
    auto& button = *rct3::core::as_pointer((*built)->find_as<widgets::Button>("Map"));
    CHECK(button.on_press.run != nullptr);

    runs = 0;
    ActionContext context;
    actions.context = &context;
    button.click();
    CHECK(runs == 0); // Noted, and run when the table's owner says
    actions.run_pressed();
    CHECK(runs == 1);
    CHECK(context.runs == 1);
    CHECK(last_arg == "rides");
    actions.run_pressed();
    CHECK(runs == 1);

    CHECK(mentions(error_of(R"({ "kind": "image_button", "name": "Map", "icon": "Map", "on": { "press": { "do": "park.fly" } } })", &with), "part: on.press: no action named \"park.fly\""));
    CHECK(mentions(error_of(R"({ "kind": "image_button", "icon": "Map", "on": { "hover": { "do": "park.leave" } } })", &with), "no event named hover"));
    CHECK(mentions(error_of(R"({ "kind": "image_button", "icon": "Map", "on": { "press": { "script": "mod.js", "call": "open" } } })", &with), "scripts are not supported yet"));
    CHECK(mentions(error_of(R"({ "kind": "image_button", "name": "Map" })", &with), "needs an icon"));
}

TEST_CASE("a bound widget shows the value the code writes, found when the widget is built")
{
    ValueTable values;
    values.add("other");
    const usize stage = values.add("loading.stage_text");
    const usize done = values.add("loading.progress");
    const BuildContext with { .values = &values };

    const rct3::config::Json node = json(R"({ "kind": "label", "name": "stage", "text": { "bind": "loading.stage_text" } })");
    auto built = build_widget(&node, &with, "part");
    REQUIRE(built);
    const auto& label = static_cast<const widgets::Label&>(**built);
    CHECK(label.slot == stage);
    CHECK(label.fitted({ 100, 20 }).x == 0); // Nothing to show yet: no room taken
    values.texts[stage] = u"Terrain";
    CHECK(label.shown() == u"Terrain");
    CHECK(label.fitted({ 100, 20 }).x == 100);

    const rct3::config::Json bar_node = json(R"({ "kind": "progress_bar", "value": { "bind": "loading.progress" } })");
    auto bar = build_widget(&bar_node, &with, "part");
    REQUIRE(bar);
    values.numbers[done] = 0.25f;
    CHECK(static_cast<const loading_screen::ProgressBar&>(**bar).progress() == 0.25f);
    values.numbers[done] = -1;
    CHECK_FALSE(static_cast<const loading_screen::ProgressBar&>(**bar).progress());

    // Text of its own needs no table.
    const rct3::config::Json plain = json(R"({ "kind": "label", "text": "Hello" })");
    CHECK(static_cast<const widgets::Label&>(**build_widget(&plain, &with, "part")).shown() == u"Hello");
    CHECK(mentions(error_of(R"({ "kind": "label", "text": { "bind": "loading.mood" } })", &with), "part: text: no value named \"loading.mood\""));
    CHECK(mentions(error_of(R"({ "kind": "label", "text": { "bind": "loading.progress" } })"), "no value named"));
}

TEST_CASE("rows repeat their template once per item, each bound to its own item's fields")
{
    const rct3::config::Json templates = json(R"({ "line": { "kind": "group", "size": [100, 20], "children": [
        { "kind": "label", "name": "text", "text": { "bind": "text" }, "place": { "anchors": [0, 0, 1, 1] } } ] } })");
    ValueTable values;
    values.add("plain");
    values.add_list("test.lines", { "text", "new_group" });
    const BuildContext with { .templates = &templates, .values = &values };
    const rct3::config::Json node = json(R"({ "kind": "group", "name": "list", "size": [100, 200],
        "rows": { "use": "line", "bind": "test.lines", "gap": 2, "group": { "bind": "new_group", "gap": 10 } } })");
    auto built = build_widget(&node, &with, "part");
    REQUIRE(built);
    auto* rows = dynamic_cast<widgets::Rows*>(built->get());
    REQUIRE(rows != nullptr);
    CHECK(rows->row_count() == 0);
    for (const char* name : { "first", "second", "third" })
        (void)rows->add_row(name);
    rows->values(0).texts[0] = u"One";
    rows->values(1).texts[0] = u"Two";
    rows->values(2).numbers[1] = 1;
    rows->place();
    Desktop desktop;
    desktop.root().adopt(std::move(*built));
    desktop.layout({ 0, 0, 300, 300 });
    CHECK(static_cast<const widgets::Label&>(*rows->find("first/text")).shown() == u"One");
    CHECK(static_cast<const widgets::Label&>(*rows->find("second/text")).shown() == u"Two");
    CHECK(rows->find("first")->rect() == Rect { 0, 0, 100, 20 });
    CHECK(rows->find("second")->rect() == Rect { 0, 22, 100, 42 });
    CHECK(rows->find("third")->rect() == Rect { 0, 54, 100, 74 }); // It starts a group
    rows->remove_row(0);
    rows->place();
    desktop.layout({ 0, 0, 300, 300 });
    CHECK(rows->find("second")->rect().y0 == 0);
    CHECK(dump_tree(&*desktop.root().find("list"), "list")["kind"] == "rows");

    // Along a row against the end: in order, the last row at the right edge.
    const rct3::config::Json across = json(R"({ "kind": "group", "name": "tabs", "place": { "anchors": [0, 0, 1, 0], "offsets": [0, 0, 0, 20] },
        "rows": { "use": "line", "bind": "test.lines", "direction": "row", "gap": -10, "align": "end" } })");
    auto tabs = build_widget(&across, &with, "part");
    REQUIRE(tabs);
    auto& tab_rows = static_cast<widgets::Rows&>(**tabs);
    (void)tab_rows.add_row("a");
    (void)tab_rows.add_row("b");
    desktop.root().adopt(std::move(*tabs));
    desktop.layout({ 0, 0, 300, 300 });
    CHECK(tab_rows.find("a")->rect() == Rect { 110, 0, 210, 20 });
    CHECK(tab_rows.find("b")->rect() == Rect { 200, 0, 300, 20 });

    CHECK(mentions(error_of(R"({ "kind": "group", "rows": { "use": "none", "bind": "test.lines" } })", &with), "part: rows: no template named \"none\""));
    CHECK(mentions(error_of(R"({ "kind": "group", "rows": { "use": "line", "bind": "plain" } })", &with), "\"plain\" is a value, not a list"));
    CHECK(mentions(error_of(R"({ "kind": "group", "rows": { "use": "line", "bind": "test.other" } })", &with), "no list named \"test.other\""));
    CHECK(mentions(error_of(R"({ "kind": "group", "rows": { "use": "line", "bind": "test.lines", "group": { "bind": "shown" } } })", &with), "group binds no field"));
    CHECK(mentions(error_of(R"({ "kind": "label", "text": { "bind": "test.lines" } })", &with), "is a list, which only rows bind"));
    const rct3::config::Json broken = json(R"({ "line": { "kind": "label", "text": { "bind": "count" } } })");
    const BuildContext with_broken { .templates = &broken, .values = &values };
    CHECK(mentions(error_of(R"({ "kind": "group", "rows": { "use": "line", "bind": "test.lines" } })", &with_broken), "no value named \"count\""));
}

TEST_CASE("a layout file replaces the parts it names whole, and adds its templates by name")
{
    ActionTable actions = park_actions();
    const auto loading = parse_layout(
        R"({ "about": "mine", "templates": { "big": { "kind": "spacer", "size": 90 } },
        "loading": { "kind": "stack", "direction": "column", "children": [ { "use": "big" }, { "use": "loading_line", "text": "Wait" } ] } })",
        builtin_layout());
    REQUIRE(loading);
    CHECK(loading->parts["loading"]["children"].size() == 2);
    CHECK(loading->parts["templates"].contains("tool_button")); // The built-in templates stay
    CHECK(loading->parts[std::string(kToolRowPart)] == builtin_layout().parts[std::string(kToolRowPart)]);
    CHECK(check_layout(&*loading, &actions));

    CHECK(parse_layout("{}", builtin_layout())->parts == builtin_layout().parts);
    CHECK(parse_layout(R"({ "front.menu": { "kind": "stack" } })", builtin_layout()).error() == "no part named front.menu");
    CHECK(parse_layout(R"({ "loading": 4 })", builtin_layout()).error() == "loading is not a group of settings");
    CHECK_FALSE(parse_layout("[]", builtin_layout()));
}

TEST_CASE("a built tree is dumped with each widget's path, kind and rectangle")
{
    const BuildContext none;
    const rct3::config::Json node = json(R"({ "kind": "group", "name": "box", "size": [200, 100], "place": { "anchor": "top_left", "offset": [10, 20] }, "children": [
        { "kind": "label", "name": "title", "place": { "anchor": "top_left", "offset": [4, 6], "size": [50, 12] } },
        { "kind": "stack", "name": "row", "direction": "row", "place": { "anchor": "bottom_left", "offset": [0, 0] }, "children": [ { "kind": "spacer", "name": "gap", "size": 30 } ] } ] })");
    Desktop desktop;
    desktop.root().adopt(*build_widget(&node, &none, "part"));
    desktop.root().find("box/title")->visible = false;
    desktop.layout({ 0, 0, 1280, 720 });

    const rct3::config::Json dumped = dump_tree(&*desktop.root().find("box"), "box");
    CHECK(dumped["name"] == "box");
    CHECK(dumped["kind"] == "group");
    CHECK(dumped["rect"] == rct3::config::Json { 10.0f, 20.0f, 210.0f, 120.0f });
    CHECK_FALSE(dumped.contains("hidden"));
    REQUIRE(dumped["children"].size() == 2);
    const rct3::config::Json& title = dumped["children"][0];
    CHECK(title["path"] == "box/title");
    CHECK(title["kind"] == "label");
    CHECK(title["rect"] == rct3::config::Json { 14.0f, 26.0f, 64.0f, 38.0f });
    CHECK(title["hidden"] == true);
    CHECK_FALSE(title.contains("children"));
    const rct3::config::Json& row = dumped["children"][1];
    CHECK(row["kind"] == "stack");
    CHECK(row["children"][0]["path"] == "box/row/gap");
    CHECK(row["children"][0]["kind"] == "group");
    // Every path leads back to its widget.
    CHECK(desktop.root().find(row["children"][0]["path"].get<std::string>()).has_value());
}

TEST_CASE("the kinds windows are made of wrap their widgets, in the style they name")
{
    const BuildContext none;
    const auto built = [&](std::string_view text) {
        const rct3::config::Json node = json(text);
        auto made = build_widget(&node, &none, "part");
        REQUIRE_MESSAGE(made, made.error());
        return std::move(*made);
    };
    const auto kind_of = [](const Widget* widget) { return dump_tree(widget, "")["kind"].get<std::string>(); };

    SUBCASE("scroll: what it holds goes in what it scrolls")
    {
        const auto made = built(R"({ "kind": "scroll", "name": "rows", "bars": "both", "children": [ { "kind": "spacer", "name": "row", "size": 10 } ] })");
        auto& area = dynamic_cast<widgets::ScrollArea&>(*made);
        CHECK(area.vertical().has_value());
        CHECK(area.horizontal().has_value());
        CHECK(area.content().find("row").has_value());
        CHECK(kind_of(made.get()) == "scroll");
        CHECK_FALSE(dynamic_cast<widgets::ScrollArea&>(*built(R"({ "kind": "scroll" })")).horizontal().has_value());
        CHECK(mentions(error_of(R"({ "kind": "scroll", "bars": "up" })"), "bars is not"));
    }
    SUBCASE("text_input")
    {
        const auto made = built(R"({ "kind": "text_input", "name": "typed", "font": "medium", "max_length": 12 })");
        const auto& box = dynamic_cast<const widgets::EditBox&>(*made);
        CHECK(box.skin == game_skins::kListBox);
        CHECK(box.focused_skin == game_skins::kListBoxFocused);
        CHECK(box.font == rct3::ui::font::FontRole::Medium);
        CHECK(box.max_length == 12);
        CHECK(kind_of(made.get()) == "text_input");
    }
    SUBCASE("checkbox")
    {
        const auto made = built(R"({ "kind": "checkbox", "name": "on" })");
        CHECK(dynamic_cast<const widgets::Tickbox&>(*made).box == game_skins::kTickbox);
        CHECK(kind_of(made.get()) == "checkbox");
    }
    SUBCASE("slider: a style named, or the kind's first")
    {
        const auto made = built(R"({ "kind": "slider", "name": "level", "style": "level_bar", "maximum": 10, "step": 1, "value": 4 })");
        const auto& slider = dynamic_cast<const widgets::Slider&>(*made);
        CHECK(slider.style.bar);
        CHECK(slider.value() == 4);
        CHECK_FALSE(dynamic_cast<const widgets::Slider&>(*built(R"({ "kind": "slider" })")).style.bar);
        CHECK(kind_of(made.get()) == "slider");
        CHECK(mentions(error_of(R"({ "kind": "slider", "style": "nope" })"), "no style named \"nope\""));
        CHECK(mentions(error_of(R"({ "kind": "label", "style": "slider" })"), "a label has no setting named style"));
    }
    SUBCASE("dropdown")
    {
        const auto made = built(R"({ "kind": "dropdown", "name": "choice" })");
        CHECK(dynamic_cast<const widgets::Dropdown&>(*made).style.opener == game_skins::kDropdownOpener);
        CHECK(kind_of(made.get()) == "dropdown");
    }
    SUBCASE("spinner")
    {
        const auto made = built(R"({ "kind": "spinner", "name": "count", "minimum": 1, "maximum": 9, "value": 5, "decimals": 1 })");
        const auto& spinner = dynamic_cast<const widgets::Spinner&>(*made);
        CHECK(spinner.minimum == 1);
        CHECK(spinner.maximum == 9);
        CHECK(spinner.value() == 5);
        CHECK(spinner.decimals == 1);
        CHECK(kind_of(made.get()) == "spinner");
    }
    SUBCASE("table: its columns")
    {
        const auto made = built(R"({ "kind": "table", "name": "rides", "columns": [ { "heading": "Name", "width": 80 }, { "heading": "Cost", "align": "end", "sortable": false } ] })");
        const auto& table = dynamic_cast<const widgets::ColumnTable&>(*made);
        REQUIRE(table.columns.size() == 2);
        CHECK(table.columns[0].heading == u"Name"); // The key itself, with no strings to look in
        CHECK(table.columns[0].width.value == 80);
        CHECK(table.columns[0].sortable);
        CHECK(table.columns[1].align == Align::End);
        CHECK_FALSE(table.columns[1].sortable);
        CHECK(kind_of(made.get()) == "table");
        CHECK(mentions(error_of(R"({ "kind": "table", "columns": [ { "colour": "text" } ] })"), "a column has no setting named colour"));
    }
    SUBCASE("tabs: a page for each child, under the tab its string labels")
    {
        const auto made = built(R"({ "kind": "tabs", "name": "pages", "tabs": [ "First", "Second" ], "children": [
            { "kind": "group", "name": "first" }, { "kind": "group", "name": "second", "children": [ { "kind": "label", "name": "inside" } ] } ] })");
        auto& tabs = dynamic_cast<widgets::Tabs&>(*made);
        REQUIRE(tabs.count() == 2);
        CHECK(tabs.page(0).name() == "first");
        CHECK(tabs.page(1).find("inside").has_value());
        CHECK(tabs.tab(1).text == u"Second");
        CHECK(kind_of(made.get()) == "tabs");
        CHECK(mentions(error_of(R"({ "kind": "tabs", "tabs": [ "First" ], "children": [ { "kind": "group" }, { "kind": "group" } ] })"), "tabs does not name a string for each child"));
        CHECK(mentions(error_of(R"({ "kind": "tabs", "tabs": [ "First" ], "children": [ { "kind": "label" } ] })"), "a tabs' child is a group"));
    }
    SUBCASE("list")
    {
        const auto made = built(R"({ "kind": "list", "name": "names" })");
        CHECK(dynamic_cast<const widgets::ListBox&>(*made).style.background == game_skins::kListBox);
        CHECK(kind_of(made.get()) == "list");
    }
    SUBCASE("window: centred at its size, what it holds in its content")
    {
        const auto made = built(R"({ "kind": "window", "name": "box", "style": "mini_window", "size": [300, 200], "title": "Hello", "children": [ { "kind": "label", "name": "line" } ] })");
        auto& window = dynamic_cast<widgets::Window&>(*made);
        CHECK(window.title == u"Hello");
        CHECK(window.content().find("line").has_value());
        const widgets::Window plain("plain", game_skins::mini_window_style(&builtin_palette()), 300, 200);
        CHECK(window.placement.anchors == plain.placement.anchors);
        CHECK(window.placement.offsets == plain.placement.offsets);
        CHECK(kind_of(made.get()) == "window");
        CHECK(mentions(error_of(R"({ "kind": "window", "name": "box" })"), "a window needs a size"));
    }
}

TEST_CASE("the game's styles are made once from a palette, each kind's usual one first")
{
    Palette palette = builtin_palette();
    palette.text = { 1, 2, 3, 255 };
    const StyleTable table = game_skins::style_table(&palette);
    CHECK(table.window.front().first == "window");
    CHECK(table.window.front().second.title_colour == palette.text);
    CHECK(table.window.back().first == "mini_window");
    CHECK(table.slider.front().first == "slider");
    CHECK(table.slider.back().second.bar);
    CHECK(table.scroll.front().second.down.thickness == game_skins::scroll_bar_style(&palette, widgets::Orientation::Vertical).thickness);
    CHECK(table.checkbox.front().second.box == game_skins::kTickbox);
}

TEST_CASE("a folder's layout files are read over the built-in ones, in the order of their names")
{
    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / "rct3pp_layout_folder";
    fs::remove_all(folder);
    CHECK(read_layout_folder(&folder, builtin_layout())->parts == builtin_layout().parts); // No folder, nothing changed
    fs::create_directories(folder);
    const auto write = [&](std::string_view name, std::string_view text) { std::ofstream(folder / name, std::ios::binary) << text; };
    write("a.json", R"({ "templates": { "big": { "kind": "spacer", "size": 90 } }, "loading": { "kind": "stack", "children": [ { "use": "big" } ] } })");
    write("b.json", R"({ "loading": { "kind": "stack", "children": [ { "use": "big" }, { "use": "big" } ] } })");
    write("notes.txt", "not a layout file");
    const auto read = read_layout_folder(&folder, builtin_layout());
    REQUIRE(read);
    CHECK(read->parts["loading"]["children"].size() == 2); // b.json after a.json, with a.json's template
    CHECK(read->parts[std::string(kToolRowPart)] == builtin_layout().parts[std::string(kToolRowPart)]);

    // A part read again tells which widgets to build again; a template may be used anywhere.
    CHECK(changed_parts(&builtin_layout(), &builtin_layout()).empty());
    const auto one = parse_layout(R"({ "loading": { "kind": "stack" } })", builtin_layout());
    CHECK(changed_parts(&builtin_layout(), &*one) == std::vector<std::string_view> { kLoadingPart });
    CHECK(changed_parts(&builtin_layout(), &*read).size() > 1);

    const std::array folders { folder };
    const LayoutStamp before = layout_stamp(folders);
    CHECK(before.files == 2);
    CHECK(layout_stamp(folders) == before);
    write("c.json", R"({ "front.menu": { } })");
    const auto bad = read_layout_folder(&folder, builtin_layout());
    REQUIRE_FALSE(bad);
    CHECK(bad.error() == "c.json: no part named front.menu");
    CHECK_FALSE(layout_stamp(folders) == before);
    fs::remove_all(folder);
}

TEST_CASE("a tool row must hold every tool once, each one doing something")
{
    ActionTable actions = park_actions();
    const auto checked_with = [&](auto change) {
        InterfaceLayout layout = builtin_layout();
        change(&layout.parts[std::string(kToolRowPart)]);
        const auto checked = check_layout(&layout, &actions);
        return checked ? std::string { } : checked.error();
    };
    CHECK(checked_with([](rct3::config::Json*) { }).empty());
    CHECK(checked_with([](rct3::config::Json* row) { (*row)["children"].erase(11); }) == "park.tool_row leaves out Map");
    CHECK(checked_with([](rct3::config::Json* row) { (*row)["children"].push_back((*row)["children"][0]); }) == "park.tool_row names Delete twice");
    CHECK(checked_with([](rct3::config::Json* row) { (*row)["children"][11].erase("on"); }) == "park.tool_row/Map has no menu, and no on.press says what it does");
    CHECK(checked_with([](rct3::config::Json* row) { (*row)["children"][11]["on"]["press"]["do"] = "park.fly"; }) == "park.tool_row/Map: on.press: no action named \"park.fly\"");
    CHECK(checked_with([](rct3::config::Json* row) { (*row)["children"][0] = { { "kind", "spacer" }, { "name", "Delete" } }; }) == "park.tool_row/Delete is not an image_button");
    CHECK(checked_with([](rct3::config::Json* row) { *row = { { "kind", "spacer" } }; }) == "park.tool_row is not a stack");
    // Every menu item once: the code finds each by name.
    CHECK(checked_with([](rct3::config::Json* row) { (*row)["children"][0]["menu"].erase(1); }) == "park.tool_row leaves out the menu item DeleteArea");
    CHECK(checked_with([](rct3::config::Json* row) { (*row)["children"][1]["menu"].push_back((*row)["children"][0]["menu"][0]); }) == "park.tool_row/Land: the menu item DeleteOne is there twice");
    CHECK(checked_with([](rct3::config::Json* row) { (*row)["children"][0]["menu"][0]["item"] = "Mow"; }) == "park.tool_row/Delete: no menu item named \"Mow\"");
    CHECK(checked_with([](rct3::config::Json* row) { (*row)["children"][0]["menu"][0].erase("icon"); }) == "park.tool_row/Delete: the menu item DeleteOne has no icon");
    // Any order, any gaps, a column: still every tool.
    CHECK(checked_with([](rct3::config::Json* row) {
              (*row)["direction"] = "column";
              (*row)["place"] = { { "anchor", "top_left" }, { "offset", { 8, 8 } } };
              std::swap((*row)["children"][0], (*row)["children"][11]);
          }).empty());
}
