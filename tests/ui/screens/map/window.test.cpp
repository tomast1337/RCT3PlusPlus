// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/map/window.hpp"

#include "core/types.hpp"
#include "ui/desktop.hpp"
#include "ui/game_style.hpp"

#include <doctest/doctest.h>

using namespace rct3::ui;
using namespace rct3::ui::screens;
using namespace rct3::ui::screens::map;

TEST_CASE("the legend fits in the smallest window, with a gap above each row that starts a group")
{
    MapPanelStyle style;
    style.window = game_skins::window_style(&builtin_palette());
    std::vector<MapLegendEntry> entries(16);
    for (const usize i : { 0, 4, 6, 14 }) // The first row needs no gap
        entries[i].starts_group = true;
    Desktop desktop;
    auto& panel = desktop.root().add<MapPanel>("park_map", &style, *build_map_window(&rct3::ui::builtin_layout()), u"Map", std::move(entries));
    panel.set_height(style.min_size.y);
    desktop.layout({ 0, 0, 1280, 720 });
    const Rect body = panel.content().rect();
    CHECK(panel.content().find("legend/layer1")->rect().y0 == body.y0 + 20);
    CHECK(panel.content().find("legend/layer4")->rect().y0 == body.y0 + 88);
    CHECK(panel.content().find("legend/layer15")->rect().y1 <= body.y1);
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
    CHECK(panel.content().find("legend/layer0")->rect() == Rect { body.x1 - 170, body.y0, body.x1, body.y0 + 20 });
    CHECK(panel.content().find("legend/layer2")->rect() == Rect { body.x1 - 170, body.y0 + 48, body.x1, body.y0 + 68 });
    CHECK(panel.content().find("legend/layer0/text")->rect().x0 == body.x1 - 170 + 24);
}

TEST_CASE("a map window part without the map, or whose legend's rows have no text, is an error")
{
    const auto without = rct3::ui::parse_layout(R"({ "map.window": { "kind": "group", "size": [300, 200] } })", rct3::ui::builtin_layout());
    REQUIRE(without);
    const auto held = build_map_window(&*without);
    REQUIRE(!held);
    CHECK(held.error() == "map.window needs a widget named map, its right edge in from the window's for the legend");

    const auto textless = rct3::ui::parse_layout(R"({ "templates": { "map_legend_row": { "kind": "group", "size": [0, 20] } } })", rct3::ui::builtin_layout());
    REQUIRE(textless);
    const auto built = build_map_window(&*textless);
    REQUIRE(!built);
    CHECK(built.error() == "map.window/legend: each row needs a label named text");
}
