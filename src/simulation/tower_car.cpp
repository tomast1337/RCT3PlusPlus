// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/tower_car.hpp"

#include "core/types.hpp"
#include "simulation/coaster.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <cmath>

namespace rct3::simulation
{

    namespace
    {
        constexpr units::Seconds kStep { 0.05f }; ///< A part step
        /// Off where it set off, the car speeds up from its crawl in step with how far it has come, by the ride's speed
        /// over this far. Measured: two towers' cars in a saved park, of 4 and 1 m/s, each speed up by the same share of
        /// their speed every second, about a quarter of the ride's speed a metre; their runs so timed come within 3 s
        /// of the park's 48 s and 13 s.
        constexpr units::Distance kEase { 4 };
        /// It crawls at this share of the ride's speed, and no slower than kCrawlLeast, setting off and coming in.
        /// Approximation: in the same park the 4 m/s tower's car sets off at 0.8 m/s, the 1 m/s one's at 0.25 to 0.5.
        constexpr f32 kCrawlShare = 0.2f;
        constexpr units::Pace kCrawlLeast { 0.25f };
        /// Coming in, it is slowed to its crawl by. Approximation: the 1 m/s car there is down to its crawl in a few
        /// tenths of a second.
        constexpr units::Acceleration kBrake { 3 };
    } // namespace

    bool drive_up_and_down(Coaster* c, f32 seconds)
    {
        const f32 full = c->fixed_speed.value_or(c->lift_speed);
        const f32 crawl = std::min(std::max(kCrawlShare * full, kCrawlLeast.value), full);
        const f32 top = std::max(c->length() - c->top_short.value, c->start);
        for (f32 done = 0; seconds - done > 1e-6f;)
        {
            const f32 dt = std::min(seconds - done, kStep.value);
            done += dt;
            const bool down = c->passed >= c->passes;

            // 1. At the top: a station there takes it, its riders off and others on, or it waits its time.
            if (!down && c->at >= top - kArrived)
            {
                c->at = top;
                c->speed = 0;
                if (c->next_stop < c->stops.size())
                {
                    c->passed = c->passes;
                    c->travelled = c->stops[c->next_stop++];
                    c->running = false;
                    return false;
                }
                c->held.value += dt;
                if (c->held >= c->top_wait)
                {
                    c->passed = c->passes;
                    c->held = { };
                }
                continue;
            }

            // 2. Eased off where it set off, slowed coming to where it stops, the ride's speed between.
            const f32 from = down ? top : c->start;
            const f32 to = down ? c->start : top;
            const f32 left = std::abs(to - c->at);
            const f32 pace = std::min({ full, crawl + full * std::abs(c->at - from) / kEase.value, std::sqrt(crawl * crawl + 2 * kBrake.value * left) });
            const f32 moved = std::min(pace * dt, left);
            c->speed = down ? -pace : pace;
            c->at += down ? -moved : moved;
            c->travelled += moved;

            // 3. Back where it set off, its run is over.
            if (down && c->at <= c->start + kArrived)
            {
                c->at = c->start;
                c->travelled = 0;
                c->speed = 0;
                c->passed = 0;
                c->held = { };
                c->next_stop = 0;
                c->running = false;
                return true;
            }
        }
        return false;
    }

} // namespace rct3::simulation
