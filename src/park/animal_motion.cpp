// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/animal_motion.hpp"

#include "core/types.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <utility>

namespace rct3::park
{

    namespace
    {
        using ovl::animal::AnimalMotion;

        /// A motion played as a start, a loop and an end.
        struct MotionThread
        {
            AnimalActivity doing;
            AnimalMotion in, loop, out;
        };
        constexpr std::array kThreads {
            MotionThread { AnimalActivity::Eating, AnimalMotion::EatIn, AnimalMotion::EatLoop, AnimalMotion::EatOut },
            MotionThread { AnimalActivity::Drinking, AnimalMotion::DrinkIn, AnimalMotion::DrinkLoop, AnimalMotion::DrinkOut },
            MotionThread { AnimalActivity::Sleeping, AnimalMotion::SleepIn, AnimalMotion::SleepLoop, AnimalMotion::SleepOut },
        };
    } // namespace

    bool step_motion(AnimalMotionState* state, const AnimalBody* body, AnimalActivity doing, bool sick, bool clicked, f32 now, std::minstd_rand* dice)
    {
        const auto has = [&](AnimalMotion m) { return motion_seconds(body, m) > 0; };
        const auto thread_of = [](AnimalActivity d) { return std::ranges::find(kThreads, d, &MotionThread::doing); };
        // The motion `d` starts with.
        const auto start_of = [&](AnimalActivity d) {
            using enum AnimalActivity;
            switch (d)
            {
                case Walking:
                    return sick && has(AnimalMotion::WalkSick) ? AnimalMotion::WalkSick : AnimalMotion::Walk;
                case Leaping:
                    if (has(AnimalMotion::Leap))
                        return AnimalMotion::Leap;
                    [[fallthrough]];
                case Running:
                    return has(AnimalMotion::Run) ? AnimalMotion::Run : AnimalMotion::Walk;
                case Eating:
                case Drinking:
                case Sleeping:
                    return has(thread_of(d)->in) ? thread_of(d)->in : thread_of(d)->loop;
                case PlayingFirst:
                    return AnimalMotion::InteractionA;
                case PlayingSecond:
                    return AnimalMotion::InteractionB;
                case HittingToy:
                    return has(AnimalMotion::HitObject) ? AnimalMotion::HitObject : AnimalMotion::InteractionA;
                case ShowingOffFirst:
                    return AnimalMotion::Idle1;
                case ShowingOffSecond:
                    return AnimalMotion::Idle2;
                case TurningLeft20:
                case TurningLeft45:
                case TurningLeft90:
                case TurningRight20:
                case TurningRight45:
                case TurningRight90:
                {
                    const auto turn = static_cast<AnimalMotion>(std::to_underlying(AnimalMotion::TurnLeft20) + (std::to_underlying(d) - std::to_underlying(TurningLeft20)));
                    if (has(turn))
                        return turn;
                    break;
                }
                case Standing:
                    break;
            }
            return sick && has(AnimalMotion::StandSick) ? AnimalMotion::StandSick : AnimalMotion::Stand;
        };
        bool cue = false;
        const auto change = [&](AnimalMotion next, bool fade) {
            state->before = state->motion;
            state->before_started = state->started;
            state->motion = next;
            state->started = now;
            state->changed = now;
            state->fading = fade;
            state->rounds = 0;
            cue = true;
        };

        const f32 length = motion_seconds(body, state->motion);
        const f32 into = now - state->started;
        const bool done = length <= 0 || into >= length; // For a motion played once
        if (length > 0 && into >= length * static_cast<f32>(state->rounds + 1))
        {
            state->rounds = static_cast<u32>(into / length);
            cue = true;
        }
        const AnimalMotion now_motion = state->motion;
        const auto thread = std::ranges::find_if(kThreads, [&](const MotionThread& t) { return now_motion == t.in || now_motion == t.loop || now_motion == t.out; });
        if (clicked && has(AnimalMotion::ClickReaction))
            change(AnimalMotion::ClickReaction, true);
        else if (now_motion == AnimalMotion::ClickReaction)
        {
            if (done)
                change(start_of(doing), true);
        }
        else if (thread != kThreads.end())
        {
            // Into the loop once started; out of it, and getting up, once done with it.
            const bool going_on = doing == thread->doing;
            if (now_motion == thread->in && going_on && done)
                change(thread->loop, false);
            else if (now_motion != thread->out && !going_on)
                change(has(thread->out) ? thread->out : start_of(doing), true);
            else if (now_motion == thread->out && done)
                change(start_of(doing), true);
        }
        else if (now_motion == AnimalMotion::Idle1 || now_motion == AnimalMotion::Idle2)
        {
            if (doing != AnimalActivity::Standing || done)
                change(start_of(doing), true);
        }
        else if (now_motion == AnimalMotion::Leap)
        {
            if (done)
                change(start_of(doing == AnimalActivity::Leaping ? AnimalActivity::Running : doing), true);
        }
        else if (doing == AnimalActivity::Leaping && state->before == AnimalMotion::Leap)
        {
            // Sprung once this chase; it runs on.
        }
        else if (now_motion >= AnimalMotion::TurnLeft20 && doing >= AnimalActivity::TurningLeft20)
        {
            // The step it began turning with plays on, round again if need be, till it faces its way.
        }
        else if (now_motion != start_of(doing))
            change(start_of(doing), true);
        else if (doing == AnimalActivity::Standing && cue)
        {
            // Its stand come round, now and then an idle instead.
            const u32 roll = std::uniform_int_distribution<u32>(0, kIdleOdds - 1)(*dice);
            const std::optional<AnimalMotion> idle = roll == 0 ? std::optional(AnimalMotion::Idle2) : roll == 1 ? std::optional(AnimalMotion::Idle1) : std::nullopt;
            if (idle && has(*idle))
                change(*idle, true);
        }
        return cue;
    }

    void pose_motion(PlacedAnimal* placed, const AnimalMotionState* state, f32 now)
    {
        const AnimalBody& body = *placed->body;
        const auto shown = [&](AnimalMotion m) {
            if (motion_seconds(&body, m) > 0)
                return m;
            return motion_seconds(&body, AnimalMotion::Stand) > 0 ? AnimalMotion::Stand : AnimalMotion::Idle1;
        };
        placed->motion = shown(state->motion);
        placed->time = units::Seconds { now - state->started };
        placed->from = shown(state->before);
        placed->from_time = units::Seconds { now - state->before_started };
        placed->blend = state->fading ? std::clamp((now - state->changed) / kAnimalBlendSeconds, 0.0f, 1.0f) : 1.0f;
    }

} // namespace rct3::park
