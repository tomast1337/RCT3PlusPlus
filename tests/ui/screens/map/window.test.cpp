// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/map/window.hpp"

#include "core/types.hpp"
#include "ui/desktop.hpp"
#include "ui/game_style.hpp"

#include <doctest/doctest.h>

using namespace rct3::ui;
using namespace rct3::ui::screens;
using namespace rct3::ui::screens::map;

TEST_CASE("legend rows stack, with a gap above each that starts a group")
{
    MapPanelStyle style;
    style.row_height = 20;
    style.group_gap = 8;
    std::vector<MapLegendEntry> entries(4);
    entries[0].starts_group = true; // The first row needs no gap
    entries[2].starts_group = true;
    const std::vector<f32> tops = legend_tops(&style, &entries);
    REQUIRE(tops.size() == 4);
    CHECK(tops[0] == 0);
    CHECK(tops[1] == 20);
    CHECK(tops[2] == 48);
    CHECK(tops[3] == 68);
}

TEST_CASE("the legend fits in the smallest window")
{
    MapPanelStyle style;
    style.window = game_skins::window_style(&builtin_palette());
    std::vector<MapLegendEntry> entries(16);
    for (const usize i : { 4, 6, 14 })
        entries[i].starts_group = true;
    const f32 legend = legend_tops(&style, &entries).back() + style.row_height;
    CHECK(legend + style.window.content_inset.y0 + style.window.content_inset.y1 <= style.min_size.y);
}

TEST_CASE("the layout file's map window puts the map and the legend where the window has them on a 1280 by 720 screen")
{
    MapPanelStyle style;
    style.window = game_skins::window_style(&builtin_palette());
    std::vector<MapLegendEntry> entries(3);
    entries[2].starts_group = true;
    Desktop desktop;
    auto& panel = desktop.root().add<MapPanel>("park_map", &style, *build_map_window(&rct3::ui::builtin_layout()), u"Map", std::move(entries));
    desktop.layout({ 0, 0, 1280, 720 });

    CHECK(panel.rect() == Rect { 320, 110, 960, 610 });
    const Rect body = panel.content().rect();
    CHECK(body == Rect { 328, 159, 947, 597 });
    CHECK(panel.canvas().rect() == Rect { body.x0, body.y0, body.x1 - 178, body.y1 });
    CHECK(panel.content().find("layer0")->rect() == Rect { body.x1 - 170, body.y0, body.x1, body.y0 + 20 });
    CHECK(panel.content().find("layer2")->rect() == Rect { body.x1 - 170, body.y0 + 48, body.x1, body.y0 + 68 });
    CHECK(panel.content().find("layer0/text")->rect().x0 == body.x1 - 170 + 24);
}

TEST_CASE("a map window part without the map is an error")
{
    const auto without = rct3::ui::parse_layout(R"({ "map.window": { "kind": "group", "size": [300, 200] } })", rct3::ui::builtin_layout());
    REQUIRE(without);
    const auto held = build_map_window(&*without);
    REQUIRE(!held);
    CHECK(held.error() == "map.window needs a widget named map, its right edge in from the window's for the legend");
}
