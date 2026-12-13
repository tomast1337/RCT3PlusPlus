// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Animals showing off to the guests at a viewing gallery.
//
// Now and then an open gallery with fewer than two animals showing off at it calls an animal standing about in its
// enclosure that wants for nothing. The animal walks to a spot inside the fence in front of the gallery, one of two
// side by side, turns to face the windows, plays one of its idle motions there for a while, and goes about its day.
// An animal called off to anything else, or a gallery gone, ends the show.

#include "core/types.hpp"
#include "simulation/animals.hpp"
#include "simulation/entt.hpp"
#include "simulation/sim_world.hpp"
#include "units/units.hpp"

#include <glm/glm.hpp>

namespace rct3::simulation
{

    /// An animal off to show off at a gallery, beside its Animal.
    struct ShowingOff
    {
        entt::entity gallery = entt::null;
        u8 place = 0;               ///< Of the gallery's two spots
        glm::vec3 spot { 0.0f };    ///< Where it shows off, inside the fence in front of the gallery
        bool there = false;         ///< Showing off at the spot, rather than on its way
        bool second_motion = false; ///< Plays its second idle motion rather than its first
    };

    /// Values for showing off. The chance a call takes and the two spots by a gallery follow the original game's; the
    /// rest are chosen by eye.
    struct ShowOffRates
    {
        units::Seconds calls { 5 };   ///< Between a gallery's calls
        units::Share chance { 0.3f }; ///< That a call brings an animal over
        units::Seconds show { 8 };    ///< At the spot, showing off
        units::Tiles inside { 1.5f }; ///< Of the spot, from the middle of the gallery's path tile, out through the window
        units::Tiles apart { 0.35f }; ///< Of each of the two spots, to the side of the window's line
    };

    inline constexpr ShowOffRates kShowOffRates { };

    /// Moves animals showing off on by `dt` over `ground`, and has each open gallery call animals over now and then.
    void step_show_off(SimWorld* world, const AnimalGround* ground, units::Seconds dt);

} // namespace rct3::simulation
