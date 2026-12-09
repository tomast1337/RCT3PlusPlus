// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/park/patrol.hpp"

#include "core/types.hpp"
#include "park/camera.hpp"
#include "park/object/pick.hpp"
#include "park/terrain_mesh.hpp"
#include "scene/park/scene.hpp"
#include "simulation/actions/queue.hpp"
#include "simulation/components.hpp"
#include "simulation/staff/patrol.hpp"
#include "simulation/systems.hpp"
#include "ui/screens/info/person.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <vector>

namespace rct3::scene::park
{

    namespace
    {
        constexpr f32 kShownAlpha = 0.45f;
        constexpr f32 kOthersAlpha = 0.25f;
        constexpr f32 kPatrolLift = 0.05f; ///< Over the ground or the path, so the tint is not lost in it

        glm::vec3 role_colour(simulation::StaffRole role)
        {
            switch (role)
            {
                case simulation::StaffRole::Handyman:
                    return { 0.3f, 0.6f, 1.0f };
                case simulation::StaffRole::Mechanic:
                    return { 1.0f, 0.6f, 0.2f };
                case simulation::StaffRole::Guard:
                    return { 0.9f, 0.2f, 0.2f };
                default:
                    return { 0.6f, 1.0f, 0.4f };
            }
        }

        std::optional<glm::ivec2> tile_at(const ParkScene* scene, ui::Point at, ui::Point size)
        {
            if (size.x <= 0 || size.y <= 0)
                return std::nullopt;
            const glm::vec2 ndc { 2 * at.x / size.x - 1, 1 - 2 * at.y / size.y };
            const rct3::park::Ray ray = rct3::park::view_ray(&scene->camera, size.x / size.y, ndc);
            const auto distance = rct3::park::object::ground_hit(ray, &scene->grid);
            if (!distance)
                return std::nullopt;
            const glm::vec3 hit = ray.origin + ray.direction * *distance;
            const glm::ivec2 tile { static_cast<i32>(std::floor((hit.x - scene->grid.origin_x) / scene->grid.tile_size_x)), static_cast<i32>(std::floor((hit.z - scene->grid.origin_z) / scene->grid.tile_size_z)) };
            return scene->grid.contains(tile.x, tile.y) ? std::optional(tile) : std::nullopt;
        }

        using PathHeights = std::map<std::pair<i32, i32>, f32>; ///< Of the highest path on each tile with paths

        void add_area(rct3::park::TerrainMesh* mesh, const save::model::TerrainGrid* grid, const PathHeights* heights, const simulation::staff::Patrol* patrol, glm::vec4 colour)
        {
            for (const glm::ivec2 tile : patrol->tiles)
            {
                // Over the highest path on the tile, else over the ground at each corner.
                const auto on = heights->find({ tile.x, tile.y });
                const f32 path = on != heights->end() ? on->second : -std::numeric_limits<f32>::infinity();
                const auto first = static_cast<u32>(mesh->vertices.size());
                for (const glm::vec2 corner : { glm::vec2 { 0, 0 }, glm::vec2 { 1, 0 }, glm::vec2 { 1, 1 }, glm::vec2 { 0, 1 } })
                {
                    const f32 x = grid->origin_x + (static_cast<f32>(tile.x) + corner.x) * grid->tile_size_x;
                    const f32 z = grid->origin_z + (static_cast<f32>(tile.y) + corner.y) * grid->tile_size_z;
                    const f32 y = std::max(grid->height_at(x, z).value_or(0.0f), path) + kPatrolLift;
                    mesh->vertices.push_back({ .position = { x, y, z }, .colour = colour, .normal = { 0, 1, 0 } });
                }
                for (const u32 i : { 0u, 2u, 1u, 0u, 3u, 2u })
                    mesh->indices.push_back(first + i);
            }
        }
    } // namespace

    entt::entity shown_staff(const ParkScene* scene)
    {
        if (!scene->simulate || !scene->shown_person || *scene->shown_person >= scene->shown_people.size())
            return entt::null;
        const ShownPerson& p = scene->shown_people[*scene->shown_person];
        return p.staff && scene->sim.registry.valid(p.guest) && scene->sim.registry.all_of<simulation::Staff>(p.guest) ? p.guest : entt::null;
    }

    bool painting_patrol(const ParkScene* scene)
    {
        return scene->painting_patrol && shown_staff(scene) != entt::null;
    }

    bool paint_patrol(ParkScene* scene, ui::Point at, ui::Point size, bool down)
    {
        const entt::entity staff = shown_staff(scene);
        if (!down || !scene->painting_patrol || staff == entt::null)
        {
            scene->patrol_tile.reset();
            // And again once its last step is in.
            scene->info_after_actions |= scene->patrol_stroke.has_value();
            return std::exchange(scene->patrol_stroke, std::nullopt).has_value();
        }
        const auto tile = tile_at(scene, at, size);
        if (!tile || scene->patrol_tile == tile)
            return false;
        scene->patrol_tile = tile;
        if (!scene->patrol_stroke)
        {
            // Adds, unless it starts on the area.
            const auto* patrol = scene->sim.registry.try_get<simulation::staff::Patrol>(staff);
            scene->patrol_stroke = patrol == nullptr || !std::ranges::contains(patrol->tiles, *tile);
        }
        const i32 across = ui::screens::info::kPatrolBrushes.at(static_cast<usize>(std::clamp(scene->patrol_brush, 0, static_cast<i32>(ui::screens::info::kPatrolBrushes.size()) - 1)));
        const save::model::PeopleObjectId worker = scene->people.staff.at(scene->shown_people.at(*scene->shown_person).saved).person.id;
        simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::PaintPatrol { .worker = worker, .tile = *tile, .across = across, .add = *scene->patrol_stroke });
        return false;
    }

    void copy_patrol(ParkScene* scene)
    {
        if (shown_staff(scene) != entt::null)
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::CopyPatrol { .worker = scene->people.staff.at(scene->shown_people.at(*scene->shown_person).saved).person.id });
    }

    void draw_patrol(render::Device* device, const ParkScene* scene, glm::mat4 transform, const render::SceneLight* light)
    {
        const entt::entity shown = shown_staff(scene);
        if (shown == entt::null)
            return;
        PathHeights heights;
        for (const simulation::PathNode& n : scene->sim.paths.nodes())
        {
            auto [at, _] = heights.try_emplace({ n.tile.col, n.tile.row }, n.height);
            at->second = std::max(at->second, n.height);
        }
        rct3::park::TerrainMesh mesh;
        // The others first and faint, then the shown one's over them.
        const auto& r = scene->sim.registry;
        for (const auto [e, staff, patrol] : r.view<const simulation::Staff, const simulation::staff::Patrol>().each())
            if (e != shown)
                add_area(&mesh, &scene->grid, &heights, &patrol, glm::vec4(role_colour(staff.role), kOthersAlpha));
        if (const auto* patrol = r.try_get<simulation::staff::Patrol>(shown))
            add_area(&mesh, &scene->grid, &heights, patrol, glm::vec4(role_colour(r.get<simulation::Staff>(shown).role), kShownAlpha));
        if (mesh.indices.empty())
            return;
        const auto vertices = device->allocate_transient(std::as_bytes(std::span(mesh.vertices)));
        const auto indices = device->allocate_transient(std::as_bytes(std::span(mesh.indices)));
        if (!vertices || !indices)
            return;
        render::DrawCommand draw;
        draw.pipeline = scene->ground_pipeline;
        draw.vertices = *vertices;
        draw.indices = *indices;
        draw.index_type = render::IndexType::U32;
        draw.first = 0;
        draw.count = static_cast<u32>(mesh.indices.size());
        draw.transform = transform;
        draw.texture = scene->blank;
        draw.light = *light;
        device->draw(draw);
    }

} // namespace rct3::scene::park
