// SPDX-License-Identifier: GPL-3.0-or-later
//
// The cars of a crashed train, thrown off the track. Each car flies on from where it left the track, falling and
// tumbling as it goes, in one of two ways. As a body (physics/), it hits the ground and what stands in the park,
// rolls, slides and comes to rest, and blows up once it has lain still a moment or tumbled a while. On the simple
// arc, it bounces off the ground the first time it lands and blows up the next, or as soon as it hits something
// standing in the park, or once it has been flying a while. Blown up, it burns where it lies for a while and is
// then gone.
//
// Kept free of the registry: the ground and what stands on it come in as functions, so it can be tested on
// made-up land. Positions are the park's world x, y (up) and z; units are metres and seconds.
#pragma once

#include "core/types.hpp"
#include "math/glm.hpp"
#include "physics/body.hpp"
#include "physics/world.hpp"
#include "units/units.hpp"

#include <cstdint>
#include <functional>
#include <optional>

namespace rct3::simulation
{

    enum class WreckState : u8
    {
        Flying,
        Burning, ///< Blown up, lying where it came down
        Gone,
    };

    /// What became of a wreck over a step, the last thing that did when several did.
    enum class WreckEvent : u8
    {
        None,
        Bounced,
        BlewUp,
        Vanished,
    };

    inline constexpr units::Seconds kWreckFlightMost { 7 }; ///< A wreck on the simple arc flies at most this before it blows up in the air
    inline constexpr units::Seconds kWreckBurns { 6 };      ///< A wreck burns where it lies this long before it is gone

    struct Wreck
    {
        glm::vec3 at { };
        glm::vec3 from { }; ///< Where it left the track
        glm::vec3 velocity { };
        glm::vec3 spin { };              ///< Its tumble: the axis, as long as the radians a second
        glm::quat turned { 1, 0, 0, 0 }; ///< From how it sat on the track
        i32 landings = 0;                ///< Times it has come down on the ground
        units::Seconds flying { };       ///< Since it was thrown
        units::Seconds burnt { };        ///< Since it blew up
        WreckState state = WreckState::Flying;
        bool ghost = false; ///< Of a test train shown while the track is built: blowing up, it hurts no one
        /// Tumbling as a body, `at`, `velocity` and `turned` following it; none on the simple arc
        std::optional<physics::Body> body { };
        physics::Frame start { };            ///< Where its body was as it left the track
        std::optional<glm::vec3> splash { }; ///< Where its body came down in water, once it has
    };

    /// What a wreck flies through.
    struct WreckSurroundings
    {
        std::function<f32(glm::vec2)> ground { };  ///< The ground's height under a point x, z; flat at 0 when not given
        std::function<bool(glm::vec3)> struck { }; ///< Whether something standing in the park is at a point
        /// What a body meets: the ground's triangles and those of what stands in the park, and water; flat ground at
        /// 0 when no ground is given
        physics::Surroundings bodies { };
    };

    /// Moves `wreck` on by `seconds` through `around`.
    WreckEvent fly(Wreck* wreck, f32 seconds, const WreckSurroundings* around);

    /// Where a car that sat at `place` as it left the track is drawn as `wreck`: `share` of the way from where its
    /// body was before it was last moved on to where it is now. Nowhere once it is gone.
    [[nodiscard]] glm::mat4 wrecked(const Wreck* wreck, const glm::mat4* place, f32 share);

    /// How the ground given by `ground` (see WreckSurroundings) rises at `at`: its rise over run along x and z,
    /// pointing uphill; a cliff on one side of it is left out. Flat when no ground is given.
    [[nodiscard]] glm::vec2 slope(const std::function<f32(glm::vec2)>& ground, glm::vec2 at);

} // namespace rct3::simulation
