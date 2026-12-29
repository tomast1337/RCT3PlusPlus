// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/layout.hpp"

#include "assets/embedded_files.hpp"
#include "config/json_text.hpp"
#include "core/types.hpp"

#include <doctest/doctest.h>
#include <string>
#include <string_view>

using namespace rct3;
using namespace rct3::ui;
using namespace rct3::ui::screens::park_view;

TEST_CASE("the built-in layout file puts the tool row along the bottom, with a gap before the leave button")
{
    const auto file = assets::embedded_file("ui/layout.json");
    REQUIRE(file);
    REQUIRE(parse_layout(assets::as_text(*file), InterfaceLayout { }));
    const ToolRowLayout& row = builtin_layout().tool_row;
    CHECK(row.edge == ToolRowEdge::Bottom);
    CHECK(row.order.front() == ParkTool::Delete);
    CHECK(row.order[7] == ParkTool::Leave);
    CHECK(row.gap_before[7] == 0.5f);
    CHECK(row.gap_before[6] == 0);
}

TEST_CASE("a layout file changes only the settings it names")
{
    const InterfaceLayout base = builtin_layout();
    const auto left = parse_layout(R"({ "tool_row": { "about": "as the game has it", "edge": "left" } })", base);
    REQUIRE(left);
    CHECK(left->tool_row.edge == ToolRowEdge::Left);
    CHECK(left->tool_row.order == base.tool_row.order);
    CHECK(left->tool_row.gap_before == base.tool_row.gap_before);

    const auto reordered = parse_layout(R"({ "tool_row": { "buttons": ["Map", "gap", "gap", "View", "Files", "Leave", "Management", "Rides", "Shops", "Scenery", "Paths", "Land", "Delete"] } })", *left);
    REQUIRE(reordered);
    CHECK(reordered->tool_row.edge == ToolRowEdge::Left);
    CHECK(reordered->tool_row.order.front() == ParkTool::Map);
    CHECK(reordered->tool_row.order.back() == ParkTool::Delete);
    CHECK(reordered->tool_row.gap_before[1] == 1);
    CHECK(reordered->tool_row.gap_before[4] == 0);

    SUBCASE("a file the layout cannot take sets nothing")
    {
        CHECK_FALSE(parse_layout("[]", base));
        CHECK_FALSE(parse_layout(R"({ "tool_bar": { "edge": "left" } })", base));
        CHECK_FALSE(parse_layout(R"({ "tool_row": "left" })", base));
        CHECK_FALSE(parse_layout(R"({ "tool_row": { "side": "left" } })", base));
        CHECK_FALSE(parse_layout(R"({ "tool_row": { "edge": "top" } })", base));
        CHECK_FALSE(parse_layout(R"({ "tool_row": { "edge": 1 } })", base));
        CHECK_FALSE(parse_layout(R"({ "tool_row": { "buttons": "Map" } })", base));
        CHECK_FALSE(parse_layout(R"({ "tool_row": { "buttons": [1] } })", base));
    }
    SUBCASE("the buttons are every tool once")
    {
        const auto missing = parse_layout(R"({ "tool_row": { "buttons": ["Delete", "Land", "Paths", "Scenery", "Shops", "Rides", "Management", "Leave", "Files", "View"] } })", base);
        REQUIRE_FALSE(missing);
        CHECK(missing.error().find("Map") != std::string::npos);
        CHECK_FALSE(parse_layout(R"({ "tool_row": { "buttons": ["Delete", "Delete", "Land", "Paths", "Scenery", "Shops", "Rides", "Management", "Leave", "Files", "View"] } })", base));
        CHECK_FALSE(parse_layout(R"({ "tool_row": { "buttons": ["Delete", "Land", "Paths", "Scenery", "Shops", "Rides", "Management", "Leave", "Files", "View", "Maps"] } })", base));
        CHECK_FALSE(parse_layout(R"({ "tool_row": { "buttons": ["Delete", "Land", "Paths", "Scenery", "Shops", "Rides", "Management", "Leave", "Files", "View", "Map", "gap"] } })", base));
    }
}

TEST_CASE("the built-in layout file sets every measure of the loading screen")
{
    const auto file = assets::embedded_file("ui/layout.json");
    REQUIRE(file);
    const auto root = config::parse_json_object(assets::as_text(*file));
    REQUIRE(root);
    screens::loading_screen::Measures measures;
    screens::loading_screen::each_measure(&measures, [&](std::string_view name, f32*) {
        INFO(name);
        CHECK((*root)["loading"].contains(name));
    });
    CHECK(builtin_layout().loading.column == 560);
    CHECK(builtin_layout().loading.bar_height == 16);
    CHECK(builtin_layout().loading.line_above == 5);
}

TEST_CASE("a layout file changes only the loading measures it names")
{
    const InterfaceLayout base = builtin_layout();
    const auto wide = parse_layout(R"({ "loading": { "column": { "value": 900, "about": "wider" }, "bar_height": 40 } })", base);
    REQUIRE(wide);
    CHECK(wide->loading.column == 900);
    CHECK(wide->loading.bar_height == 40);
    CHECK(wide->loading.gap == base.loading.gap);
    CHECK(wide->tool_row.edge == base.tool_row.edge);

    const auto wrong = parse_layout(R"({ "loading": { "colum": 900 } })", base);
    REQUIRE_FALSE(wrong);
    CHECK(wrong.error().find("loading.colum") != std::string::npos);
    CHECK_FALSE(parse_layout(R"({ "loading": { "column": "wide" } })", base));
    CHECK_FALSE(parse_layout(R"({ "loading": { "column": -1 } })", base));
    CHECK_FALSE(parse_layout(R"({ "loading": { "column": { "about": "no value" } } })", base));
    CHECK_FALSE(parse_layout(R"({ "loading": { "column": 1e999 } })", base));
    CHECK_FALSE(parse_layout(R"({ "loading": 900 })", base));
}
