// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/ride_walks.hpp"

#include "core/types.hpp"
#include "math/portable.hpp"
#include "simulation/components.hpp"
#include "simulation/golf.hpp"
#include "simulation/guests.hpp"
#include "simulation/rides.hpp"
#include "simulation/sim_world.hpp"
#include "simulation/systems.hpp"

#include <cmath>

namespace rct3::simulation
{

    bool running_to_seat(const entt::registry* r, entt::entity rider)
    {
        const auto* walk = r->try_get<RideWalk>(rider);
        const auto* errand = r->try_get<Errand>(rider);
        // Staff have no mood to run on, and walk.
        return walk != nullptr && r->all_of<Mood>(rider) && !walk->off && walk->next > 0 && walk->pause.value <= 0 && errand != nullptr && r->valid(errand->target) && !r->all_of<WalkThrough>(errand->target) && !r->all_of<Golfer>(rider);
    }

    void step_ride_walks(SimWorld* world, std::optional<profiling::Scope>* phase)
    {
        entt::registry& r = world->registry;
        const PathNetwork& paths = world->paths;
        constexpr f32 dt = kTickSeconds;

        phase->emplace("Ride walks");
        // Riders on their feet walk on to their seats, stopping at the ticket spot first, or off to the paths.
        for (const entt::entity g : sorted(r.view<RideWalk>()))
        {
            auto& walk = r.get<RideWalk>(g);
            auto& pose = r.get<Pose>(g);
            const entt::entity ride = r.get<Errand>(g).target;
            if (!walk.off && walk.next == 1 && walk.pause.value > 0)
            {
                walk.pause.value -= dt;
                if (const auto* walks = r.valid(ride) ? r.try_get<RideWalks>(ride) : nullptr)
                    pose.heading.value = walks->ticket_heading.value;
                continue;
            }
            const units::Pace walks_at = r.get<Stride>(g).speed;
            units::Pace pace = walks_at;
            if (running_to_seat(&r, g))
                pace = gait_pace(walks_at, r.get<Mood>(g).energy, Gait::Run);
            f32 stride = pace.value * dt;
            while (stride > 0 && walk.next < walk.points.size())
            {
                const glm::vec3 to = walk.points[walk.next] - pose.position;
                const f32 left = glm::length(to);
                if (glm::length(glm::vec2(to.x, to.z)) > 0)
                    pose.heading.value = math::atan2(to.x, to.z);
                if (left > stride)
                {
                    pose.position += to * (stride / left);
                    break;
                }
                pose.position = walk.points[walk.next++];
                stride -= left;
                if (!walk.off && walk.next == 1)
                    break; // At the ticket spot
            }
            if (walk.next < walk.points.size())
                continue;
            const std::optional<GestureKind> gesture = walk.gesture;
            const bool off = walk.off;
            r.remove<RideWalk>(g);
            if (off && r.valid(ride) && r.all_of<CycleRide>(ride))
                let_out(&r, &paths, g, ride, gesture);
        }
    }

} // namespace rct3::simulation
