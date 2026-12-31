// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/build/delete_area.hpp"

#include "ui/desktop.hpp"
#include "ui/game_style.hpp"
#include "ui/widgets/panel.hpp"

#include <doctest/doctest.h>
#include <string_view>
#include <utility>
#include <vector>

using namespace rct3;
using namespace rct3::ui;
using namespace rct3::ui::screens;
using namespace rct3::ui::screens::build;
namespace units = rct3::units;

namespace
{
    struct Fixture
    {
        StringTable strings;
        Desktop desktop;
        DeleteAreaPanel* panel = nullptr;

        Fixture()
        {
            panel = &desktop.root().add<DeleteAreaPanel>("delete_area", *build_delete_area_panel(&rct3::ui::builtin_layout(), kDeleteAreaPart, &strings), game_skins::over_tool_row(park_view::ToolRowEdge::Bottom));
            frame();
        }

        void frame(Point at = { 500, 10 }, bool down = false)
        {
            desktop.layout({ 0, 0, 1000, 700 });
            const KeyboardState keyboard_state;
            desktop.update({ at, down }, &keyboard_state, { .elapsed = units::Seconds { } });
        }

        void click(std::string_view name)
        {
            const Rect r = panel->find(name)->rect();
            const Point p { (r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2 };
            frame(p, true);
            frame(p, false);
        }
    };
} // namespace

TEST_CASE("the area panel's buttons do nothing until tiles are marked")
{
    Fixture f;
    f.click("GUI2_DeleteSelection_DeleteIcon");
    CHECK_FALSE(f.panel->take_action());
}

TEST_CASE("the area panel tells which button was pressed, once")
{
    Fixture f;
    f.panel->set_marked(true);
    f.click("GUI2_DeleteSelection_ClearIcon");
    CHECK(f.panel->take_action() == DeleteAreaAction::Clear);
    CHECK_FALSE(f.panel->take_action());
    f.click("GUI2_DeleteSelection_DeleteIcon");
    CHECK(f.panel->take_action() == DeleteAreaAction::Delete);
}

TEST_CASE("the structure pick-out panel asks to move and to copy with its last two buttons")
{
    StringTable strings;
    Desktop desktop;
    auto& panel = desktop.root().add<DeleteAreaPanel>("structure_grab", *build_delete_area_panel(&rct3::ui::builtin_layout(), kStructureGrabPart, &strings), game_skins::over_tool_row(park_view::ToolRowEdge::Bottom, 1));
    panel.set_marked(true);
    const KeyboardState keyboard_state;
    for (const auto& [name, action] : { std::pair { "Staff_MovePincerLarge", DeleteAreaAction::Move }, std::pair { "SavedSelection_List", DeleteAreaAction::Copy } })
    {
        CAPTURE(name);
        desktop.layout({ 0, 0, 1000, 700 });
        const Rect r = panel.find(name)->rect();
        const Point p { (r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2 };
        desktop.update({ p, true }, &keyboard_state, { .elapsed = units::Seconds { } });
        desktop.update({ p, false }, &keyboard_state, { .elapsed = units::Seconds { } });
        CHECK(panel.take_action() == action);
    }
}

TEST_CASE("the layout file's small panels put their back and buttons where the panels have them on a 1280 by 720 screen")
{
    struct Want
    {
        std::string_view part;
        f32 menus_above = 0; ///< Smaller menus open over the tool row's
        Rect rect;
        std::vector<std::string_view> buttons;
    };
    for (const Want& want : {
             Want { kDeleteAreaPart, 0, { 0, 576, 92, 628 }, { "GUI2_DeleteSelection_ClearIcon", "GUI2_DeleteSelection_DeleteIcon" } },
             Want { kStructureGrabPart, 1, { 0, 536, 172, 588 }, { "SavedSelectionGrabber_ClearIcon", "SavedSelectionGrabber_SaveIcon", "Staff_MovePincerLarge", "SavedSelection_List" } },
             Want { kStructurePlacePart, 1, { 0, 536, 52, 588 }, { "IconAttractionEditorRotate" } },
         })
    {
        CAPTURE(want.part);
        StringTable strings;
        Desktop desktop;
        auto& panel = desktop.root().add<DeleteAreaPanel>("panel", *build_delete_area_panel(&rct3::ui::builtin_layout(), want.part, &strings), game_skins::over_tool_row(park_view::ToolRowEdge::Bottom, want.menus_above));
        desktop.layout({ 0, 0, 1280, 720 });
        CHECK(panel.rect() == want.rect);
        REQUIRE(panel.children().size() == want.buttons.size() + 1);
        const auto back = panel.find_as<widgets::Panel>("back");
        REQUIRE(back);
        CHECK(back->rect() == want.rect);
        CHECK(back->skin == "CircularPanelDialog");
        for (usize i = 0; i < want.buttons.size(); ++i)
        {
            const auto button = panel.find_as<widgets::Button>(want.buttons[i]);
            REQUIRE(button);
            const f32 left = 10 + 40 * static_cast<f32>(i);
            CHECK(button->rect() == Rect { left, want.rect.y0 + 10, left + 32, want.rect.y0 + 42 });
            CHECK(button->skin == "MenuButtonSmall");
            CHECK(button->icon == want.buttons[i]);
            CHECK_FALSE(button->enabled);
        }
    }
}

TEST_CASE("a small panel part without a button is an error")
{
    const auto without = rct3::ui::parse_layout(R"({ "build.delete_area": { "kind": "group", "size": [92, 52], "children": [ { "kind": "panel", "name": "back" } ] } })", rct3::ui::builtin_layout());
    REQUIRE(without);
    const auto held = build_delete_area_panel(&*without, kDeleteAreaPart, nullptr);
    REQUIRE(!held);
    CHECK(held.error() == "build.delete_area needs a button");
}
