// SPDX-License-Identifier: GPL-3.0-or-later
//
// Wild birds: scenery that comes and goes. They have no needs, nothing to buy and no place among the zoo
// animals; they are only there to be looked at.
//
// Ducks come in flocks. A flock flies across the park from far out on one side to far out on the other, in a V
// behind its leader. When the leader passes over a lake (not a pool) the flock comes down on it and paddles
// about, each duck keeping near the leader, the leader wandering a few steps at a time and only ever over
// water. After a while the flock takes off and goes on to the far side. A flock that crosses no lake just flies
// over. Guests do not bother ducks.
//
// Gulls come one at a time, more often the more litter lies about. A gull flies in from beyond the park; if
// there is litter it may come down beside a piece, stand there a while and go, perhaps to another piece, and
// otherwise it flies across and out of the park again. A gull leaves when a guest comes close.
//
// How often, how many, how fast and how long are in the wild life rates (simulation/wild_life.json), which a
// player may override.
//
// Birds are drawn with a Pose and a WildBird. Nothing about them is kept in a saved park: new ones come
// as time goes by.
#pragma once

#include "core/types.hpp"
#include "random/generator.hpp"
#include "simulation/bird_rates.hpp"
#include "simulation/components.hpp"
#include "simulation/entt.hpp"
#include "simulation/sim_world.hpp"
#include "units/units.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>

namespace rct3::simulation
{

    enum class BirdKind : u8
    {
        Duck,
        Gull,
    };

    enum class BirdJob : u8
    {
        Flying,    ///< In the air, on the way to `goal`
        Landing,   ///< Coming down from `from` onto `goal`
        Resting,   ///< On the water or the ground at `goal`: a duck paddles about, a gull stands
        TakingOff, ///< Rising from `from`, headed for `goal`
    };

    /// A wild bird.
    struct WildBird
    {
        BirdKind kind = BirdKind::Duck;
        u8 palette = 0; ///< Which of its picture's colourings it wears, 0..3
        BirdJob job = BirdJob::Flying;
        glm::vec3 goal { 0.0f }; ///< Where it is headed now: its flock's goal in the air, the spot it paddles or stands at
        glm::vec3 from { 0.0f }; ///< Where a landing or take-off began
        glm::vec3 away { 0.0f }; ///< Duck: the point out of the park its flock makes for when it leaves
        /// The bird it follows: the one that picks where its flock goes. A leader, or a bird alone, is its own.
        entt::entity leader = entt::null;
        glm::vec2 slot { 0.0f }; ///< Where it flies in its flock, sideways and behind its leader
        units::Seconds busy { }; ///< In a landing or take-off, how long it has been at it; resting, how long is left
        bool leaving = false;    ///< Flying out of the park, not to land
        u8 visits = 0;           ///< Gull: pieces of litter it has come down at; duck: lakes it has come down on
    };

    /// What the birds fly and swim over, and where the park ends.
    struct BirdGround
    {
        std::function<f32(glm::vec2)> height;                                     ///< Of the ground, at a point across the park
        std::function<std::optional<f32>(glm::vec2)> water;                       ///< The height of the water's surface at a point, none on land
        std::function<std::optional<glm::vec2>(random::RandomState&)> water_spot; ///< A point picked at random over water; none without water
        glm::vec2 low { 0.0f };                                                   ///< The park's least corner across the park
        glm::vec2 high { 0.0f };                                                  ///< And its greatest
    };

    /// How birds come and go, in the registry's context so a park can change them. Looks only: its dice are of the
    /// stream for effects and never draw on the guests'.
    struct WildBirds
    {
        random::RandomState dice;
        units::Seconds duck_in { 20 }; ///< Till the next flock of ducks comes in by itself
        units::Seconds gull_in { 60 }; ///< Till the next gull does
        bool automatic = true;         ///< Whether birds come by themselves
    };

    /// A flock of `count` ducks coming in from beyond the park for some water, the first the leader. None when the
    /// park has no water. Returns how many.
    usize add_ducks(SimWorld* world, const BirdGround* ground, usize count);

    /// `count` gulls coming in from beyond the park, together. Returns how many.
    usize add_gulls(SimWorld* world, const BirdGround* ground, usize count);

    /// Takes every wild bird out of the park. Returns how many.
    usize remove_wild_birds(SimWorld* world);

    /// Moves the birds on by `dt`, and lets new ones come when it is time.
    void step_wild_birds(SimWorld* world, const BirdGround* ground, units::Seconds dt);

} // namespace rct3::simulation
