// SPDX-License-Identifier: GPL-3.0-or-later
//
// The looks of a ride's fence and doors, picked in the round panel at the bottom left (the placing panel) while the
// ride's window stays open at the bottom right, the button that opened it held down. The fence button opens it on
// the fence: the fence alone turning on its disc, the fences the park offers in rows beside it, the ride's own held
// down. A press on one fences the ride with it at once, in the colours it had; the paint tab repaints it, and its
// doors with it, as they take the fence's colours. The entrance and exit buttons open it on that door, the themes'
// doors to pick from, and start placing one; a pick gives the ride's doors of that kind the new look at once, and the
// ones placed after it. Pressing the held button again puts the panel away, as does the window going.
//
// On all three, a tab brings the ride's window to its view page and two set how the ground is levelled for what is
// placed next, smoothly or sharply, at most one lit: the mode the ride placing panel shares.
#pragma once

#include "core/types.hpp"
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

    /// What of a ride the panel shows the looks of.
    enum class LookOf : u8
    {
        Fence,
        Entrance,
        Exit,
    };

    struct RideLooks
    {
        std::optional<save::model::RideIndex> ride; ///< The ride whose looks the panel is out for
        LookOf of = LookOf::Fence;
        std::string shown;                    ///< What the panel was last set up with, empty while it is not ours
        save::model::RideColours painted { }; ///< The colours its view was last drawn in
    };

    /// Keeps the panel in step with the ride and takes the player's picks; before the ride placing's own update,
    /// which lends it the panel during the door steps.
    void update_ride_looks(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets);

} // namespace rct3::scene
