// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/park_view/camera_recorder.hpp"

#include "core/types.hpp"
#include "ui/desktop.hpp"
#include "ui/game_style.hpp"

#include <array>
#include <cstdint>
#include <doctest/doctest.h>
#include <string>

using namespace rct3;
using namespace rct3::ui;
using namespace rct3::ui::screens::park_view;
namespace units = rct3::units;

namespace
{
    struct Fixture
    {
        StringTable strings;
        Desktop desktop;
        widgets::WindowStyle style = game_skins::window_style(&builtin_palette());
        CameraRecorderWindow* window = nullptr;

        Fixture()
        {
            std::array<std::u16string, static_cast<usize>(RecorderCommand::Count_)> texts;
            texts[static_cast<usize>(RecorderCommand::Record)] = u"Record";
            window = &desktop.root().add<CameraRecorderWindow>("camera_recorder", &style, *build_camera_recorder(&builtin_layout(), &strings), u"Flyby", texts, u"Smooth");
            frame();
        }

        void frame(Point at = { 1, 1 }, bool down = false)
        {
            desktop.layout({ 0, 0, 1280, 720 });
            const KeyboardState keyboard_state;
            desktop.update({ at, down }, &keyboard_state, { .elapsed = units::Seconds { 0 } });
        }

        void click(std::string_view path)
        {
            const auto w = window->content().find(path);
            REQUIRE(w);
            const Point p { (w->rect().x0 + w->rect().x1) / 2, (w->rect().y0 + w->rect().y1) / 2 };
            frame(p, true);
            frame(p, false);
        }
    };
} // namespace

TEST_CASE("the camera recorder plays only a flight picked, and tells its buttons' presses")
{
    Fixture f;
    CHECK(f.window->smoothing());
    CHECK_FALSE(f.window->content().find_as<widgets::Button>(kRecorderButtons[0])->enabled);
    f.click("FlyingCameraDialog_NewRoute");
    CHECK(f.window->take_command() == RecorderCommand::New);
    CHECK_FALSE(f.window->take_command().has_value());
    f.window->set_flights({ u"Over the lake", u"Round the hill" });
    f.window->pick(1);
    f.window->show_name(u"Round the hill");
    f.frame();
    CHECK(f.window->picked() == std::optional<usize>(1));
    CHECK(f.window->name() == u"Round the hill");
    CHECK(f.window->content().find_as<widgets::Button>(kRecorderButtons[0])->enabled);
    f.click("Rct3pp_CameraRecorder_Play");
    CHECK(f.window->take_command() == RecorderCommand::Play);
    f.window->show({ .recording = true });
    CHECK(f.window->content().find_as<widgets::Button>("Rct3pp_CameraRecorder_Record")->kept_down);
    CHECK(f.window->content().find_as<widgets::Button>("Rct3pp_CameraRecorder_Record")->text == u"Record");
    f.click(kRecorderSmoothing);
    CHECK_FALSE(f.window->smoothing());
}

TEST_CASE("a camera recorder part without a widget its window finds is an error")
{
    const auto without = parse_layout(R"({ "park.camera_recorder": { "kind": "group", "size": [300, 200], "children": [ { "kind": "list", "name": "flights" } ] } })", builtin_layout());
    REQUIRE(without);
    const auto built = build_camera_recorder(&*without, nullptr);
    REQUIRE_FALSE(built);
    CHECK(built.error() == "park.camera_recorder needs a button named Rct3pp_CameraRecorder_Play");
}
