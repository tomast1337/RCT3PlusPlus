// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/wild_birds.hpp"

#include "core/types.hpp"
#include "math/portable.hpp"
#include "simulation/guests.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace rct3::simulation
{

    namespace
    {
        /// How many colourings a bird's picture comes in.
        constexpr u64 kPalettes = 4;

        glm::vec2 flat(glm::vec3 p)
        {
            return { p.x, p.z };
        }

        f32 ground_at(const BirdGround* ground, glm::vec2 p)
        {
            return ground->height ? ground->height(p) : 0.0f;
        }

        bool over_water(const BirdGround* ground, glm::vec2 p)
        {
            return ground->water && ground->water(p).has_value();
        }

        /// Where a bird stands at `p`: the water's surface over a lake, else the ground.
        f32 surface_at(const BirdGround* ground, glm::vec2 p)
        {
            const auto water = ground->water ? ground->water(p) : std::nullopt;
            return water ? *water : ground_at(ground, p);
        }

        /// The height a bird flies at over `p`.
        f32 flying_height(const BirdRates* rates, const BirdGround* ground, glm::vec2 p)
        {
            return surface_at(ground, p) + rates->cruise_above.value;
        }

        glm::vec2 forward_of(f32 heading)
        {
            return { math::sin(heading), math::cos(heading) };
        }

        glm::vec2 right_of(f32 heading)
        {
            return { math::cos(heading), -math::sin(heading) };
        }

        f32 heading_towards(glm::vec2 from, glm::vec2 to, f32 otherwise)
        {
            return glm::distance(from, to) > 0.01f ? math::atan2(to.x - from.x, to.y - from.y) : otherwise;
        }

        glm::vec2 middle_of(const BirdGround* ground)
        {
            return (ground->low + ground->high) * 0.5f;
        }

        /// A point out of the park, as far from its middle as birds come from, at `offset` from it, at flying height.
        glm::vec3 outside(const BirdRates* rates, const BirdGround* ground, glm::vec2 offset)
        {
            const glm::vec2 at = middle_of(ground) + offset;
            return { at.x, flying_height(rates, ground, at), at.y };
        }

        f32 random_angle(random::RandomState* dice)
        {
            return static_cast<f32>(random::unit(dice) * 2.0 * std::numbers::pi);
        }

        /// A point picked in a disc of radius `radius` about the origin.
        glm::vec2 in_disc(random::RandomState* dice, f32 radius)
        {
            const f32 turn = random_angle(dice);
            return forward_of(turn) * radius * std::sqrt(static_cast<f32>(random::unit(dice)));
        }

        WildBirds& birds_of(SimWorld* world)
        {
            if (auto* birds = world->registry.ctx().find<WildBirds>())
                return *birds;
            return world->registry.ctx().emplace<WildBirds>(WildBirds { .dice = random::stream(world->seed, random::RandomStream::Effects) });
        }

        entt::entity make_bird(SimWorld* world, const WildBird* bird, glm::vec3 at, f32 heading)
        {
            const entt::entity e = world->registry.create();
            world->registry.emplace<Pose>(e, Pose { .position = at, .heading = { heading }, .was = at, .was_heading = { heading } });
            world->registry.emplace<WildBird>(e, *bird);
            return e;
        }

        /// Where a gull `bird` at `at` goes next: for the nearest guest on foot within reach, once it has pecked at
        /// enough litter for another go at one; else to some litter, if there is any and it takes to it; else out of
        /// the park.
        void choose_gull_goal(SimWorld* world, const BirdGround* ground, random::RandomState* dice, WildBird* bird, glm::vec3 at)
        {
            const BirdRates* rates = &world->bird_rates;
            if (bird->attacks < bird->visits / std::max(rates->pecks_per_attack, 1))
            {
                entt::entity nearest = entt::null;
                f32 best = rates->attack_reach.value;
                const auto walkers = world->registry.view<const Visitor, const Stride, const Pose, const Dice>(entt::exclude<Left>);
                for (const entt::entity g : walkers)
                    if (const f32 d = glm::distance(flat(walkers.get<const Pose>(g).position), flat(at)); d < best)
                    {
                        best = d;
                        nearest = g;
                    }
                if (nearest != entt::null)
                {
                    ++bird->attacks;
                    bird->guest = nearest;
                    bird->goal = walkers.get<const Pose>(nearest).position;
                    bird->leaving = false;
                    return;
                }
            }
            const auto litter = world->registry.view<const Litter>();
            const f64 wants = bird->visits == 0 ? std::min(1.0, static_cast<f64>(litter.size()) / static_cast<f64>(rates->litter_sure)) : rates->gull_again.value;
            if (bird->visits < rates->gull_visits && !litter.empty() && random::chance(dice, wants))
            {
                usize pick = random::below(dice, litter.size());
                for (const auto [e, piece] : litter.each())
                    if (pick-- == 0)
                    {
                        bird->goal = world->paths.centre(piece.node);
                        bird->leaving = false;
                        return;
                    }
            }
            bird->goal = outside(rates, ground, forward_of(random_angle(dice)) * rates->come_from.value);
            bird->leaving = true;
        }

        /// Moves `pose` towards `to` over the park at `pace` for `dt`, turning to face the way; true once there.
        bool move_towards(Pose* pose, glm::vec2 to, f32 pace, f32 dt)
        {
            const glm::vec2 from = flat(pose->position);
            const f32 left = glm::distance(from, to);
            const f32 step = pace * dt;
            pose->heading.value = heading_towards(from, to, pose->heading.value);
            const glm::vec2 at = left <= step ? to : from + (to - from) * (step / left);
            pose->position.x = at.x;
            pose->position.z = at.y;
            return left <= step;
        }

        /// Takes `pose` up or down towards height `to`, at most `climb` a second.
        void change_height(const BirdRates* rates, Pose* pose, f32 to, f32 dt)
        {
            const f32 most = rates->climb.value * dt;
            pose->position.y += std::clamp(to - pose->position.y, -most, most);
        }

        f32 eased(f32 t)
        {
            return t * t * (3.0f - 2.0f * t);
        }

        /// The height a fish of `kind` swims at over `p`: a shark just under the surface, a ray just over the bed,
        /// mackerel anywhere between; none off the lakes or where one is too shallow.
        std::optional<f32> fish_height(const BirdRates* rates, const BirdGround* ground, random::RandomState* dice, FishKind kind, glm::vec2 p)
        {
            const auto surface = ground->water ? ground->water(p) : std::nullopt;
            if (!surface)
                return std::nullopt;
            const f32 top = *surface - rates->under.value;
            const f32 bottom = ground_at(ground, p) + rates->under.value;
            if (top < bottom)
                return std::nullopt;
            switch (kind)
            {
                case FishKind::Shark:
                    return top;
                case FishKind::Ray:
                    return bottom;
                case FishKind::Mackerel:
                    break;
            }
            return static_cast<f32>(random::between(dice, static_cast<f64>(bottom), static_cast<f64>(top)));
        }

        /// Moves `pose` straight towards `to` at `pace` for `dt`, turning to face the way across the park.
        void swim_towards(Pose* pose, glm::vec3 to, f32 pace, f32 dt)
        {
            const glm::vec3 way = to - pose->position;
            const f32 left = glm::length(way);
            const f32 step = pace * dt;
            if (glm::length(flat(way)) > 0.01f)
                pose->heading.value = math::atan2(way.x, way.z);
            pose->position = left <= step ? to : pose->position + way * (step / left);
        }
    } // namespace

    usize add_ducks(SimWorld* world, const BirdGround* ground, usize count)
    {
        WildBirds& state = birds_of(world);
        const BirdRates* rates = &world->bird_rates;
        if (count == 0)
            return 0;
        // A flock comes in from beyond one side of the park and makes for as far beyond the other, coming down on
        // the first lake it passes over.
        const f32 side = random::chance(&state.dice, 0.5) ? 1.0f : -1.0f;
        const f32 across = static_cast<f32>(random::between(&state.dice, static_cast<f64>(-rates->come_spread.value), static_cast<f64>(rates->come_spread.value)));
        const glm::vec3 start = outside(rates, ground, { -side * rates->come_from.value, across });
        const glm::vec3 away = outside(rates, ground, { side * rates->come_from.value, 0.0f });
        const f32 heading = heading_towards(flat(start), flat(away), 0.0f);
        const u64 palette_least = std::min<u64>(rates->palette_least, kPalettes - 1);
        entt::entity leader = entt::null;
        for (usize i = 0; i < count; ++i)
        {
            const f32 rank = static_cast<f32>((i + 1) / 2);
            const glm::vec2 slot { (i % 2 == 1 ? -1.0f : 1.0f) * rank * rates->side.value, rank * rates->behind.value };
            const glm::vec2 at = flat(start) + right_of(heading) * slot.x - forward_of(heading) * slot.y;
            const WildBird wild_bird { .kind = BirdKind::Duck, .palette = static_cast<u8>(palette_least + random::below(&state.dice, kPalettes - palette_least)), .goal = away, .away = away, .leader = leader, .slot = slot, .leaving = true };
            const entt::entity e = make_bird(world, &wild_bird, { at.x, start.y, at.y }, heading);
            if (leader == entt::null)
            {
                leader = e;
                world->registry.get<WildBird>(e).leader = e;
            }
        }
        return count;
    }

    usize add_gulls(SimWorld* world, const BirdGround* ground, usize count)
    {
        WildBirds& state = birds_of(world);
        const BirdRates* rates = &world->bird_rates;
        const glm::vec2 offset = forward_of(random_angle(&state.dice)) * rates->come_from.value;
        const glm::vec3 start = outside(rates, ground, offset);
        for (usize i = 0; i < count; ++i)
        {
            WildBird bird { .kind = BirdKind::Gull, .palette = static_cast<u8>(random::below(&state.dice, kPalettes)) };
            choose_gull_goal(world, ground, &state.dice, &bird, start);
            // A gull with no litter to go to crosses the park to the far side, as a flock of ducks does.
            if (bird.leaving)
                bird.goal = outside(rates, ground, -offset);
            const glm::vec2 at = flat(start) + in_disc(&state.dice, rates->gull_spread.value);
            const f32 heading = heading_towards(at, flat(bird.goal), 0.0f);
            const entt::entity e = make_bird(world, &bird, { at.x, start.y, at.y }, heading);
            world->registry.get<WildBird>(e).leader = e;
        }
        return count;
    }

    usize add_fish(SimWorld* world, const BirdGround* ground)
    {
        WildBirds& state = birds_of(world);
        const BirdRates* rates = &world->bird_rates;
        if (!ground->water_spot)
            return 0;
        const f64 roll = random::unit(&state.dice);
        const FishKind kind = roll < rates->rays.value ? FishKind::Ray : roll < rates->rays.value + rates->sharks.value ? FishKind::Shark : FishKind::Mackerel;
        std::optional<glm::vec3> at;
        for (i32 i = 0; i < rates->tries && !at; ++i)
            if (const auto spot = ground->water_spot(state.dice))
                if (const auto height = fish_height(rates, ground, &state.dice, kind, *spot))
                    at = glm::vec3 { spot->x, *height, spot->y };
        if (!at)
            return 0;
        const usize count = kind == FishKind::Mackerel ? static_cast<usize>(random::between(&state.dice, i64 { rates->school_least }, i64 { rates->school_most })) : 1;
        const f32 heading = random_angle(&state.dice);
        entt::entity leader = entt::null;
        for (usize i = 0; i < count; ++i)
        {
            const glm::vec2 across = i == 0 ? glm::vec2 { 0.0f } : in_disc(&state.dice, rates->school_huddle.value);
            const f32 up = i == 0 ? 0.0f : static_cast<f32>(random::between(&state.dice, -0.5, 0.5)) * rates->school_huddle.value;
            const glm::vec3 offset { across.x, up, across.y };
            const entt::entity e = world->registry.create();
            world->registry.emplace<Pose>(e, Pose { .position = *at + offset, .heading = { heading }, .was = *at + offset, .was_heading = { heading } });
            world->registry.emplace<WildFish>(e, WildFish { .kind = kind, .leader = leader, .goal = *at, .offset = offset, .left = rates->fish_stay });
            if (leader == entt::null)
            {
                leader = e;
                world->registry.get<WildFish>(e).leader = e;
            }
        }
        return count;
    }

    usize remove_wild_birds(SimWorld* world)
    {
        const auto birds = world->registry.view<WildBird>();
        const auto fish = world->registry.view<WildFish>();
        const usize count = birds.size() + fish.size();
        world->registry.destroy(birds.begin(), birds.end());
        world->registry.destroy(fish.begin(), fish.end());
        return count;
    }

    void step_wild_birds(SimWorld* world, const BirdGround* ground, units::Seconds dt)
    {
        auto& r = world->registry;
        WildBirds& state = birds_of(world);
        const BirdRates* rates = &world->bird_rates;

        // 1. Birds come in.
        if (state.automatic)
        {
            i32 flocks = 0, gulls = 0;
            for (const auto [e, bird] : r.view<const WildBird>().each())
            {
                flocks += bird.kind == BirdKind::Duck && bird.leader == e;
                gulls += bird.kind == BirdKind::Gull;
            }
            if ((state.duck_in -= dt) <= units::Seconds { })
            {
                state.duck_in = { static_cast<f32>(random::between(&state.dice, static_cast<f64>(rates->flocks_every_least.value), static_cast<f64>(rates->flocks_every_most.value))) };
                if (flocks < rates->flocks_at_once)
                    add_ducks(world, ground, static_cast<usize>(random::between(&state.dice, i64 { rates->flock_least }, i64 { rates->flock_most })));
            }
            if ((state.gull_in -= dt) <= units::Seconds { })
            {
                const auto litter = static_cast<f32>(r.view<const Litter>().size());
                state.gull_in = { rates->gull_spacing.value * (rates->gull_wait_least + rates->gull_wait / std::sqrt(litter + 1.0f)) };
                if (gulls < rates->gulls_at_once)
                    add_gulls(world, ground, 1);
            }
        }

        // 2. Guests close by frighten gulls on the ground.
        std::vector<glm::vec2> guests;
        for (const auto [g, visitor, pose] : r.view<const Visitor, const Pose>(entt::exclude<Left>).each())
            guests.push_back(flat(pose.position));
        const auto frightened = [&](glm::vec3 at, f32 reach) { return std::ranges::any_of(guests, [&](glm::vec2 g) { return glm::distance(g, flat(at)) < reach; }); };

        // 3. Each bird, in the order they came.
        std::vector<entt::entity> gone;
        for (const entt::entity e : sorted(r.view<const WildBird>()))
        {
            WildBird& bird = r.get<WildBird>(e);
            Pose& pose = r.get<Pose>(e);
            // 1. Its flock's leader; one whose leader is gone leads itself.
            const WildBird* lead = bird.leader != e && r.valid(bird.leader) ? r.try_get<WildBird>(bird.leader) : nullptr;
            if (lead == nullptr)
                bird.leader = e;
            const Pose* lead_pose = lead != nullptr ? &r.get<Pose>(bird.leader) : nullptr;
            const bool duck = bird.kind == BirdKind::Duck;

            // 2. On with what it is doing.
            switch (bird.job)
            {
                case BirdJob::Flying:
                {
                    // A gull going for a guest flies at their head, coming down on them as it closes in; there they
                    // double over and think a seagull attacked them, and it goes on to litter or away.
                    if (bird.guest != entt::null)
                    {
                        const Pose* target = r.valid(bird.guest) && !r.all_of<Left>(bird.guest) && r.all_of<Dice, Stride>(bird.guest) ? r.try_get<Pose>(bird.guest) : nullptr;
                        if (target == nullptr)
                        {
                            bird.guest = entt::null;
                            choose_gull_goal(world, ground, &state.dice, &bird, pose.position);
                            break;
                        }
                        const glm::vec3 head = target->position + glm::vec3 { 0.0f, rates->head.value, 0.0f };
                        bird.goal = head;
                        move_towards(&pose, flat(head), rates->attack_flight.value, dt.value);
                        change_height(rates, &pose, std::min(flying_height(rates, ground, flat(pose.position)), head.y + glm::distance(flat(pose.position), flat(head))), dt.value);
                        if (glm::distance(pose.position, head) <= rates->strike.value)
                        {
                            think(&r, bird.guest, ThoughtKind::AttackedBySeagull, entt::null, static_cast<f32>(world->tick) * kTickSeconds);
                            r.emplace_or_replace<Gesture>(bird.guest, Gesture { .kind = GestureKind::Startled, .left = kTuning.gestures.shown });
                            bird.guest = entt::null;
                            choose_gull_goal(world, ground, &state.dice, &bird, pose.position);
                        }
                        break;
                    }
                    // In the V, a duck takes its leader's goal and keeps its place by the leader's side.
                    glm::vec2 aim = flat(bird.goal);
                    f32 pace = rates->flight.value;
                    if (lead != nullptr)
                    {
                        bird.goal = lead->goal;
                        bird.leaving = lead->leaving;
                        aim = flat(lead->goal);
                        if (lead->job == BirdJob::Flying)
                        {
                            aim = flat(lead_pose->position) + right_of(lead_pose->heading.value) * bird.slot.x - forward_of(lead_pose->heading.value) * bird.slot.y;
                            pace = rates->catching_up.value;
                        }
                    }
                    const f32 heading = pose.heading.value;
                    const bool near_place = lead_pose != nullptr && lead->job == BirdJob::Flying && glm::distance(flat(pose.position), aim) < rates->in_place.value;
                    move_towards(&pose, aim, pace, dt.value);
                    if (near_place)
                        pose.heading.value = lead_pose->heading.value;
                    else if (lead != nullptr && lead->job != BirdJob::Flying)
                        pose.heading.value = heading_towards(flat(pose.position), aim, heading);
                    change_height(rates, &pose, flying_height(rates, ground, flat(pose.position)), dt.value);
                    // A flock crossing the park comes down on the first lake its leader flies over, once.
                    if (duck && lead == nullptr && bird.leaving && bird.visits == 0 && over_water(ground, flat(pose.position)))
                    {
                        const glm::vec2 ahead = flat(pose.position) + forward_of(pose.heading.value) * rates->approach.value;
                        const glm::vec2 spot = over_water(ground, ahead) ? ahead : flat(pose.position);
                        bird.goal = { spot.x, surface_at(ground, spot), spot.y };
                        bird.leaving = false;
                    }
                    const f32 to_goal = glm::distance(flat(pose.position), flat(bird.goal));
                    if (bird.leaving && to_goal <= rates->arrived.value)
                        gone.push_back(e);
                    else if (!bird.leaving && to_goal <= rates->approach.value)
                    {
                        // Over the water a duck comes down by its leader, not on the very same spot.
                        glm::vec2 spot = flat(bird.goal);
                        if (lead != nullptr)
                        {
                            const glm::vec2 about = lead->job == BirdJob::Flying || lead->job == BirdJob::TakingOff ? flat(lead->goal) : flat(lead_pose->position);
                            for (i32 i = 0; i < rates->tries; ++i)
                            {
                                const glm::vec2 try_at = about + in_disc(&state.dice, rates->huddle.value);
                                if (over_water(ground, try_at))
                                {
                                    spot = try_at;
                                    break;
                                }
                                spot = about;
                            }
                        }
                        bird.goal = { spot.x, surface_at(ground, spot), spot.y };
                        bird.from = pose.position;
                        bird.busy = { };
                        bird.job = BirdJob::Landing;
                    }
                    break;
                }
                case BirdJob::Landing:
                {
                    bird.busy += dt;
                    const f32 t = std::min(1.0f, bird.busy.value / rates->landing.value);
                    const glm::vec2 at = glm::mix(flat(bird.from), flat(bird.goal), t);
                    pose.heading.value = heading_towards(flat(pose.position), flat(bird.goal), pose.heading.value);
                    pose.position = { at.x, glm::mix(bird.from.y, bird.goal.y, eased(t)), at.y };
                    if (t >= 1.0f)
                    {
                        bird.job = BirdJob::Resting;
                        bird.visits += duck ? 1 : 0;
                        bird.busy = duck ? units::Seconds { static_cast<f32>(random::between(&state.dice, static_cast<f64>(rates->stay_least.value), static_cast<f64>(rates->stay_most.value))) } : units::Seconds { static_cast<f32>(random::between(&state.dice, static_cast<f64>(rates->gull_stands_least.value), static_cast<f64>(rates->gull_stands_most.value))) };
                    }
                    break;
                }
                case BirdJob::Resting:
                {
                    // The rest of the flock goes when its leader does.
                    if (lead != nullptr && (lead->job == BirdJob::TakingOff || lead->job == BirdJob::Flying))
                    {
                        bird.from = pose.position;
                        bird.goal = lead->goal;
                        bird.leaving = lead->leaving;
                        bird.busy = { };
                        bird.job = BirdJob::TakingOff;
                        break;
                    }
                    // A guest coming close sends a gull off at once; ducks on the water stay put.
                    if (!duck && frightened(pose.position, rates->gull_scare.value))
                        bird.busy = { };
                    if (lead == nullptr && (bird.busy -= dt) <= units::Seconds { })
                    {
                        bird.from = pose.position;
                        bird.busy = { };
                        bird.job = BirdJob::TakingOff;
                        const auto spot = duck && random::chance(&state.dice, rates->hop.value) && ground->water_spot ? ground->water_spot(state.dice) : std::nullopt;
                        if (duck && spot && glm::distance(*spot, flat(pose.position)) >= rates->hop_least.value)
                        {
                            bird.goal = { spot->x, surface_at(ground, *spot), spot->y };
                            bird.leaving = false;
                        }
                        else if (duck)
                        {
                            bird.goal = bird.away;
                            bird.leaving = true;
                        }
                        else
                        {
                            ++bird.visits;
                            choose_gull_goal(world, ground, &state.dice, &bird, pose.position);
                        }
                        break;
                    }
                    if (!duck)
                        break;
                    // Paddling about: the leader a few steps at a time, the rest near it, always over water.
                    if (glm::distance(flat(pose.position), flat(bird.goal)) < rates->paddled_there.value || !over_water(ground, flat(bird.goal)))
                    {
                        const glm::vec2 about = flat(lead != nullptr ? lead_pose->position : pose.position);
                        const f32 reach = lead != nullptr ? rates->huddle.value : rates->wander.value;
                        for (i32 i = 0; i < rates->tries; ++i)
                        {
                            const glm::vec2 try_at = about + in_disc(&state.dice, reach);
                            if (over_water(ground, try_at) && over_water(ground, (try_at + flat(pose.position)) * 0.5f))
                            {
                                bird.goal = { try_at.x, surface_at(ground, try_at), try_at.y };
                                break;
                            }
                        }
                    }
                    const glm::vec2 here = flat(pose.position);
                    const glm::vec2 toward = flat(bird.goal) - here;
                    const glm::vec2 next = here + (glm::length(toward) > 0.001f ? glm::normalize(toward) * std::min(glm::length(toward), rates->paddle.value * dt.value) : glm::vec2 { 0.0f });
                    if (over_water(ground, next))
                    {
                        pose.heading.value = heading_towards(here, next, pose.heading.value);
                        pose.position = { next.x, surface_at(ground, next), next.y };
                    }
                    else
                        bird.goal = pose.position;
                    break;
                }
                case BirdJob::TakingOff:
                {
                    bird.busy += dt;
                    const f32 t = std::min(1.0f, bird.busy.value / rates->taking_off.value);
                    move_towards(&pose, flat(bird.goal), rates->flight.value * 0.5f, dt.value);
                    pose.position.y = glm::mix(bird.from.y, flying_height(rates, ground, flat(pose.position)), eased(t));
                    if (t >= 1.0f)
                    {
                        bird.job = BirdJob::Flying;
                        bird.busy = { };
                    }
                    break;
                }
            }
        }
        // 4. Those that flew off are gone.
        for (const entt::entity e : gone)
            r.destroy(e);

        // 5. Fish come one school, ray or shark at a time while the lakes hold fewer than their size allows.
        if (state.automatic && ground->water_area > 0 && (state.fish_in -= dt) <= units::Seconds { })
        {
            state.fish_in = rates->group_gap;
            usize groups = 0;
            for (const auto [e, fish] : r.view<const WildFish>().each())
                groups += fish.leader == e;
            if (static_cast<f32>(groups) < 1.0f + std::floor(ground->water_area / std::max(rates->water_per_group, 1.0f)))
                add_fish(world, ground);
        }

        // 6. Each fish: a leader swims from spot to spot in its lake till its time is up, and its school keeps by it.
        gone.clear();
        for (const entt::entity e : sorted(r.view<const WildFish>()))
        {
            WildFish& fish = r.get<WildFish>(e);
            Pose& pose = r.get<Pose>(e);
            const f32 pace = fish.kind == FishKind::Shark ? rates->shark_swim.value : rates->swim.value;
            if (fish.leader != e)
            {
                // One whose leader went goes too; the rest close any gap to their place within a second.
                if (!r.valid(fish.leader) || !r.all_of<WildFish>(fish.leader))
                {
                    gone.push_back(e);
                    continue;
                }
                // By a lake's shore a fish keeps behind its leader rather than leave the water.
                const glm::vec3 by = r.get<Pose>(fish.leader).position;
                const glm::vec3 place = over_water(ground, flat(by + fish.offset)) ? by + fish.offset : by;
                swim_towards(&pose, place, std::max(pace, glm::distance(pose.position, place)), dt.value);
                continue;
            }
            if ((fish.left -= dt) <= units::Seconds { })
            {
                gone.push_back(e);
                continue;
            }
            if (glm::distance(pose.position, fish.goal) < rates->paddled_there.value)
                for (i32 i = 0; i < rates->tries; ++i)
                {
                    const glm::vec2 try_at = flat(pose.position) + in_disc(&state.dice, rates->roam.value);
                    const auto height = over_water(ground, (try_at + flat(pose.position)) * 0.5f) ? fish_height(rates, ground, &state.dice, fish.kind, try_at) : std::nullopt;
                    if (height)
                    {
                        fish.goal = { try_at.x, *height, try_at.y };
                        break;
                    }
                }
            swim_towards(&pose, fish.goal, pace, dt.value);
        }
        for (const entt::entity e : gone)
            r.destroy(e);
    }

} // namespace rct3::simulation
