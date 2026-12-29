// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/layout.hpp"

#include "assets/embedded_files.hpp"

#include <doctest/doctest.h>
#include <string>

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
