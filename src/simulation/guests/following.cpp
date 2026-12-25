// SPDX-License-Identifier: GPL-3.0-or-later
//
// Step 8 of a tick of the guests: followers keep to their party's leader.
#include "core/types.hpp"
#include "math/portable.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/guests/steps.hpp"
#include "simulation/parties.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <optional>

namespace rct3::simulation::guests
{
    void follow_leaders(SimWorld* world, std::optional<Workers&> workers, f32 dt)
    {
        entt::registry& r = world->registry;
        const PathNetwork& paths = world->paths;
        const auto view = r.view<Errand, Stride, Pose, const Member>();
        std::vector<entt::entity>& followers = world->buffers.followers;
        sorted(view, &followers);
        share(workers, followers.size(), [&](usize begin, usize end) {
            for (usize i = begin; i < end; ++i)
            {
                auto [errand, stride, pose, member] = view.get(followers[i]);
                // 1. Those not following, or busy, stay; in a huddle they step to their place in its ring.
                if (errand.kind != ErrandKind::Following)
                    continue;
                stride.fresh = false;
                if (r.any_of<Gesture, Watching, Linger>(followers[i]))
                    continue; // Showing how they feel, watching or sitting; they catch up after
                const Party& party = r.get<Party>(member.party);
                const Stride& lead = r.get<Stride>(party.leader);
                if (party.huddle > 0 && lead.from == lead.to && stride.to == lead.to && stride.progress.value >= 1)
                {
                    // In a ring round a point just ahead of the leader, facing in, the leader standing on it.
                    const Pose& leader = r.get<Pose>(party.leader);
                    const glm::vec3 middle = paths.centre(lead.to);
                    glm::vec3 centre = leader.position + kTuning.walking.huddle_radius.value * glm::vec3(math::sin(leader.heading.value), 0.0f, math::cos(leader.heading.value));
                    centre.x = std::clamp(centre.x, middle.x - kLaneReach, middle.x + kLaneReach);
                    centre.z = std::clamp(centre.z, middle.z - kLaneReach, middle.z + kLaneReach);
                    const auto place_in_ring = static_cast<f32>(std::ranges::find(party.members, followers[i]) - party.members.begin());
                    const auto leader_place = static_cast<f32>(std::ranges::find(party.members, party.leader) - party.members.begin());
                    const f32 angle = math::atan2(leader.position.x - centre.x, leader.position.z - centre.z) + 2 * glm::pi<f32>() * (place_in_ring - leader_place) / static_cast<f32>(party.members.size());
                    // Stepping across to their place in the ring rather than jumping there.
                    const glm::vec3 spot = centre + kTuning.walking.huddle_radius.value * glm::vec3(math::sin(angle), 0.0f, math::cos(angle));
                    const glm::vec3 off = spot - pose.position;
                    const f32 reach = kTuning.walking.catch_up.value * stride.speed.value * dt;
                    pose.position = glm::length(off) <= reach ? spot : pose.position + off * (reach / glm::length(off));
                    pose.heading.value = angle + glm::pi<f32>();
                    stride.gait = Gait::Walk;
                    stride.from = lead.to;
                    stride.to = lead.to;
                    stride.lane_from = stride.lane_to = glm::vec2(pose.position.x - middle.x, pose.position.z - middle.z);
                    continue;
                }
                // 2. A tick's walk, hurrying to make up ground: on through tiles until it is spent or they are level
                // with the leader, never passing them. A tile or more behind they run; else they keep the
                // leader's step, running when the leader does.
                const bool behind = stride.to != lead.to && stride.to != lead.from;
                const units::Share energy = r.get<Mood>(followers[i]).energy;
                stride.gait = behind || lead.gait == Gait::Run ? Gait::Run : Gait::Walk;
                f32 left = (behind ? gait_pace(stride.speed, energy, Gait::Run).value : kTuning.walking.catch_up.value * stride.speed.value) * dt;
                for (i32 tiles = 0; tiles < 3 && left > 0; ++tiles)
                {
                    const bool in_step = stride.from == lead.from && stride.to == lead.to;
                    if (in_step || (stride.from != stride.to && stride.progress.value < 1))
                    {
                        // In step, closing in on the leader; else finishing their own step first.
                        const f32 until = in_step ? lead.progress.value : 1.0f;
                        if (stride.progress.value >= until)
                            break;
                        const f32 length = step_length(&paths, &stride);
                        const f32 gain = length > 0 ? std::min(left / length, until - stride.progress.value) : until - stride.progress.value;
                        stride.progress.value += gain;
                        left -= gain * length;
                        if (in_step)
                            break;
                        continue;
                    }
                    // At a tile, behind: the leader's step when it starts here, else the next tile towards them.
                    const NodeId at = stride.to;
                    stride.lane_from = stride.lane_to;
                    stride.from = at;
                    stride.progress.value = 0;
                    stride.fresh = true;
                    if (at == lead.from)
                        stride.to = lead.to;
                    else if (const auto way = paths.route(at, lead.from); way && !way->empty())
                        stride.to = way->front();
                    else
                    {
                        // No walk to them: put beside the leader, as before.
                        stride.from = lead.from;
                        stride.to = lead.to;
                        stride.progress.value = lead.progress.value;
                    }
                    // Towards their place round the party's middle, which the leader's lane gives.
                    if (stride.to != stride.from)
                        stride.lane_to = lane_towards(stride.lane_from, lead.lane_to - party_slot(&r, party.leader) + party_slot(&r, followers[i]));
                    if (stride.from == stride.to)
                        break;
                }
                place(&paths, &stride, &pose);
            }
        });
    }

} // namespace rct3::simulation::guests
