// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/opinion.hpp"

#include <algorithm>
#include <cmath>

namespace rct3::simulation
{

    namespace
    {
        /// How many guests popularity follows: each moves it this share of the way to all or nothing.
        constexpr f32 kPopularityGuests = 25;
        /// How many riders satisfaction follows: each moves it this share of the way to their own liking.
        constexpr f32 kSatisfactionRiders = 20;

        /// `value` moved a step of `1 / over` of the way to `towards`, in whole percents rounded down as saved parks
        /// keep them. Rounding down is why a ride everyone takes and likes settles short of 100: saved parks show
        /// popularity stopping at 76 and satisfaction at 81 on their busiest, best liked rides.
        f32 step(f32 value, f32 towards, f32 over)
        {
            return std::floor(((over - 1) * std::floor(value) + towards) / over);
        }
    } // namespace

    void took(Opinion* opinion)
    {
        opinion->popularity = step(opinion->popularity, units::kPercent, kPopularityGuests);
    }

    void turned_away(Opinion* opinion)
    {
        opinion->popularity = step(opinion->popularity, 0, kPopularityGuests);
    }

    void rode(Opinion* opinion, i32 points)
    {
        opinion->satisfaction = step(opinion->satisfaction, std::clamp(2.0f * static_cast<f32>(points), 0.0f, units::kPercent), kSatisfactionRiders);
    }

    void used(Opinion* opinion)
    {
        opinion->satisfaction = step(opinion->satisfaction, units::kPercent, kSatisfactionRiders);
    }

} // namespace rct3::simulation
