// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/actions/action.hpp"

namespace rct3::simulation::actions
{

    // Each kind's check and apply take a small action by value and a bigger one by pointer.
    Outcome check(const World* world, const Action* action)
    {
        return std::visit(
            [&](const auto& kind) {
                if constexpr (requires { check(world, &kind); })
                    return check(world, &kind);
                else
                    return check(world, kind);
            },
            *action);
    }

    Outcome apply(World* world, const Action* action)
    {
        Outcome checked = check(world, action);
        if (checked)
            std::visit(
                [&](const auto& kind) {
                    if constexpr (requires { apply(world, &kind); })
                        apply(world, &kind);
                    else
                        apply(world, kind);
                },
                *action);
        return checked;
    }

} // namespace rct3::simulation::actions
