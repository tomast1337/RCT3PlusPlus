// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/swinging_part.hpp"

#include "core/types.hpp"
#include "math/portable.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace rct3::simulation
{

    void swing_on(Swing* swing, const SwingingPart* part, const SwingCar* car, f32 seconds)
    {
        constexpr glm::vec3 kUp { 0, 1, 0 };
        constexpr f32 kSteep = 1e-3f;                 // A line this near straight up leaves no level to hang at; it hangs on its car
        constexpr units::Radians kNearRest { 0.01f }; // Swinging slower than kSlow this near rest, or through rest, it stops
        constexpr units::TurnRate kSlow { 0.01f };
        constexpr units::TurnRate kTurning { 1e-3f };                                    // Turning slower than this, its bearing does not hold it back
        constexpr std::array<units::Pace, 3> kStiffer { { { 1 }, { 0.5f }, { 0.1f } } }; // Below each speed its spring holds twice as hard
        const f32 dt = seconds;
        const glm::vec3 gravity = -kUp * units::kGravity.value;
        const glm::vec3 line = glm::normalize(car->axes * part->line);
        const bool held = part->held_at_stops && car->ground == SwingGround::Stop;
        f32& angle = swing->angle.value;
        f32& rate = swing->rate.value;
        const f32 before = angle;

        // At rest it hangs as near straight down as its line lets it, unless sprung to its car.
        glm::vec3 rest = glm::normalize(car->axes * part->up);
        if (const glm::vec3 level = kUp - line * glm::dot(kUp, line); part->spring <= 0 && glm::length(level) > kSteep)
            rest = glm::normalize(level);

        // Moved on as it was turning, its swing dying down and drawn back to rest, and held within its furthest.
        angle = std::remainder(angle + rate * dt, 2 * std::numbers::pi_v<f32>);
        rate *= math::exp(-part->damping.value * dt);
        angle *= math::exp(-part->centring.value * dt);
        if (part->furthest && std::abs(angle) >= part->furthest->value)
        {
            angle = std::copysign(part->furthest->value, angle);
            if (rate * angle > 0)
                rate = 0;
        }
        // Slow near rest, or through it, it stops there; one held only hangs, so stops there whatever its pace.
        if ((std::abs(angle) < kNearRest.value || angle * before <= 0) && (held || std::abs(rate) < kSlow.value))
            angle = rate = 0;

        // One the track turns turns straight on to where its piece sets it, in what time its car has left there; with
        // none left it would turn at once, so a moment is the least it takes (chosen as a guard).
        if (part->turned_by_track)
        {
            constexpr units::Seconds kMoment { 0.01f };
            rate = (car->turn.to.value - angle) / std::max(car->turn.left.value, kMoment.value);
            if (part->fastest)
                rate = std::clamp(rate, -part->fastest->value, part->fastest->value);
            return;
        }

        // Its spring holds harder the slower its car goes, and on a car standing still it holds it at rest once near.
        f32 spring = part->spring;
        for (const units::Pace slower : kStiffer)
            if (car->speed < slower)
                spring *= 2;
        if (car->speed.value == 0 && std::abs(angle) < kNearRest.value)
            angle = 0;

        // Then turned by what it feels at the end of its arm, the harder for the parts hung on it: gravity, less the
        // share of the car's acceleration it feels, along the way it swings, and its spring; slowed while it turns by
        // its bearing's friction under its weight, which stops it dead rather than turning it back. One held only
        // hangs, feeling neither.
        const glm::vec3 hang = glm::mat3(math::rotation(angle, line)) * -rest;
        const glm::vec3 felt = gravity - (held ? 0.0f : part->pull.value) * car->acceleration;
        const f32 reach = part->arm.value * part->load;
        const f32 slowed = held || std::abs(rate) <= kTurning.value ? 0.0f : part->friction * std::max(glm::dot(gravity, hang), 0.0f) * reach * dt;
        const f32 was = rate;
        rate += (glm::dot(felt, glm::cross(line, hang)) * reach - std::copysign(angle * angle * spring, angle)) * dt;
        if (slowed > 0)
            rate = (rate - std::copysign(slowed, was)) * was > 0 ? rate - std::copysign(slowed, was) : 0.0f;
        if (part->fastest)
            rate = std::clamp(rate, -part->fastest->value, part->fastest->value);
    }

} // namespace rct3::simulation
