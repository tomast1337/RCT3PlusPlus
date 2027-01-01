// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/everyday_sounds.hpp"

#include "core/types.hpp"
#include "simulation/coaster.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/rides.hpp"
#include "simulation/sim_world.hpp"
#include "simulation/stalls.hpp"
#include "simulation/swimming.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <ranges>

namespace rct3::simulation
{

    void hear_everyday(const SimWorld* world, EverydayWatch* watch, EverydayHeard* heard)
    {
        const entt::registry& r = world->registry;
        heard->shots.clear();
        heard->loops.clear();
        EverydayWatch now { .primed = true };
        // Something going on now that `was` not at the last look is heard, once the watch has looked before.
        const auto shot = [&](bool was, EverydayShot what, glm::vec3 at, Crier crier = Crier::Man) {
            if (watch->primed && !was)
                heard->shots.push_back({ .shot = what, .at = at, .crier = crier });
        };
        const auto crier_of = [&](entt::entity guest) {
            const auto* visitor = r.try_get<Visitor>(guest);
            const bool female = visitor != nullptr && visitor->female;
            return visitor != nullptr && visitor->age == AgeGroup::Child ? (female ? Crier::Girl : Crier::Boy) : (female ? Crier::Woman : Crier::Man);
        };

        // 1. Guests crying out: one a water cannon turns on, off the rides (seated, they do not flinch), and a swimmer
        // splashed by another.
        for (const auto [e, linger] : r.view<const Linger>().each())
        {
            const entt::entity t = linger.target;
            if (linger.at != PathItemKind::WaterCannon || !r.valid(t) || !r.all_of<Pose, Visitor>(t))
                continue;
            if (const auto* errand = r.try_get<Errand>(t); errand != nullptr && errand->kind == ErrandKind::Riding)
                continue;
            now.sprayed.insert(t);
            shot(watch->sprayed.contains(t), EverydayShot::Surprise, r.get<Pose>(t).position, crier_of(t));
        }
        for (const auto [e, swimmer, pose] : r.view<const Swimmer, const Pose>().each())
            if (swimmer.splashed.value > 0)
            {
                now.splashed.insert(e);
                shot(watch->splashed.contains(e), EverydayShot::Surprise, pose.position, crier_of(e));
            }

        // 2. Benches broken, and rides broken down, heard at their entrance or, a pool slide having none, at its
        // first train.
        for (const auto [e, item] : r.view<const PathItem>().each())
            if (item.kind == PathItemKind::Bench && item.broken)
            {
                now.broken.insert(e);
                shot(watch->broken.contains(e), EverydayShot::BenchBreaks, world->paths.centre(item.node));
            }
        for (const auto [e, upkeep, attraction] : r.view<const Upkeep, const Attraction>().each())
        {
            const auto* fleet = r.try_get<Trains>(e);
            if (!upkeep.broken || attraction.kind != AttractionKind::Ride || (!attraction.entrance && (fleet == nullptr || fleet->trains.empty())))
                continue;
            now.broken.insert(e);
            shot(watch->broken.contains(e), EverydayShot::Breakdown, attraction.entrance ? world->paths.centre(*attraction.entrance) : track_point(&fleet->trains.front(), fleet->trains.front().at));
        }

        // 3. Pool slides: a train of swimmers setting off, one climbed on foot gone over its top, and either coming
        // down into the water off its end.
        for (const auto [e, fleet] : r.view<const Trains>().each())
            for (usize k = 0; k < fleet.trains.size() && k < fleet.riders.size(); ++k)
                if (const Coaster& train = fleet.trains[k]; train.running && !fleet.riders[k].empty() && r.all_of<Swimmer>(fleet.riders[k].front()))
                {
                    const std::pair key { e, k };
                    now.sliding.insert(key);
                    shot(watch->sliding.contains(key), EverydayShot::SlideDown, track_point(&train, train.at));
                }
        for (const auto [e, climbing, pose] : r.view<const Climbing, const Pose>().each())
        {
            const auto* slide = r.valid(climbing.slide) ? r.try_get<ClimbSlide>(climbing.slide) : nullptr;
            if (slide == nullptr || climbing.way >= slide->ways.size() || climbing.along < slide->ways[climbing.way].top)
                continue;
            const std::pair key { e, usize { 0 } };
            now.sliding.insert(key);
            shot(watch->sliding.contains(key), EverydayShot::SlideDown, pose.position);
        }
        for (const auto [e, dropped] : r.view<const Dropped>().each())
            if (dropped.slide != entt::null && dropped.pool != entt::null)
                now.splashing_down.insert(e);
        for (const entt::entity e : watch->splashing_down)
            if (!now.splashing_down.contains(e) && r.valid(e) && r.all_of<Swimmer, Pose>(e))
                heard->shots.push_back({ .shot = EverydayShot::SlideSplash, .at = r.get<Pose>(e).position });

        // 4. A stall's till, as a guest who bought steps up to its counter; facilities (toilets, first aid, cash
        // machines) sell nothing.
        for (const auto [e, errand, pose] : r.view<const Errand, const Pose>(entt::exclude<Staff>).each())
        {
            const auto* shop = errand.kind == ErrandKind::Buying && r.valid(errand.target) ? r.try_get<Shop>(errand.target) : nullptr;
            if (shop == nullptr || shop->product == Product::Toilet || shop->product == Product::FirstAid || shop->product == Product::CashMachine)
                continue;
            now.buying.insert(e);
            shot(watch->buying.contains(e), EverydayShot::Sale, pose.position);
        }

        // 5. Showers in use and spa pools sat in, one loop a place however many are there.
        const f32 tile = world->paths.tile_size;
        for (const auto [e, swimmer, errand] : r.view<const Swimmer, const Errand>().each())
        {
            const auto* door = r.valid(errand.target) ? r.try_get<PoolDoor>(errand.target) : nullptr;
            const auto* pool = door != nullptr && r.valid(door->pool) ? r.try_get<SwimPool>(door->pool) : nullptr;
            if (pool == nullptr)
                continue;
            const u64 complex = static_cast<u64>(entt::to_integral(door->pool)) << 32;
            std::optional<PoolLoopAt> loop;
            if (swimmer.use == PoolUse::Shower && swimmer.place && swimmer.spot && static_cast<usize>(*swimmer.spot) < pool->extras.size())
                loop = PoolLoopAt { .loop = PoolLoop::Shower, .place = complex | static_cast<u32>(*swimmer.spot), .at = pool->extras[static_cast<usize>(*swimmer.spot)].at };
            else if (swimmer.to_spa && swimmer.in_water && swimmer.stayed.value > 0)
            {
                // A spa pool by the square its seat is on.
                const auto col = static_cast<u16>(static_cast<i32>(std::floor(swimmer.goal.x / tile)));
                const auto row = static_cast<u16>(static_cast<i32>(std::floor(swimmer.goal.z / tile)));
                loop = PoolLoopAt { .loop = PoolLoop::Spa, .place = complex | (u64 { 1 } << 31) | (static_cast<u64>(col) << 16) | row, .at = swimmer.goal };
            }
            if (loop && std::ranges::none_of(heard->loops, [&](const PoolLoopAt& l) { return l.place == loop->place; }))
                heard->loops.push_back(*loop);
        }
        *watch = std::move(now);
    }

} // namespace rct3::simulation
