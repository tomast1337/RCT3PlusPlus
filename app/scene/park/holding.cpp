// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/park/holding.hpp"

#include "core/types.hpp"
#include "park/boundary_fence.hpp"
#include "park/camera.hpp"
#include "park/object/pick.hpp"
#include "park/path/drag.hpp"
#include "park/water/surface.hpp"
#include "scene/park/scene.hpp"
#include "simulation/actions/action.hpp"
#include "simulation/actions/queue.hpp"
#include "simulation/animals.hpp"
#include "simulation/guests.hpp"
#include "simulation/holding.hpp"
#include "simulation/swimming.hpp"
#include "simulation/systems.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace rct3::scene::park
{

    bool pick_up_person(ParkScene* scene, usize shown)
    {
        if (shown >= scene->shown_people.size())
            return false;
        const simulation::actions::PickUp up { .who = scene->shown_people[shown].guest };
        const auto world = action_world(scene);
        if (!simulation::actions::check(&world, &up))
            return false;
        simulation::actions::ask(&scene->actions, &scene->sim, up);
        return true;
    }

    bool pick_up_animal(ParkScene* scene, entt::entity animal)
    {
        const simulation::actions::PickUp up { .who = animal };
        if (scene->holding)
            return false;
        const auto world = action_world(scene);
        if (!simulation::actions::check(&world, &up))
            return false;
        simulation::actions::ask(&scene->actions, &scene->sim, up);
        return true;
    }

    std::optional<glm::vec3> held_at(const ParkScene* scene, entt::entity who)
    {
        const auto& r = scene->sim.registry;
        if (!scene->holding || scene->holding->who != who || !scene->holding->spot || !r.valid(who) || !r.all_of<simulation::Held>(who))
            return std::nullopt;
        return *scene->holding->spot + glm::vec3 { 0, r.get<simulation::Held>(who).height.value, 0 };
    }

    bool hold_person(ParkScene* scene, ui::Point at, ui::Point size, Hold hold)
    {
        if (!scene->holding)
            return false;
        auto& r = scene->sim.registry;
        HeldPerson& held = *scene->holding;
        if (!r.valid(held.who) || !r.all_of<simulation::Held, simulation::Pose>(held.who))
        {
            scene->holding.reset();
            return false;
        }
        const bool animal = r.all_of<simulation::Animal>(held.who);
        const save::model::TerrainGrid& g = scene->grid;
        const auto tile_of = [&](glm::vec3 p) { return save::model::Tile { static_cast<i32>(std::floor((p.x - g.origin_x) / g.tile_size_x)), static_cast<i32>(std::floor((p.z - g.origin_z) / g.tile_size_z)) }; };
        if (hold == Hold::GiveBack)
        {
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::SetDown { .who = held.who, .at = held.from });
            scene->holding.reset();
            return true;
        }
        if (size.x > 0 && size.y > 0)
        {
            const glm::vec2 ndc { 2 * at.x / size.x - 1, 1 - 2 * at.y / size.y };
            const rct3::park::Ray ray = rct3::park::view_ray(&scene->camera, size.x / size.y, ndc);
            const auto ground = rct3::park::object::ground_hit(ray, &scene->grid);
            std::optional<glm::vec3> spot;
            bool allowed = false;
            // A path under the pointer, at the height the simulation walks it there; a crate goes on the ground.
            if (const auto under = animal ? std::nullopt : rct3::park::path::path_under(ray, scene->footpaths.paths, &scene->grid); under && std::abs(ray.direction.y) > 1e-6f)
            {
                const save::model::PathTile& p = scene->footpaths.paths[under->path_index];
                f32 nearest = std::numeric_limits<f32>::max();
                for (const simulation::PathNode& n : scene->sim.paths.nodes())
                {
                    const f32 t = (n.height - ray.origin.y) / ray.direction.y;
                    const glm::vec3 hit = ray.origin + ray.direction * t;
                    if (n.removed || n.tile.col != p.col || n.tile.row != p.row || t <= 0 || t >= nearest || std::floor((hit.x - scene->grid.origin_x) / scene->grid.tile_size_x) != static_cast<f32>(p.col) || std::floor((hit.z - scene->grid.origin_z) / scene->grid.tile_size_z) != static_cast<f32>(p.row))
                        continue;
                    nearest = t;
                    spot = hit;
                    allowed = scene->grid.contains(p.col, p.row) && rct3::park::owned_outright(&scene->grid.at(p.col, p.row));
                }
            }
            // A guest over a pool complex's water, paving or spa pool, nearer than any path: let go, they swim there.
            if (r.all_of<simulation::Visitor>(held.who) && std::abs(ray.direction.y) > 1e-6f)
            {
                const f32 half = scene->sim.paths.tile_size / 2;
                f32 nearest = spot ? glm::distance(ray.origin, *spot) / glm::length(ray.direction) : std::numeric_limits<f32>::max();
                for (const auto [e, pool] : r.view<const simulation::SwimPool>().each())
                    for (const auto* squares : { &pool.water, &pool.paved, &pool.spa })
                        for (const glm::vec3& square : *squares)
                        {
                            const f32 t = (square.y - ray.origin.y) / ray.direction.y;
                            const glm::vec3 hit = ray.origin + ray.direction * t;
                            if (t <= 0 || t >= nearest || std::abs(hit.x - square.x) > half || std::abs(hit.z - square.z) > half || !simulation::pool_door_at(&scene->sim, hit))
                                continue;
                            nearest = t;
                            spot = hit;
                            allowed = true;
                        }
            }
            if (!spot && ground)
            {
                spot = ray.origin + ray.direction * *ground;
                const auto [col, row] = tile_of(*spot);
                // shortcut: the park's lakes never take them, as nobody treads water there yet; let them in once they do.
                const auto water = rct3::park::water::water_hit(ray, &scene->water.surface);
                allowed = scene->grid.contains(col, row) && rct3::park::owned_outright(&scene->grid.at(col, row)) && !(water && *water < *ground + 1e-3f);
            }
            // Carried, they are only drawn there (held_at); the park sees them nowhere until set down.
            if (spot)
            {
                held.spot = spot;
                held.allowed = allowed;
            }
        }
        // Let go, they are no longer held once set down (show_changed_zoo).
        if (hold == Hold::PutDown && held.spot && held.allowed)
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::SetDown { .who = held.who, .at = *held.spot });
        return true;
    }

} // namespace rct3::scene::park
