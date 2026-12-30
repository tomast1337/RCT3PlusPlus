// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/park_view/ride_camera.hpp"

#include "core/types.hpp"
#include "ui/desktop.hpp"
#include "ui/game_style.hpp"

#include <cstdint>
#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::ui;
using namespace rct3::ui::screens;
using namespace rct3::ui::screens::park_view;
namespace units = rct3::units;

namespace
{
    struct Fixture
    {
        StringTable strings;
        Desktop desktop;
        RideCameraPanel* panel = nullptr;

        Fixture()
        {
            strings.add("RidecamGUI_DisabledTrain", u"Nur ein #");
            strings.add("RidecamGUI_NextRide", u"Nächster #");
            strings.add("RidecamGUI_Type", u"Zur #-Kamera");
            panel = &desktop.root().add<RideCameraPanel>("ride_camera", game_skins::ride_camera_panel_style(&builtin_palette()), *build_ride_camera_panel(&rct3::ui::builtin_layout(), &strings), &strings);
            frame();
        }

        void frame(f32 seconds = 0, Point at = { 10, 10 }, bool down = false)
        {
            desktop.layout({ 0, 0, 1000, 700 });
            const KeyboardState keyboard_state;
            desktop.update({ at, down }, &keyboard_state, { .elapsed = units::Seconds { seconds } });
        }

        void click(const Widget* w)
        {
            const Point p { (w->rect().x0 + w->rect().x1) / 2, (w->rect().y0 + w->rect().y1) / 2 };
            frame(0, p, true);
            frame(0, p, false);
        }
    };
} // namespace

TEST_CASE("the ride camera panel hides once the pointer is still, and comes back when it moves")
{
    Fixture f;
    CHECK(f.panel->rect().y1 == doctest::Approx(700));
    for (i32 i = 0; i < 10; ++i)
        f.frame(0.5f);
    CHECK(f.panel->shown() == 0);
    f.frame(0);
    CHECK(f.panel->rect().y0 >= 700); // Out of sight below the screen
    f.panel->pointer_moved(50);
    for (i32 i = 0; i < 10; ++i)
        f.frame(0.1f);
    CHECK(f.panel->shown() == 1);

    // Pinned, it stays.
    f.click(&f.panel->pin());
    CHECK(f.panel->pinned());
    for (i32 i = 0; i < 10; ++i)
        f.frame(1);
    CHECK(f.panel->shown() == 1);
}

TEST_CASE("the ride camera panel's buttons ask for steps, greyed out where there is nowhere to go")
{
    Fixture f;
    f.panel->show(u"High Flier", { .cameras = true }, u"Zug");
    CHECK(f.panel->info().text == u"High Flier");
    CHECK(f.panel->button(RideCameraAction::NextCamera).enabled);
    CHECK_FALSE(f.panel->button(RideCameraAction::NextTrain).enabled);
    CHECK(f.panel->button(RideCameraAction::NextTrain).tooltip == u"Nur ein Zug");
    f.click(&f.panel->button(RideCameraAction::NextCamera));
    CHECK(f.panel->take_action() == RideCameraAction::NextCamera);
    CHECK_FALSE(f.panel->take_action());
    CHECK_FALSE(f.panel->button(RideCameraAction::ChangeType).enabled);
    f.panel->show(u"High Flier", { .cameras = true, .trains = true }, u"Zug", 2, u"Heck");
    CHECK(f.panel->button(RideCameraAction::NextTrain).tooltip == u"Nächster Zug");
    CHECK(f.panel->button(RideCameraAction::ChangeType).tooltip == u"Zur Heck-Kamera");
    CHECK(f.panel->button(RideCameraAction::ChangeType).icon == "RideCamGUI_Rear");
    f.click(&f.panel->button(RideCameraAction::ChangeType));
    CHECK(f.panel->take_action() == RideCameraAction::ChangeType);
    f.click(&f.panel->button(RideCameraAction::Leave));
    CHECK(f.panel->take_action() == RideCameraAction::Leave);
}

TEST_CASE("the layout file's ride camera panel puts the line and the buttons where the panel has them on a 1280 by 720 screen")
{
    Fixture f;
    f.desktop.layout({ 0, 0, 1280, 720 });
    const Rect panel = f.panel->rect();
    CHECK(panel.x0 == 1280 - 264);
    CHECK(panel.y0 == 720 - 74);
    CHECK(panel.x1 == 1280);
    CHECK(panel.y1 == 720);
    struct Want
    {
        std::string_view name;
        Rect rect; ///< From the panel's top-left corner
    };
    for (const Want& want : { Want { "back", { 0, 0, 264, 74 } }, Want { "info", { 10, 10, 254, 28 } }, Want { "pin", { 10, 40, 26, 56 } }, Want { "RidecamGUI_Exit", { 32, 32, 64, 64 } }, Want { "RidecamGUI_Type", { 70, 32, 102, 64 } }, Want { "RidecamGUI_PrevCam", { 108, 32, 140, 64 } }, Want { "RidecamGUI_NextCam", { 146, 32, 178, 64 } }, Want { "RidecamGUI_PrevTrain", { 184, 32, 216, 64 } }, Want { "RidecamGUI_NextTrain", { 222, 32, 254, 64 } } })
    {
        CAPTURE(want.name);
        const auto found = f.panel->find(want.name);
        REQUIRE(found);
        CHECK(found->rect().x0 == panel.x0 + want.rect.x0);
        CHECK(found->rect().y0 == panel.y0 + want.rect.y0);
        CHECK(found->rect().x1 == panel.x0 + want.rect.x1);
        CHECK(found->rect().y1 == panel.y0 + want.rect.y1);
    }
}

TEST_CASE("a ride camera part without a button is an error")
{
    const auto without = rct3::ui::parse_layout(R"({ "park.ride_camera": { "kind": "group", "size": [200, 60], "children": [ { "kind": "label", "name": "info" }, { "kind": "button", "name": "pin" } ] } })", rct3::ui::builtin_layout());
    REQUIRE(without);
    const auto held = build_ride_camera_panel(&*without, nullptr);
    REQUIRE(!held);
    CHECK(held.error() == "park.ride_camera needs a button named RidecamGUI_Exit");
}
