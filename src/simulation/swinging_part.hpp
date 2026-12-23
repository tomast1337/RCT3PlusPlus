// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// A ride car's part that swings on it, such as a suspended coaster's car under its bogie, a bobsleigh's body or a
// chairlift's seat. It hangs from a pivot and swings about a line through it as a weight on an arm: gravity pulls it
// down, and the car's turning and speeding up and slowing throw it the other way, as much as its car file says it
// feels them. Its swing dies down, it is drawn back to rest, a bearing's friction slows it, and it may be held to a
// furthest angle and a fastest turn. Swinging slowly near rest it stops there. A spring holding it to its car holds
// harder the slower the car goes. Some cars' parts only hang on a lift chain, on brakes and at a station: the car's
// motion does not swing them there. On some rides the track turns the part instead, piece by piece, to where the
// player set it on each.

#include "core/types.hpp"
#include "math/glm.hpp"
#include "units/units.hpp"

#include <cstdint>
#include <optional>

namespace rct3::simulation
{

    /// How a car's part swings on it, as its car file has it. Directions are in the car's own space: +Z ahead, +Y up.
    struct SwingingPart
    {
        glm::vec3 line { 0, 0, 1 }; ///< Through its pivot, that it swings about, a unit vector
        /// Its up where it is sprung to rest on the car rather than hanging level, a unit vector.
        glm::vec3 up { 0, 1, 0 };
        units::Distance arm { 1 }; ///< From its pivot to the weight that swings it
        /// Its own weight and that of the parts hung on it, over its own: they swing with it but only it turns on its
        /// bearing, so the car's motion swings it this much harder.
        f32 load = 1;
        units::PerSecond damping { };  ///< How fast its swing dies down
        units::PerSecond centring { }; ///< How fast it is drawn back to rest
        units::Share pull { };         ///< Of the car's acceleration, the share it feels
        /// Its spring's strength over its own weight: held to rest on the car by this times the angle squared. With
        /// none it hangs level at rest, its up as near the world's as its line lets it.
        f32 spring = 0;
        f32 friction = 0;                           ///< Of the weight on its bearing, the share holding it back as it turns
        std::optional<units::TurnRate> fastest { }; ///< The fastest it turns, where it is held to one
        std::optional<units::Radians> furthest { }; ///< The furthest it swings from rest, where it is held to that
        bool held_at_stops = false;                 ///< It only hangs on a lift chain, on brakes and at a station
        /// Its car's ride lets the player set how far the cars turn on each piece: the track turns it there, as
        /// SwingCar::turn says, in place of its weight and its car's motion, and it rests as it sits on its car.
        bool turned_by_track = false;
    };

    /// Where a swinging part is now: its angle from rest, turned as glm::rotate turns about its line, and how fast
    /// that changes.
    struct Swing
    {
        units::Radians angle { };
        units::TurnRate rate { };
        units::Radians was { }; ///< Its angle when the last step of the simulation began, for drawing between steps
    };

    /// What a swinging part's car is on.
    enum class SwingGround : u8
    {
        Track,
        Stop, ///< A lift chain, brakes or a station
    };

    /// Where the track turns a part it turns: on to `to` by the time its car leaves the piece it is on, `left` from
    /// now at the car's speed.
    struct TrackTurn
    {
        units::Radians to { };
        units::Seconds left { };
    };

    /// What moves a swinging part's car: its axes in the world (columns: the car's +X, up and ahead), how hard it
    /// speeds up (world, m/s²), how fast it goes either way, and what it is on.
    struct SwingCar
    {
        glm::mat3 axes { 1.0f };
        glm::vec3 acceleration { };
        units::Pace speed { };
        SwingGround ground = SwingGround::Track;
        TrackTurn turn { }; ///< Of a part SwingingPart::turned_by_track
    };

    /// Steps `swing` of `part` on by `seconds`, on `car`.
    void swing_on(Swing* swing, const SwingingPart* part, const SwingCar* car, f32 seconds);

} // namespace rct3::simulation
