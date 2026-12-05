// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// What guests think of an attraction lately: its popularity, how many of those who come for it take it rather than
// turn away, and its satisfaction, how well those who rode it liked it. Both follow the latest guests, each guest
// moving them a small step, so they change as fast as the attraction is visited. Both are whole percents.

#include "core/types.hpp"
#include "units/units.hpp"

namespace rct3::simulation
{

    /// An attraction's popularity and satisfaction, as saved parks keep them: whole percents, 0 to 100.
    struct Opinion
    {
        f32 popularity = 0;
        f32 satisfaction = 0;
    };

    /// A guest paid for it and went on: its popularity rises a step.
    void took(Opinion& opinion);

    /// A guest came for it and went away without (could not pay, or found nothing they wanted): its popularity
    /// falls a step.
    void turned_away(Opinion& opinion);

    /// A rider got off having given it `points` (enjoyment_points): its satisfaction moves a step towards twice
    /// those points, held to 0..100, so a ride that suits them in every way satisfies fully and one they gave
    /// nothing or less satisfies not at all.
    void rode(Opinion& opinion, i32 points);

    /// A guest used a toilet, first aid or cash machine: its satisfaction moves a step towards full, as for a rider
    /// it suited in every way.
    void used(Opinion& opinion);

} // namespace rct3::simulation
