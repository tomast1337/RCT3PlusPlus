// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/mixmaster/sequencer.hpp"

#include "core/types.hpp"
#include "ui/desktop.hpp"
#include "ui/game_style.hpp"
#include "ui/widgets/button.hpp"

#include <array>
#include <doctest/doctest.h>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

using namespace rct3::ui;
using namespace rct3::ui::screens::mixmaster;

namespace
{
    PointerState at(f32 x, f32 y, bool down)
    {
        return { { x, y }, down, true };
    }
} // namespace

TEST_CASE("timeline seconds and places on screen convert both ways, scrolled and zoomed")
{
    const Rect lanes { 100, 20, 500, 200 };
    const timeline::View view { .seconds_per_unit = 0.5f, .first = 10 };
    CHECK(timeline::x_at(lanes, view, 10) == doctest::Approx(100));
    CHECK(timeline::x_at(lanes, view, 20) == doctest::Approx(120));
    CHECK(timeline::seconds_at(lanes, view, 120) == doctest::Approx(20));
    CHECK(timeline::lane_at(lanes, 18, 8, 20) == 0);
    CHECK(timeline::lane_at(lanes, 18, 8, 57) == 2);
    CHECK_FALSE(timeline::lane_at(lanes, 18, 8, 19).has_value());
    CHECK_FALSE(timeline::lane_at(lanes, 18, 8, 20 + 18 * 8).has_value());
    // Zooming keeps within its limits and the same first second.
    CHECK(timeline::zoomed(view, 1000).seconds_per_unit == timeline::kMostSecondsPerUnit);
    CHECK(timeline::zoomed(view, 0.0001f).seconds_per_unit == timeline::kLeastSecondsPerUnit);
    CHECK(timeline::zoomed(view, 0.5f).first == 10);
}

TEST_CASE("the timeline shows a free lane below the lowest used")
{
    const std::vector<TimelineShot> shots { { .lane = 2 }, { .lane = 11 } };
    CHECK(timeline::lanes_for(shots, 8) == 13);
    CHECK(timeline::lanes_for({ }, 8) == 8);
}

TEST_CASE("clicking an empty lane asks for an effect there; dragging a bar moves it; the ruler moves the marker")
{
    SequencerStyle style;
    style.ruler = 20;
    style.lane_height = 20;
    Desktop desktop;
    Timeline& t = desktop.root().add<Timeline>("timeline", &style);
    t.view = { .seconds_per_unit = 0.1f, .first = 0 };
    t.shots = { { .seconds = 1, .length = 2, .lane = 1 } };
    desktop.layout({ 0, 0, 400, 200 });

    SUBCASE("an empty lane")
    {
        desktop.update(at(50, 65, true));
        desktop.update(at(50, 65, false));
        const auto add = t.take_add();
        REQUIRE(add);
        CHECK(add->seconds == doctest::Approx(5));
        CHECK(add->lane == 2);
        CHECK_FALSE(t.picked);
    }
    SUBCASE("a bar dragged later and a lane down")
    {
        // The bar runs from 10 to 30 across, on the second lane (40 to 60 down).
        desktop.update(at(15, 50, true));
        CHECK(t.picked == 0u);
        CHECK_FALSE(t.take_add());
        desktop.update(at(35, 70, true));
        desktop.update(at(35, 70, false));
        const auto move = t.take_move();
        REQUIRE(move);
        CHECK(move->shot == 0);
        CHECK(move->seconds == doctest::Approx(3));
        CHECK(move->lane == 2);
    }
    SUBCASE("a bar pressed and let go where it was stays")
    {
        desktop.update(at(15, 50, true));
        desktop.update(at(15, 50, false));
        CHECK_FALSE(t.take_move());
        CHECK(t.picked == 0u);
    }
    SUBCASE("the ruler")
    {
        desktop.update(at(120, 5, true));
        desktop.update(at(120, 5, false));
        const auto seek = t.take_seek();
        REQUIRE(seek);
        CHECK(*seek == doctest::Approx(12));
        CHECK_FALSE(t.take_add());
    }
}

TEST_CASE("the layout file's MixMaster windows put their buttons, lists and the timeline where the windows have them on a 1280 by 720 screen")
{
    SequencerStyle style;
    style.window = game_skins::window_style(&builtin_palette());
    const rct3::ui::StringTable strings;
    Desktop desktop;
    struct Want
    {
        std::string_view name;
        Rect rect; ///< From the top-left corner of the window's inside
    };
    const auto check = [&](rct3::ui::widgets::Window* window, Rect at, std::initializer_list<Want> wants) {
        desktop.layout({ 0, 0, 1280, 720 });
        CHECK(window->rect() == at);
        const Rect body = window->content().rect();
        for (const Want& want : wants)
        {
            CAPTURE(want.name);
            const auto found = window->content().find(want.name);
            REQUIRE(found);
            CHECK(found->rect() == Rect { body.x0 + want.rect.x0, body.y0 + want.rect.y0, body.x0 + want.rect.x1, body.y0 + want.rect.y1 });
        }
    };

    SUBCASE("the sequencer")
    {
        auto& window = desktop.root().add<SequencerWindow>("sequencer", &style, *build_mixmaster_window(&rct3::ui::builtin_layout(), MixMasterWindow::Sequencer, &strings), u"Display");
        check(&window, { 260, 210, 1020, 510 }, { Want { "TT_GUI2_FireworkDisplayDialog_Play", { 0, 0, 24, 24 } }, Want { "TT_GUI2_FireworkDisplayDialog_Stop", { 56, 0, 80, 24 } }, Want { "TT_GUI2_FireworkDisplayDialog_IncreaseTimeScale", { 112, 0, 136, 24 } }, Want { "FireworkMaster_Wave_TT", { 196, 0, 220, 24 } }, Want { "FireworkMaster_Timeline_TT", { 0, 28, 739, 238 } } });
        CHECK(window.content().find_as<rct3::ui::widgets::Button>("FireworkMaster_Wave_TT")->on);
        CHECK(&window.timeline() == &*window.content().find("FireworkMaster_Timeline_TT"));
    }
    SUBCASE("the effects")
    {
        auto& window = desktop.root().add<EffectPalette>("effects", &style, *build_mixmaster_window(&rct3::ui::builtin_layout(), MixMasterWindow::Effects, &strings), u"Effects", std::array<std::vector<std::u16string>, 3> { }, u"OK");
        check(&window, { 510, 200, 770, 520 }, { Want { "kinds", { 0, 0, 239, 232 } }, Want { "ok", { 169, 236, 239, 258 } } });
        CHECK(window.content().find("kinds/Mixmaster_EffectType0/FireworkMaster_ClickToAdd_TT"));
    }
    SUBCASE("the displays")
    {
        auto& window = desktop.root().add<DisplaysWindow>("displays", &style, *build_mixmaster_window(&rct3::ui::builtin_layout(), MixMasterWindow::Displays, &strings), u"Displays", std::vector<std::u16string> { u"Tune" });
        check(&window, { 430, 230, 850, 490 }, { Want { "displays", { 0, 0, 197.5f, 170 } }, Want { "FireworkMaster_SelectMusic_TT", { 201.5f, 0, 399, 170 } }, Want { "TT_FireworkDisplaysWindow_AddDisplay", { 0, 174, 24, 198 } }, Want { "TT_FireworkDisplaysWindow_EditDisplay", { 56, 174, 80, 198 } } });
    }
}

TEST_CASE("a MixMaster window part without a widget its window finds is an error")
{
    const auto without = rct3::ui::parse_layout(
        R"({ "mixmaster.displays": { "kind": "group", "size": [300, 200], "children": [ { "kind": "button", "name": "TT_FireworkDisplaysWindow_AddDisplay" }, { "kind": "button", "name": "TT_FireworkDisplaysWindow_RemoveDisplay" }, { "kind": "button", "name": "TT_FireworkDisplaysWindow_EditDisplay" }, { "kind": "list", "name": "displays" } ] }, "mixmaster.effects": { "kind": "group", "size": [300, 200], "children": [ { "kind": "button", "name": "ok" }, { "kind": "tabs", "name": "kinds", "tabs": [], "children": [] } ] } })",
        rct3::ui::builtin_layout());
    REQUIRE(without);
    const auto displays = build_mixmaster_window(&*without, MixMasterWindow::Displays, nullptr);
    REQUIRE(!displays);
    CHECK(displays.error() == "mixmaster.displays needs a list named FireworkMaster_SelectMusic_TT");
    const auto effects = build_mixmaster_window(&*without, MixMasterWindow::Effects, nullptr);
    REQUIRE(!effects);
    CHECK(effects.error() == "mixmaster.effects needs tabs named kinds, with three pages");
}
