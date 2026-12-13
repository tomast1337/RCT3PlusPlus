// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/show_off.hpp"

#include "math/portable.hpp"
#include "random/generator.hpp"
#include "simulation/components.hpp"
#include "simulation/galleries.hpp"
#include "simulation/systems.hpp"

#include <algorithm>
#include <array>
#include <vector>

namespace rct3::simulation
{

    void step_show_off(SimWorld* world, const AnimalGround* ground, units::Seconds dt)
    {
        const auto& k = kShowOffRates;
        auto& r = world->registry;
        const auto flat = [](glm::vec3 v) { return glm::vec2 { v.x, v.z }; };

        // 1. Those on their way or at the spot: there, they face the windows and show off till their time is up.
        std::vector<entt::entity> done;
        for (auto [e, showing, animal, pose] : r.view<ShowingOff, Animal, Pose>().each())
        {
            const Gallery* gallery = r.valid(showing.gallery) ? r.try_get<Gallery>(showing.gallery) : nullptr;
            const bool walking = animal.job == AnimalJob::Strolling && animal.goal == showing.spot;
            const bool standing = animal.job == AnimalJob::Idle && flat(pose.position) == flat(showing.spot);
            if (gallery == nullptr || animal.escaped || (!walking && !standing) || (showing.there && !standing))
            {
                done.push_back(e);
                continue;
            }
            if (standing && !showing.there)
            {
                showing.there = true;
                animal.busy = k.show;
            }
            if (showing.there)
            {
                pose.heading.value = math::atan2(-gallery->window.x, -gallery->window.y);
                if (animal.busy.value <= dt.value)
                    done.push_back(e);
            }
        }
        for (const entt::entity e : done)
            r.remove<ShowingOff>(e);

        // 2. Every few seconds each open gallery with a spot free may call an animal standing about in its enclosure
        // that wants for nothing to a free spot it can stand on.
        if (world->tick % ticks(k.calls.value) != 0)
            return;
        for (const auto [g, gallery, attraction] : r.view<const Gallery, const Attraction>().each())
        {
            if (!gallery.enclosure || !attraction.open || !attraction.entrance)
                continue;
            std::array<bool, 2> taken { }; // Its two spots
            for (const auto [e, showing] : r.view<const ShowingOff>().each())
                if (showing.gallery == g)
                    taken[showing.place % taken.size()] = true;
            const auto free = std::ranges::find(taken, false);
            if (free == taken.end())
                continue;
            std::vector<entt::entity> idle;
            for (const auto [a, animal, pose, dice] : r.view<const Animal, const Pose, const Dice>(entt::exclude<Held, ShowingOff>).each())
            {
                const bool content = std::max({ animal.hunger.value, animal.thirst.value, animal.tiredness.value }) < kAnimalRates.wants.value;
                if (animal.job == AnimalJob::Idle && !animal.escaped && animal.enclosure == gallery.enclosure && !animal.due && content)
                    idle.push_back(a);
            }
            if (idle.empty())
                continue;
            const entt::entity a = idle[random::below(&r.get<Dice>(idle.front()).state, idle.size())];
            random::RandomState& dice = r.get<Dice>(a).state;
            if (!random::chance(&dice, k.chance.value))
                continue;
            const u8 place = static_cast<u8>(free - taken.begin());
            const f32 tile = world->paths.tile_size;
            const glm::vec2 side { -gallery.window.y, gallery.window.x };
            const glm::vec2 spot = flat(world->paths.centre(*attraction.entrance)) + gallery.window * (k.inside.value * tile) + side * ((place == 0 ? -1.0f : 1.0f) * k.apart.value * tile);
            if ((ground->enclosure && ground->enclosure(spot) != gallery.enclosure) || (ground->walkable && !ground->walkable(spot)))
                continue;
            Animal& animal = r.get<Animal>(a);
            const glm::vec3 there { spot.x, ground->height ? ground->height(spot) : r.get<const Pose>(a).position.y, spot.y };
            animal.job = AnimalJob::Strolling;
            animal.goal = there;
            r.emplace<ShowingOff>(a, ShowingOff { .gallery = g, .place = place, .spot = there, .second_motion = random::chance(&dice, 0.5) });
        }
    }

} // namespace rct3::simulation
