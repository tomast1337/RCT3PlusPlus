// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/wild_birds.hpp"

#include "core/types.hpp"
#include "logging/log.hpp"
#include "park/water/fill.hpp"
#include "random/generator.hpp"
#include "scene/park/scene.hpp"
#include "scene/park/setup.hpp"
#include "simulation/systems.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <glm/gtc/matrix_transform.hpp>

namespace rct3::scene
{

    namespace
    {
        rct3::park::BirdMotion motion_of(const simulation::BirdRates* rates, const simulation::WildBird* bird, f32 clock)
        {
            using rct3::park::BirdMotion;
            const bool duck = bird->kind == simulation::BirdKind::Duck;
            switch (bird->job)
            {
                case simulation::BirdJob::Flying:
                    return BirdMotion::Fly;
                case simulation::BirdJob::Landing:
                    return duck ? BirdMotion::Land : BirdMotion::LandGround;
                case simulation::BirdJob::TakingOff:
                    return duck ? BirdMotion::TakeOff : BirdMotion::TakeOffGround;
                case simulation::BirdJob::Resting:
                    if (duck)
                        return BirdMotion::Swim;
                    return std::fmod(clock, rates->peck_cycle.value) < rates->peck_seconds.value ? BirdMotion::Peck : BirdMotion::Stand;
            }
            return BirdMotion::Fly;
        }
    } // namespace

    void load_wild_birds(render::Device* device, park::ParkScene* scene, const config::game::GameInstall* install)
    {
        DrawnBirds& drawn = scene->drawn_birds;
        const auto duck = install->find("Animals/Duck/Duck.common.ovl");
        const auto gull = install->find("Animals/Seagull/Seagull.common.ovl");
        if (duck)
            drawn.duck = rct3::park::read_bird_model(&*duck, "Body_D01_L1", "Duck");
        if (gull)
            drawn.gull = rct3::park::read_bird_model(&*gull, "Body_SG01_L1", "Seagull");
        // The fish swim in their one motion; read as birds, it stands in for every motion.
        if (const auto mackerel = install->find("Animals/Fish/Mackeral.common.ovl"))
            drawn.mackerel = rct3::park::read_bird_model(&*mackerel, "Mackeral", "mackeral");
        if (const auto ray = install->find("Animals/Ray/Ray.common.ovl"))
            drawn.ray = rct3::park::read_bird_model(&*ray, "Ray_L1", "ray");
        if (const auto shark = install->find("Animals/Shark/Shark.common.ovl"))
            drawn.shark = rct3::park::read_bird_model(&*shark, "Shark_L1", "shark");
        rct3::park::ground::GroundImages images;
        for (const auto* model : { &drawn.duck, &drawn.gull, &drawn.mackerel, &drawn.ray, &drawn.shark })
            if (*model)
                images.emplace((*model)->picture_key, (*model)->picture);
        if (images.empty())
            return;
        park::fit_texture_detail(scene, &images);
        if (auto uploaded = ui::upload_textures(device, &images))
            drawn.textures.merge(*uploaded);
        else
            logging::logger("park").warning("bird pictures: {}", uploaded.error());
    }

    void place_wild_birds(park::ParkScene* scene)
    {
        DrawnBirds& drawn = scene->drawn_birds;
        drawn.placed.clear();
        for (const auto [e, bird, pose] : scene->sim.registry.view<const simulation::WildBird, const simulation::Pose>().each())
        {
            const auto& model = bird.kind == simulation::BirdKind::Duck ? drawn.duck : drawn.gull;
            if (!model)
                continue;
            const simulation::Pose at = simulation::between_steps(&pose, scene->sim_time / simulation::kTickSeconds);
            const f32 offset = static_cast<f32>(entt::to_entity(e)) * scene->sim.bird_rates.motion_spread.value;
            const f32 clock = scene->park_clock + offset;
            const rct3::park::BirdMotion motion = motion_of(&scene->sim.bird_rates, &bird, clock);
            const bool once = !rct3::park::repeats(motion);
            drawn.placed.push_back({ .model = &*model, .motion = motion, .time = { once ? bird.busy.value : clock }, .palette = bird.palette, .world = glm::rotate(glm::translate(glm::mat4(1.0f), at.position), at.heading.value, glm::vec3(0.0f, 1.0f, 0.0f)) });
        }
        for (const auto [e, fish, pose] : scene->sim.registry.view<const simulation::WildFish, const simulation::Pose>().each())
        {
            const auto& model = fish.kind == simulation::FishKind::Mackerel ? drawn.mackerel : fish.kind == simulation::FishKind::Ray ? drawn.ray : drawn.shark;
            if (!model)
                continue;
            const simulation::Pose at = simulation::between_steps(&pose, scene->sim_time / simulation::kTickSeconds);
            const f32 clock = scene->park_clock + static_cast<f32>(entt::to_entity(e)) * scene->sim.bird_rates.motion_spread.value;
            drawn.placed.push_back({ .model = &*model, .motion = rct3::park::BirdMotion::Swim, .time = { clock }, .world = glm::rotate(glm::translate(glm::mat4(1.0f), at.position), at.heading.value, glm::vec3(0.0f, 1.0f, 0.0f)) });
        }
        // shortcut: every bird and fish is posed on the frame's thread, every frame; fine for the few dozen that come, move
        // to a worker if parks ever hold hundreds.
        drawn.mesh = rct3::park::bird_mesh(drawn.placed);
    }

    simulation::BirdGround bird_ground(const park::ParkScene* scene)
    {
        const save::model::TerrainGrid& g = scene->grid;
        // Lakes only: ducks never come down on a pool.
        const auto water_at = [scene, &g](glm::vec2 p) -> std::optional<f32> {
            const save::model::Tile tile { .col = static_cast<i32>(std::floor((p.x - g.origin_x) / g.tile_size_x)), .row = static_cast<i32>(std::floor((p.y - g.origin_z) / g.tile_size_z)) };
            const auto& bodies = scene->footpaths.water.bodies;
            const auto lake = std::ranges::find_if(bodies, [&](const save::model::WaterBody& b) { return g.contains(tile) && rct3::park::water::holds(&b, tile); });
            return lake != bodies.end() ? std::optional { lake->level } : std::nullopt;
        };
        const glm::vec2 low { g.origin_x, g.origin_z };
        const glm::vec2 high = low + glm::vec2 { static_cast<f32>(g.width) * g.tile_size_x, static_cast<f32>(g.height) * g.tile_size_z };
        // Two triangles to a tile: half a tile for each a lake holds.
        usize lake_triangles = 0;
        for (const save::model::WaterBody& b : scene->footpaths.water.bodies)
            lake_triangles += b.tris.size();
        return {
            .height = [&g](glm::vec2 p) { return g.height_at(p.x, p.y).value_or(0.0f); },
            .water = water_at,
            .water_spot = [water_at, low, high, tries = scene->sim.bird_rates.water_tries](random::RandomState& dice) -> std::optional<glm::vec2> {
                for (i32 i = 0; i < tries; ++i)
                {
                    const glm::vec2 p { static_cast<f32>(random::between(&dice, static_cast<f64>(low.x), static_cast<f64>(high.x))), static_cast<f32>(random::between(&dice, static_cast<f64>(low.y), static_cast<f64>(high.y))) };
                    if (water_at(p))
                        return p;
                }
                return std::nullopt;
            },
            .low = low,
            .high = high,
            .water_area = static_cast<f32>(lake_triangles) * g.tile_size_x * g.tile_size_z * 0.5f,
        };
    }

} // namespace rct3::scene
