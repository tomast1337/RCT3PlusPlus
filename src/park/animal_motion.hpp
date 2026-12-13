// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which motion a zoo animal plays, from what it is doing, and when one motion gives way to the next.
//
// Eating, drinking and sleeping start with their own motion once, then loop till the animal is done, then end with
// their own motion once as it gets up. A standing animal now and then plays one of its two idle motions as its
// stand comes round, a sick one walks and stands sick, a clicked one reacts, a pair at play each play their own
// half of the game, one turning on the spot plays the turn it started with till it is done turning, and a predator near its prey
// springs at it once. A change fades over a quarter of a second, except from a start into its loop, which follows on
// at once as the motions are made to meet. A motion the animal lacks is passed over.
#pragma once

#include "core/types.hpp"
#include "ovl/animal/motions.hpp"
#include "park/animal_mesh.hpp"
#include "park/animal_models.hpp"

#include <random>

namespace rct3::park
{

    /// What an animal is doing, as far as its motions show it.
    enum class AnimalActivity : u8
    {
        Standing,
        Walking,
        Running,
        Leaping, ///< Running after its prey, near enough to spring at it once
        Eating,
        Drinking,
        Sleeping,
        PlayingFirst, ///< At play, the half of the pair that started it
        PlayingSecond,
        TurningLeft20, ///< Turning on the spot before it walks off, by the step nearest what is left to turn
        TurningLeft45,
        TurningLeft90,
        TurningRight20,
        TurningRight45,
        TurningRight90,
        HittingToy,      ///< Playing with a toy (simulation/toys.hpp)
        ShowingOffFirst, ///< At a viewing gallery (simulation/show_off.hpp), in its first idle motion
        ShowingOffSecond,
    };

    inline constexpr f32 kAnimalBlendSeconds = 0.25f; ///< A change of motion fades over
    inline constexpr f32 kSickHealth = 0.25f;         ///< Below this health an animal walks and stands sick
    inline constexpr u32 kIdleOdds = 6;               ///< Its stand coming round, an animal plays each idle once in this many

    /// One animal's motion as it plays, in seconds of a clock that runs on.
    struct AnimalMotionState
    {
        ovl::animal::AnimalMotion motion = ovl::animal::AnimalMotion::Stand;
        f32 started = 0;
        ovl::animal::AnimalMotion before = ovl::animal::AnimalMotion::Stand; ///< The motion it fades from
        f32 before_started = 0;
        f32 changed = 0;     ///< When the fade began
        bool fading = false; ///< False for a change that follows on at once
        u32 rounds = 0;      ///< Times the motion has come round
    };

    /// Moves `state` of an animal of `body` on to `now`, doing `doing`; `clicked` when the player just clicked it.
    /// True when a motion started or came round, which is when its sounds play.
    bool step_motion(AnimalMotionState* state, const AnimalBody* body, AnimalActivity doing, bool sick, bool clicked, f32 now, std::minstd_rand* dice);

    /// Sets the motion `placed` is drawn in from `state` at `now`, falling back on standing for a motion the
    /// animal lacks.
    void pose_motion(PlacedAnimal* placed, const AnimalMotionState* state, f32 now);

} // namespace rct3::park
