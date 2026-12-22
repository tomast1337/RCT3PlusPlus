// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/fireworks.hpp"

#include "core/types.hpp"
#include "math/portable.hpp"
#include "random/generator.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/parties.hpp"
#include "simulation/ride_walks.hpp"
#include "simulation/rides.hpp"
#include "simulation/swimming.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace rct3::simulation
{

    namespace
    {
        /// What a watcher thinks of their display: of what they saw most of, fireworks before lasers before water on
        /// a tie; well when it ran to its end, let down when it was cut short.
        ThoughtKind thought_of(const FireworkWatcher* watcher, bool ended)
        {
            constexpr std::array<std::pair<ThoughtKind, ThoughtKind>, 3> kBySight { {
                { ThoughtKind::GreatFireworks, ThoughtKind::BoringFireworks },
                { ThoughtKind::LasersGood, ThoughtKind::LasersBad },
                { ThoughtKind::WaterShowGood, ThoughtKind::WaterShowBad },
            } };
            const auto most = static_cast<usize>(std::ranges::max_element(watcher->seen) - watcher->seen.begin());
            return ended ? kBySight[most].first : kBySight[most].second;
        }
    } // namespace

    void watch_fireworks(SimWorld* world)
    {
        entt::registry& r = world->registry;
        const f32 now = static_cast<f32>(world->tick) * kTickSeconds;
        const auto* show = r.ctx().find<FireworkShow>();
        const auto stages = r.view<const Stage, const CycleRide>();
        const auto playing = [&](entt::entity stage) { return stages.contains(stage) && stages.get<const CycleRide>(stage).phase == RidePhase::Running; };
        const auto walkers = r.view<const Visitor, const Errand, Pose>(entt::exclude<Staff, Linger, Watching, Gesture, Left, Held, Dropped, RideWalk, Crossing, Swimmer, Outside, FireworkWatcher>);
        const auto free_to_watch = [&](entt::entity g) {
            if (!walkers.contains(g))
                return false;
            const ErrandKind kind = walkers.get<const Errand>(g).kind;
            return kind == ErrandKind::Wandering || kind == ErrandKind::Heading || kind == ErrandKind::Following || kind == ErrandKind::Waiting;
        };
        // A display's shot catches only a guest strolling with nowhere in mind or walking with their party, as in the
        // game; one on the way somewhere or waiting for their party walks on. The party it catches stops with them.
        const auto free_for_shot = [&](entt::entity g) {
            const ErrandKind kind = walkers.contains(g) ? walkers.get<const Errand>(g).kind : ErrandKind::Riding;
            return kind == ErrandKind::Wandering || kind == ErrandKind::Following;
        };
        const auto across = [](glm::vec3 from, glm::vec3 to) { return glm::vec2 { to.x - from.x, to.z - from.z }; };
        const auto stop = [&](entt::entity g, FireworkWatcher watcher, glm::vec3 towards) {
            r.emplace<Linger>(g, Linger { .at = PathItemKind::Sight, .left = kWatchAtMost });
            r.emplace<FireworkWatcher>(g, watcher);
            // Turned at once: a guest standing still is drawn between two equal headings.
            Pose& pose = r.get<Pose>(g);
            if (const glm::vec2 to = across(pose.position, towards); glm::length(to) > 0)
                pose.heading = pose.was_heading = units::Radians { math::atan2(to.x, to.y) };
        };

        // 1. A shot may stop a guest near it, with their party, to watch its display.
        if (show != nullptr && !show->shots.empty())
        {
            const std::vector<entt::entity> near = sorted(walkers);
            for (const ShowShot& shot : show->shots)
                for (const entt::entity g : near)
                {
                    if (!free_for_shot(g) || glm::distance(walkers.get<Pose>(g).position, shot.at) > kShotReach.value)
                        continue;
                    const auto* member = r.try_get<Member>(g);
                    const auto* party = member != nullptr ? r.try_get<Party>(member->party) : nullptr;
                    const usize size = party != nullptr ? std::max<usize>(party->members.size(), 1) : 1;
                    if (!random::chance(&r.get<Dice>(g).state, kShotCatch.value / static_cast<f64>(size)))
                        continue;
                    const FireworkWatcher watcher { .display = shot.display };
                    stop(g, watcher, shot.at);
                    if (party != nullptr)
                        for (const entt::entity m : party->members)
                            if (free_to_watch(m))
                                stop(m, watcher, shot.at);
                }
        }

        // 2. Watchers count the shots near them, whichever display fires them.
        const auto watchers = r.view<FireworkWatcher, const Pose>();
        if (show != nullptr)
            for (const ShowShot& shot : show->shots)
                for (auto [g, watcher, pose] : watchers.each())
                    if (watcher.stage == entt::null && glm::distance(pose.position, shot.at) <= kShotReach.value)
                    {
                        u16& seen = watcher.seen[std::to_underlying(shot.sight)];
                        seen = static_cast<u16>(std::min<u32>(seen + 1u, 0xffffu));
                    }

        // 3. Guests near a stage while its show runs stop to watch it.
        if (std::ranges::any_of(stages, playing))
        {
            const std::vector<entt::entity> on_stages = sorted(stages);
            for (const entt::entity g : sorted(walkers))
            {
                if (!free_to_watch(g))
                    continue;
                const glm::vec3 at = walkers.get<Pose>(g).position;
                for (const entt::entity stage : on_stages)
                    if (const glm::vec3 centre = stages.get<const Stage>(stage).centre; playing(stage) && glm::length(across(at, centre)) <= kStageReach.value)
                    {
                        stop(g, FireworkWatcher { .stage = stage }, centre);
                        break;
                    }
            }
        }

        // 4. Watchers of a show that is over walk on.
        for (const entt::entity g : sorted(watchers))
        {
            FireworkWatcher& watcher = watchers.get<FireworkWatcher>(g);
            bool over = false;
            ThoughtKind thought = ThoughtKind::GreatEntertainer;
            f32 lift = 0;
            if (watcher.stage != entt::null)
            {
                over = !playing(watcher.stage);
                lift = kStageLift.value;
            }
            else if (watcher.let_down)
            {
                over = --*watcher.let_down == 0;
                thought = thought_of(&watcher, false);
            }
            else if (show != nullptr && std::ranges::contains(show->ended, watcher.display))
            {
                over = true;
                thought = thought_of(&watcher, true);
            }
            else if (show == nullptr || !std::ranges::contains(show->playing, watcher.display))
                watcher.let_down = static_cast<u32>(random::between(&r.get<Dice>(g).state, static_cast<i64>(ticks(kLetDownLeast.value)), static_cast<i64>(ticks(kLetDownMost.value))));
            if (!over)
                continue;
            if (const auto* linger = r.try_get<Linger>(g); linger != nullptr && linger->at == PathItemKind::Sight && linger->bench == entt::null)
                r.remove<Linger>(g);
            if (auto* mood = r.try_get<Mood>(g); mood != nullptr && r.all_of<Stride>(g))
            {
                mood->happiness.value = clamp01(mood->happiness.value + lift);
                const bool cheers = watcher.stage != entt::null || (!watcher.let_down && mood->happiness.value > kCheerAbove.value);
                if (cheers)
                    r.emplace_or_replace<Gesture>(g, GestureKind::Cheer, kTuning.gestures.shown.value);
                think(&r, g, thought, watcher.stage, now);
            }
            r.remove<FireworkWatcher>(g);
        }
    }

} // namespace rct3::simulation
