// SPDX-License-Identifier: GPL-3.0-or-later
//
// Crazy golf: players go round a course's holes on foot, a party together. At each hole they walk on to the
// tee, wait for their turn, play one of the hole's plays stroke by stroke, walking after the ball to where each
// stroke left it, and walk off on to the next hole, waiting while another party has it.
#pragma once

#include "core/types.hpp"
#include "math/glm.hpp"
#include "park/track/pieces.hpp"
#include "profiling/profiler.hpp"
#include "simulation/entt.hpp"
#include "units/units.hpp"

#include <optional>
#include <span>
#include <vector>

namespace rct3::simulation
{

    struct SimWorld;

    /// A crazy golf course's holes, in the order they are played, in the park's space.
    struct GolfCourse
    {
        std::vector<rct3::park::track::PieceHole> holes { };
    };

    /// Where a player is on the hole they play.
    enum class GolfPhase : u8
    {
        Paying,     ///< At the entrance, handing over their ticket
        ToHole,     ///< Walking along the course to the hole
        Waiting,    ///< At the hole, while another party plays it
        WalkingOn,  ///< Onto the hole, to its tee
        Turn,       ///< On the tee, while another of their party plays
        Swinging,   ///< Striking their ball where it lies
        Rolling,    ///< Watching it roll
        ToBall,     ///< Walking after it to where it stopped
        WalkingOff, ///< Off the hole, done with it
        Leaving,    ///< Done with the course, on their way to its exit
    };

    /// A guest playing a crazy golf course: on the ride (CycleRide::riders) till they reach its exit. Their walks
    /// are RideWalks; between them they stand.
    struct Golfer
    {
        usize hole = 0;
        GolfPhase phase = GolfPhase::Paying;
        usize play = 0;   ///< Of the hole's plays, the one they make
        usize stroke = 0; ///< Of the play
        units::Seconds in_phase { };
        std::optional<glm::vec3> ball { }; ///< Where their ball is, while it is out
        usize ball_next = 0;               ///< The point of the stroke's roll the ball rolls to now
        entt::entity party = entt::null;   ///< Who they play with: their party, or themselves alone
    };

    /// Guests a course has room for at once: a party of the largest size the tuning plays together on each hole.
    [[nodiscard]] u32 golf_room(std::span<const rct3::park::track::PieceHole> holes);

    /// One tick of the players of every course: they walk, wait, strike and watch their balls roll, and once off the
    /// last hole walk to the exit. Times the phase on `phase`.
    void step_golf(SimWorld* world, std::optional<profiling::Scope>* phase);

} // namespace rct3::simulation
