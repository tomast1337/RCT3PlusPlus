// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/animal_motion.hpp"

#include "core/types.hpp"

#include <doctest/doctest.h>

using namespace rct3::park;
using rct3::ovl::animal::AnimalMotion;

namespace
{

    /// A body whose motions last as long as given, and lacks every other.
    AnimalBody lasting(std::initializer_list<std::pair<AnimalMotion, f32>> motions)
    {
        AnimalBody body;
        body.motions.resize(static_cast<usize>(AnimalMotion::TurnRight90) + 1);
        for (const auto& [motion, seconds] : motions)
            body.motions[static_cast<usize>(motion)] = AnimalClip { .seconds = seconds, .frames = 2 };
        return body;
    }

} // namespace

TEST_CASE("eating starts, loops and ends with its own motions, the end played out before walking off")
{
    const AnimalBody body = lasting({ { AnimalMotion::Stand, 1 }, { AnimalMotion::Walk, 1 }, { AnimalMotion::EatIn, 0.5f }, { AnimalMotion::EatLoop, 1 }, { AnimalMotion::EatOut, 0.5f } });
    std::minstd_rand dice(1);
    AnimalMotionState state;
    const auto step = [&](AnimalActivity doing, f32 now) {
        (void)step_motion(&state, &body, doing, false, false, now, &dice);
        return state.motion;
    };
    CHECK(step(AnimalActivity::Eating, 0) == AnimalMotion::EatIn);
    CHECK(state.fading);
    CHECK(step(AnimalActivity::Eating, 0.3f) == AnimalMotion::EatIn);
    CHECK(step(AnimalActivity::Eating, 0.6f) == AnimalMotion::EatLoop);
    CHECK_FALSE(state.fading); // Follows on at once
    CHECK(step(AnimalActivity::Eating, 2.5f) == AnimalMotion::EatLoop);
    CHECK(step(AnimalActivity::Standing, 3) == AnimalMotion::EatOut);
    CHECK(step(AnimalActivity::Walking, 3.3f) == AnimalMotion::EatOut);
    CHECK(step(AnimalActivity::Walking, 3.6f) == AnimalMotion::Walk);
}

TEST_CASE("a motion the animal lacks is passed over")
{
    const AnimalBody body = lasting({ { AnimalMotion::Stand, 1 }, { AnimalMotion::Walk, 1 }, { AnimalMotion::SleepLoop, 2 } });
    std::minstd_rand dice(1);
    AnimalMotionState state;
    (void)step_motion(&state, &body, AnimalActivity::Sleeping, false, false, 0, &dice);
    CHECK(state.motion == AnimalMotion::SleepLoop);
    (void)step_motion(&state, &body, AnimalActivity::Walking, true, false, 1, &dice);
    CHECK(state.motion == AnimalMotion::Walk); // No end to sleeping, no sick walk
    (void)step_motion(&state, &body, AnimalActivity::Walking, false, true, 2, &dice);
    CHECK(state.motion == AnimalMotion::Walk); // No reaction to a click
}

TEST_CASE("a sick animal stands sick, and a clicked one reacts, then goes back")
{
    const AnimalBody body = lasting({ { AnimalMotion::Stand, 1 }, { AnimalMotion::StandSick, 1 }, { AnimalMotion::ClickReaction, 1.5f } });
    std::minstd_rand dice(1);
    AnimalMotionState state;
    (void)step_motion(&state, &body, AnimalActivity::Standing, true, false, 0, &dice);
    CHECK(state.motion == AnimalMotion::StandSick);
    CHECK(step_motion(&state, &body, AnimalActivity::Standing, true, true, 0.5f, &dice));
    CHECK(state.motion == AnimalMotion::ClickReaction);
    (void)step_motion(&state, &body, AnimalActivity::Standing, true, false, 1.5f, &dice);
    CHECK(state.motion == AnimalMotion::ClickReaction);
    (void)step_motion(&state, &body, AnimalActivity::Standing, true, false, 2.1f, &dice);
    CHECK(state.motion == AnimalMotion::StandSick);
}

TEST_CASE("a standing animal plays each idle about once in six of its stands, and its stand again otherwise")
{
    const AnimalBody body = lasting({ { AnimalMotion::Stand, 1 }, { AnimalMotion::Idle1, 1 }, { AnimalMotion::Idle2, 1 } });
    std::minstd_rand dice(7);
    AnimalMotionState state;
    i32 stands = 0, first = 0, second = 0;
    for (i32 i = 1; i <= 6000; ++i)
    {
        const AnimalMotion was = state.motion;
        CHECK(step_motion(&state, &body, AnimalActivity::Standing, false, false, static_cast<f32>(i) * 1.5f, &dice));
        if (was != AnimalMotion::Stand)
            continue;
        ++stands;
        first += state.motion == AnimalMotion::Idle1;
        second += state.motion == AnimalMotion::Idle2;
    }
    CHECK(static_cast<f32>(first) / static_cast<f32>(stands) == doctest::Approx(1.0f / 6).epsilon(0.2));
    CHECK(static_cast<f32>(second) / static_cast<f32>(stands) == doctest::Approx(1.0f / 6).epsilon(0.2));
}

TEST_CASE("a change of motion is drawn fading from the one before")
{
    const AnimalBody body = lasting({ { AnimalMotion::Stand, 1 }, { AnimalMotion::Walk, 1 } });
    std::minstd_rand dice(1);
    AnimalMotionState state;
    (void)step_motion(&state, &body, AnimalActivity::Walking, false, false, 10, &dice);
    PlacedAnimal placed { .body = &body };
    pose_motion(&placed, &state, 10 + kAnimalBlendSeconds / 2);
    CHECK(placed.motion == AnimalMotion::Walk);
    CHECK(placed.from == AnimalMotion::Stand);
    CHECK(placed.time.value == doctest::Approx(kAnimalBlendSeconds / 2));
    CHECK(placed.from_time.value == doctest::Approx(10 + kAnimalBlendSeconds / 2));
    CHECK(placed.blend == doctest::Approx(0.5f));
    pose_motion(&placed, &state, 11);
    CHECK(placed.blend == 1.0f);
}

TEST_CASE("a turn on the spot plays the step it began with till the turning ends, or stands for an animal without it")
{
    const AnimalBody body = lasting({ { AnimalMotion::Stand, 1 }, { AnimalMotion::Walk, 1 }, { AnimalMotion::TurnLeft90, 0.8f } });
    std::minstd_rand dice(1);
    AnimalMotionState state;
    const auto step = [&](AnimalActivity doing, f32 now) {
        (void)step_motion(&state, &body, doing, false, false, now, &dice);
        return state.motion;
    };
    CHECK(step(AnimalActivity::TurningLeft90, 0) == AnimalMotion::TurnLeft90);
    CHECK(step(AnimalActivity::TurningLeft20, 0.5f) == AnimalMotion::TurnLeft90); // Less left to turn, same step
    CHECK(step(AnimalActivity::Walking, 1) == AnimalMotion::Walk);
    CHECK(step(AnimalActivity::TurningRight45, 2) == AnimalMotion::Stand);
}

TEST_CASE("a predator near its prey springs at it once, then runs on")
{
    const AnimalBody body = lasting({ { AnimalMotion::Stand, 1 }, { AnimalMotion::Run, 0.5f }, { AnimalMotion::Leap, 0.6f } });
    std::minstd_rand dice(1);
    AnimalMotionState state;
    const auto step = [&](AnimalActivity doing, f32 now) {
        (void)step_motion(&state, &body, doing, false, false, now, &dice);
        return state.motion;
    };
    CHECK(step(AnimalActivity::Running, 0) == AnimalMotion::Run);
    CHECK(step(AnimalActivity::Leaping, 1) == AnimalMotion::Leap);
    CHECK(step(AnimalActivity::Leaping, 1.4f) == AnimalMotion::Leap);
    CHECK(step(AnimalActivity::Leaping, 1.7f) == AnimalMotion::Run);
    CHECK(step(AnimalActivity::Leaping, 3) == AnimalMotion::Run);
    const AnimalBody no_leap = lasting({ { AnimalMotion::Stand, 1 }, { AnimalMotion::Run, 0.5f } });
    AnimalMotionState other;
    (void)step_motion(&other, &no_leap, AnimalActivity::Leaping, false, false, 0, &dice);
    CHECK(other.motion == AnimalMotion::Run);
}
