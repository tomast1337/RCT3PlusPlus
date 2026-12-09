// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/actions/play.hpp"

namespace rct3::simulation::actions
{

    Outcome check(const World*, SetSpeed)
    {
        return Checked { };
    }

    void apply(World* world, SetSpeed action)
    {
        world->park.speed = action.speed;
    }

    Outcome check(const World*, TogglePause)
    {
        return Checked { };
    }

    void apply(World* world, TogglePause)
    {
        world->park.speed = pause_toggled(world->park.speed);
    }

    Outcome check(const World*, SetDayMode)
    {
        return Checked { };
    }

    void apply(World* world, SetDayMode action)
    {
        change_mode(&world->day_clock, action.mode);
    }

} // namespace rct3::simulation::actions
