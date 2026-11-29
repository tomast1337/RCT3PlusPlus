// SPDX-License-Identifier: GPL-3.0-or-later
//
// The looks of a ride's fence and doors, picked in the round panel at the bottom left (the placing panel). The ride
// window's fence button puts the window away and opens it on the fence: the fence alone turning on its disc, the
// fences the park offers in rows beside it, the ride's own held down. A press on one fences the ride with it at once,
// in the colours it had; the paint tab repaints it, and its doors with it, as they take the fence's colours.
// While an entrance or an exit is placed, the same panel shows that door and the theme's doors to pick from: a pick
// gives the ride's doors of that kind the new look at once, and the ones placed after it.
//
// On both, a tab goes back to the ride's window and two set how the ground is levelled for what is placed next,
// smoothly or sharply, at most one lit: the mode the ride placing panel shares.
#pragma once

#include "render/device.hpp"
#include "save/model/rides.hpp"

#include <optional>
#include <string>

namespace rct3::ui
{
    struct InterfaceAssets;
}

namespace rct3::scene
{

    namespace park
    {
        struct ParkScene;
    }

    struct RideLooks
    {
        std::optional<save::model::RideIndex> fence; ///< The ride whose fence the panel is out for
        std::string shown;                           ///< What the panel was last set up with, empty while it is not ours
        save::model::RideColours painted { };        ///< The colours its view was last drawn in
    };

    /// Keeps the panel in step with the ride and takes the player's picks; before the ride placing's own update,
    /// which lends it the panel during the door steps.
    void update_ride_looks(render::Device& device, park::ParkScene& scene, const ui::InterfaceAssets& assets);

} // namespace rct3::scene
