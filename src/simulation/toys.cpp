// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/toys.hpp"

#include "math/portable.hpp"
#include "random/generator.hpp"
#include "simulation/components.hpp"

#include <algorithm>
#include <vector>

namespace rct3::simulation
{

    bool edible(const Toy* toy)
    {
        return toy->fit.plant_eaters != toy->fit.meat_eaters && !toy->fit.strong;
    }

    bool suits(const entt::registry* r, entt::entity animal, const Toy* toy)
    {
        const bool hunts = r->all_of<Hunter>(animal);
        if ((toy->fit.meat_eaters && !hunts) || (toy->fit.plant_eaters && hunts))
            return false;
        if (!toy->fit.strong)
            return true;
        const auto* danger = r->try_get<Danger>(animal);
        const auto* a = r->try_get<Animal>(animal);
        return danger != nullptr && a != nullptr && danger->by_age[(a->adult ? 0u : 2u) + (a->male ? 0u : 1u)] >= kToyRates.strong;
    }

    entt::entity add_toy(SimWorld* world, const Toy* toy, glm::vec3 at)
    {
        const entt::entity e = world->registry.create();
        world->registry.emplace<Toy>(e, *toy);
        world->registry.emplace<Pose>(e, Pose { .position = at, .was = at });
        return e;
    }

    void remove_toy(SimWorld* world, entt::entity toy)
    {
        auto& r = world->registry;
        const Toy* t = r.valid(toy) ? r.try_get<Toy>(toy) : nullptr;
        if (t == nullptr)
            return;
        if (Animal* a = r.valid(t->player) ? r.try_get<Animal>(t->player) : nullptr; a != nullptr && a->job == AnimalJob::PlayingWithToy)
        {
            a->job = AnimalJob::Idle;
            a->busy = { };
        }
        r.destroy(toy);
    }

    void step_toys(SimWorld* world, const AnimalGround* ground, units::Seconds dt)
    {
        const auto& k = kToyRates;
        auto& r = world->registry;
        const auto flat = [](glm::vec3 v) { return glm::vec2 { v.x, v.z }; };
        std::vector<entt::entity> worn;
        for (auto [e, toy, pose] : r.view<Toy, Pose>().each())
        {
            pose.was = pose.position;
            // Sliding after a hit, slowing, and stopped at the edge of its enclosure or of the ground animals walk.
            if (const f32 speed = glm::length(toy.sliding); speed > 0)
            {
                const glm::vec2 next = flat(pose.position) + toy.sliding * dt.value;
                const bool inside = (!ground->enclosure || ground->enclosure(next) == toy.enclosure) && (!ground->walkable || ground->walkable(next));
                if (inside)
                    pose.position = { next.x, ground->height ? ground->height(next) : pose.position.y, next.y };
                toy.sliding = inside ? toy.sliding * std::max(0.0f, 1 - k.drag.value * dt.value / speed) : glm::vec2 { 0.0f };
            }
            Animal* player = r.valid(toy.player) ? r.try_get<Animal>(toy.player) : nullptr;
            if (player == nullptr || player->job != AnimalJob::PlayingWithToy || player->enclosure != toy.enclosure)
                toy.player = entt::null;
            if (toy.player == entt::null)
            {
                // Free, now and then it calls the nearest animal standing about near it that it suits and that wants
                // for nothing; never from where none can walk.
                toy.call.value -= dt.value;
                if (toy.call.value > 0 || !toy.enclosure)
                    continue;
                toy.call = k.calls;
                if (ground->walkable && !ground->walkable(flat(pose.position)))
                    continue;
                f32 nearest = k.reach.value;
                for (const auto [a, animal, at] : r.view<const Animal, const Pose>(entt::exclude<Held>).each())
                {
                    const bool content = std::max({ animal.hunger.value, animal.thirst.value, animal.tiredness.value }) < kAnimalRates.wants.value;
                    if (const f32 d = glm::distance(flat(at.position), flat(pose.position)); animal.job == AnimalJob::Idle && !animal.escaped && animal.enclosure == toy.enclosure && !animal.due && content && d < nearest && suits(&r, a, &toy))
                    {
                        nearest = d;
                        toy.player = a;
                    }
                }
                if (toy.player == entt::null)
                    continue;
                Animal& called = r.get<Animal>(toy.player);
                called.job = AnimalJob::PlayingWithToy;
                called.goal = pose.position;
                called.busy = k.give_up;
                toy.hit = k.hits;
                continue;
            }
            // Played with: the animal follows it about, and gives up when it cannot get to it for a while.
            player->goal = pose.position;
            Pose& their = r.get<Pose>(toy.player);
            if (glm::distance(flat(their.position), flat(pose.position)) > k.touch.value)
            {
                player->busy.value -= dt.value;
                if (player->busy.value <= 0)
                {
                    player->job = AnimalJob::Idle;
                    player->busy = { };
                    toy.player = entt::null;
                }
                continue;
            }
            player->busy = k.give_up;
            their.heading.value = math::atan2(pose.position.x - their.position.x, pose.position.z - their.position.z);
            toy.hit.value -= dt.value;
            if (toy.hit.value > 0)
                continue;
            toy.hit = k.hits;
            random::RandomState& dice = r.get<Dice>(toy.player).state;
            if (edible(&toy))
                player->hunger.value = std::max(0.0f, player->hunger.value - k.bite.value);
            else
            {
                const glm::vec2 away = flat(pose.position) - flat(their.position);
                toy.sliding = (glm::length(away) > 0 ? glm::normalize(away) : glm::vec2 { 0, 1 }) * k.knock.value;
                player->health.value = std::min(1.0f, player->health.value + k.cheer.value);
            }
            toy.condition.value -= toy.wear.value;
            constexpr f32 kWornThrough = 1e-4f; // What rounding leaves of a toy its uses have worn through
            const bool attacks = toy.fit.meat_eaters && toy.fit.strong;
            if (toy.condition.value <= kWornThrough || (!attacks && random::chance(&dice, k.stop.value)))
            {
                player->job = AnimalJob::Idle;
                player->busy = { };
                toy.player = entt::null;
            }
            if (toy.condition.value <= kWornThrough)
                worn.push_back(e);
        }
        r.destroy(worn.begin(), worn.end());
    }

} // namespace rct3::simulation
