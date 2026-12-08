// SPDX-License-Identifier: GPL-3.0-or-later
//
// The steps a park frame runs, called in order by update_park_scene (scene/park/scene.hpp) and grouped here
// by the part of the frame they belong to, and the helpers more than one of them shares. Each step takes only
// what it reads and changes; what one step finds for a later one comes back as its result.
#pragma once

#include "core/types.hpp"
#include "render/device.hpp"
#include "scene/park/scene.hpp"
#include "ui/interface_assets.hpp"
#include "units/units.hpp"

namespace rct3::scene::park::frame
{

    // Shared helpers.

    /// Whether a tool's panel is out at the bottom of the screen. A ride's doors are placed with none.
    [[nodiscard]] bool tool_panel_out(const ParkScene* scene);

    /// Puts the window of a ride, a stall, a person or a piece of scenery away.
    void hide_info(ParkScene* scene);

    /// One panel at a time at the bottom of the screen: puts the tool out away, with its panel. A ride's doors
    /// being placed stay out with `keep_doors`.
    void put_tools_away(ParkScene* scene, bool keep_doors = false);

    // Input.

    /// `given` with the commands dropped that would start something a tutorial step did not ask for; moving the
    /// camera, pausing, closing and leaving stay.
    [[nodiscard]] ParkInput tutorial_input(const ParkInput* given);

    /// Builds what has gone stale before anything reads it and lays the interface out over the screen. Returns the
    /// device pixels to each interface unit.
    [[nodiscard]] f32 lay_out_interface(render::Device* device, ParkScene* scene, ui::InterfaceAssets* assets);

    /// Lets Escape close what is on top. Returns the keys left for the interface.
    [[nodiscard]] ui::KeyboardState take_escape(ParkScene* scene, const ui::InterfaceAssets* assets, const ui::KeyboardState* keyboard);

    /// The pointer in interface units, and whether the interface took it.
    struct InterfacePointer
    {
        ui::PointerState pointer { };
        bool over_interface = false;
    };

    /// Runs the interface for the frame, and the tutorial's guide over it.
    [[nodiscard]] InterfacePointer update_interface(render::Device* device, ParkScene* scene, ui::InterfaceAssets* assets, const config::game::GameOptions* options, const ParkInput* input, const ui::KeyboardState* keys, f32 scale, units::Seconds elapsed);

    /// While riding along: the pointer looks round from the seat, or aims and fires the DartCam.
    void ride_along_input(ParkScene* scene, ui::InterfaceAssets* assets, const config::game::GameOptions* options, const ParkInput* input, f32 scale, bool over_interface, units::Seconds elapsed);

    /// Moves the darts fired on, and puts the loose animals they strike to sleep.
    void fly_darts(ParkScene* scene, units::Seconds elapsed);

    /// Moves the camera by the frame's input, unless riding along.
    void move_view(ParkScene* scene, const ParkInput* input, bool over, const config::game::GameOptions* options, units::Seconds elapsed);

    /// The game's commands bound to keys: pausing and the ride camera's.
    void play_commands(ParkScene* scene, ui::InterfaceAssets* assets, const ParkInput* input);

} // namespace rct3::scene::park::frame
