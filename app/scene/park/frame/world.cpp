// SPDX-License-Identifier: GPL-3.0-or-later
#include "save/model/world.hpp"

#include "core/types.hpp"
#include "park/animal_walk.hpp"
#include "park/chain_lifts.hpp"
#include "park/daylight.hpp"
#include "park/object/models.hpp"
#include "park/sky/look.hpp"
#include "profiling/profiler.hpp"
#include "save/model/people.hpp"
#include "save/model/rides.hpp"
#include "scene/enclosure_tools.hpp"
#include "scene/park/animal_sale.hpp"
#include "scene/park/attraction_state.hpp"
#include "scene/park/camera_controls.hpp"
#include "scene/park/camera_recorder.hpp"
#include "scene/park/debug_tab.hpp"
#include "scene/park/deleting.hpp"
#include "scene/park/footpaths.hpp"
#include "scene/park/frame/steps.hpp"
#include "scene/park/ground.hpp"
#include "scene/park/holding.hpp"
#include "scene/park/info_panel.hpp"
#include "scene/park/map_view.hpp"
#include "scene/park/mixmaster.hpp"
#include "scene/park/patrol.hpp"
#include "scene/park/people.hpp"
#include "scene/park/questions.hpp"
#include "scene/park/refresh.hpp"
#include "scene/park/ride_camera.hpp"
#include "scene/park/setup.hpp"
#include "scene/park/view.hpp"
#include "scene/park/water.hpp"
#include "scene/pool_tools.hpp"
#include "scene/track/building.hpp"
#include "scene/track/trains.hpp"
#include "scene/zoo_animals.hpp"
#include "simulation/challenges.hpp"
#include "simulation/fence_wear.hpp"
#include "simulation/guests.hpp"
#include "simulation/holding.hpp"
#include "simulation/parties.hpp"
#include "simulation/rides.hpp"
#include "simulation/staff/patrol.hpp"
#include "simulation/stalls.hpp"
#include "simulation/swimming.hpp"
#include "simulation/weather_cycle.hpp"
#include "ui/screens/info/attraction.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <cmath>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace rct3::scene::park::frame
{

    namespace
    {

        constexpr units::TurnRate kViewTurn { 0.15f }; ///< The round view turns round its attraction at

        /// The people as the map draws them.
        rct3::park::MapPeople map_people(std::span<const ShownPerson> shown_people, const simulation::SimWorld* sim)
        {
            rct3::park::MapPeople shown;
            shown.people.reserve(shown_people.size());
            for (const ShownPerson& p : shown_people)
                shown.people.push_back({ { p.pose.world[3].x, p.pose.world[3].z }, p.staff });
            for (const auto [_, patrol] : sim->registry.view<const simulation::staff::Patrol>().each())
                shown.patrol_tiles.insert(shown.patrol_tiles.end(), patrol.tiles.begin(), patrol.tiles.end());
            return shown;
        }

    } // namespace

    glm::vec3 refresh_view_and_objects(render::Device* device, ParkScene* scene, const ui::InterfaceAssets* assets, units::Seconds elapsed)
    {
        // A slide built up to a pool, or taken away, opens or closes its railing there.
        if (!scene->pools.squares.empty() && pool_openings(scene) != scene->pool_openings)
            pools_changed(device, scene, assets);
        scene->view_camera.yaw += kViewTurn.value * elapsed.value;
        if (scene->shown_person && *scene->shown_person < scene->shown_people.size())
            scene->view_camera = person_view(scene, *scene->shown_person, scene->view_camera.yaw);
        if (scene->shown_animal)
            scene->view_camera = animal_view(scene, *scene->shown_animal, scene->view_camera.yaw);
        const glm::vec3 viewer = rct3::park::eye(&scene->camera, scene->seat);
        profiling::section("Objects", [&] { refresh_objects(device, scene, viewer, elapsed); });
        if (scene->billboards_eye != viewer)
        {
            const profiling::Scope zone("Billboards");
            for (ObjectChunk& chunk : scene->object_chunks)
                for (ShownObjects* shown : { &chunk.steady, &chunk.finer, &chunk.coarser })
                    rct3::park::object::face_billboards(&shown->billboards, viewer);
            scene->billboards_eye = viewer;
        }
        return viewer;
    }

    void advance_park_effects(render::Device* device, ParkScene* scene, const config::game::GameOptions* options, glm::vec3 viewer, units::Seconds elapsed)
    {
        scene->clock += elapsed.value;
        const units::Seconds park_time { elapsed.value * simulation::time_factor(scene->park.speed) };
        scene->park_clock += park_time.value;
        scene->people_clock += park_time.value / simulation::current_guest_slowdown(&scene->sim);
        scene->chain_shifts.resize(scene->rides.rides.size());
        for (usize i = 0; i < scene->chain_shifts.size(); ++i)
            scene->chain_shifts[i] = rct3::park::chain_shift(scene->chain_shifts[i], scene->rides.rides[i].options.lift_speed.value, park_time.value);
        update_park_fireworks(scene, park_time);
        advance_park_particles(&scene->particles, park_time, viewer, static_cast<usize>(options->get(config::game::GameOption::ParticleBudget)));
        // The software backend draws no screen-wide effects (glow, shafts in the air, occlusion, drops on the lens)
        // and no mirrored scene: its water mirrors only the sky's colour.
        const bool software = device->backend() == render::Backend::Software;
        scene->water.look = water_look(options);
        scene->water.look.reflection = scene->water.look.reflection && !software;
        scene->shadows = options->choice(config::game::GameOption::Shadows);
        // Nor a second shadow map to blend: its shadows step with the sun.
        scene->blend_shadows = options->flag(config::game::GameOption::BlendShadows) && !software;
        scene->blend_band = options->get(config::game::GameOption::DetailBlendBand);
        scene->level_scales = level_scales(options);
        scene->bloom = options->flag(config::game::GameOption::Bloom) && !software;
        scene->light_shafts = options->flag(config::game::GameOption::LightShafts) && !software;
        scene->ambient_occlusion = options->flag(config::game::GameOption::AmbientOcclusion) && !software;
        scene->sharpen.reset();
        if (options->choice(config::game::GameOption::Upscaling) > 0 && !software)
            scene->sharpen = options->get(config::game::GameOption::Sharpness);
        scene->surface_detail = options->choice(config::game::GameOption::SurfaceDetail);
        scene->fireworks.occluded = options->flag(config::game::GameOption::LaserOcclusion);
        if (const auto detail = static_cast<rct3::park::WaterfallDetail>(options->choice(config::game::GameOption::WaterfallDetail)); detail != scene->waterfalls.detail)
        {
            scene->waterfalls.detail = detail;
            refresh_park_waterfalls(device, &scene->waterfalls, scene->footpaths.waterfalls, &scene->water.surface);
        }
        advance_park_water(&scene->water, park_time);
        rct3::park::pools::drop_spent_waves(&scene->drawn_waves, scene->park_clock);
        rct3::park::pools::drop_spent_waves(&scene->rings, scene->park_clock);
        scene->water.pool_waves = scene->machine_waves;
        scene->water.pool_waves.insert(scene->water.pool_waves.end(), scene->drawn_waves.begin(), scene->drawn_waves.end());
        scene->water.pool_waves.insert(scene->water.pool_waves.end(), scene->rings.begin(), scene->rings.end());
        profiling::section("LensWater", [&] {
            using save::model::WeatherType;
            const WeatherType w = scene->park.weather;
            std::optional<std::pair<usize, u32>> splashes;
            if (scene->riding && *scene->riding < scene->car_waters.size())
                splashes = std::pair { *scene->riding, scene->car_waters[*scene->riding].splashes };
            const LensSurroundings around {
                .view_projection = rct3::park::view_projection(&scene->camera, aspect(device), scene->seat, scene->seat_across),
                .eye = viewer,
                .aspect = aspect(device),
                .under_water = scene->water.eye_in.has_value(),
                .rain = w == WeatherType::LightRain  ? 1
                    : w == WeatherType::HeavyRain    ? 2
                    : w == WeatherType::Thunderstorm ? 3
                                                     : 0,
                .wind = scene->park.wind,
                .car_splashes = splashes,
            };
            // As the game has it, drops are drawn only where refraction is.
            advance_park_lens(&scene->lens, &around, options->flag(config::game::GameOption::WaterDroplets) && options->flag(config::game::GameOption::Refraction) && !software, elapsed);
        });
    }

    void place_people_and_animals(render::Device* device, ParkScene* scene, glm::vec3 viewer, units::Seconds elapsed)
    {
        profiling::section("People", [&] { refresh_people(scene, viewer, rct3::park::view_projection(&scene->camera, aspect(device), scene->seat, scene->seat_across), elapsed); });
        profiling::section("ZooAnimals", [&] { place_animals(scene, viewer); });
        profiling::section("WildBirds", [&] { place_wild_birds(scene); });
    }

    void show_time_of_day(ParkScene* scene, glm::vec3 viewer)
    {
        const simulation::DayClock& day = scene->day_clock;
        const auto faded_light = rct3::park::daylight(day.faded);
        const auto shown_light = rct3::park::daylight(day.shown);
        const rct3::park::Daylight light = rct3::park::mixed(&shown_light, &faded_light, day.fade);
        scene->light = { .sun_direction = light.sun_direction, .sun = light.sun, .sky = light.sky, .ground = light.ground };
        const f32 column = rct3::park::sky::sky_column(day.shown);
        const f32 faded = rct3::park::sky::sky_column(day.faded);
        const f32 night = glm::mix(rct3::park::sky::sky_darkness(day.shown), rct3::park::sky::sky_darkness(day.faded), day.fade);
        scene->darkness = night;
        const rct3::park::sky::SkyView sky_view { .eye = viewer, .radius = kSkyRadius, .day = column, .faded_day = faded, .fade = day.fade, .night = night, .time = { scene->park_clock }, .tint = rct3::park::weathered(glm::vec3(1.0f), &scene->weather_look, 0.6f), .overcast = scene->weather_look.gloom };
        rct3::park::sky::sky_mesh(&scene->sky, &sky_view, &scene->sky_mesh);
        if (!scene->horizon_band.empty())
        {
            const glm::vec4 c = glm::mix(rct3::park::sky::band_colour(scene->horizon_band, column), rct3::park::sky::band_colour(scene->horizon_band, faded), day.fade);
            scene->horizon = { c.r, c.g, c.b, c.a };
        }
        // Clouds hide the sun most and grey the sky; a stroke lights everything up.
        const rct3::park::WeatherLook& weather = scene->weather_look;
        scene->light.sun = rct3::park::weathered(scene->light.sun, &weather, 1);
        scene->light.sky = rct3::park::weathered(scene->light.sky, &weather, 0.5f);
        scene->light.ground = rct3::park::weathered(scene->light.ground, &weather, 0.5f);
        const glm::vec3 horizon = rct3::park::weathered({ scene->horizon.r, scene->horizon.g, scene->horizon.b }, &weather, 0.5f);
        scene->horizon = { horizon.r, horizon.g, horizon.b, scene->horizon.a };
        // Far land fades into the horizon's colour, sooner in rain. Chosen by eye.
        constexpr f32 kRainHaze = 2.5f;
        scene->light.haze = horizon;
        scene->light.haze_rate = scene->haze_rate * (1 + kRainHaze * weather.rain);
        scene->light.surface_detail = scene->surface_detail;
    }

    void refresh_enclosures(render::Device* device, ParkScene* scene, const ui::InterfaceAssets* assets)
    {
        // The enclosures' gates swing apart from the fixed fence, by their motions ...Close and ...Open, each held at
        // its end. Those over a step in the ground stand still in their taller look.
        // shortcut: a swinging gate stands upright where the ground leans; lean it as the fixed pieces do if gates
        // on slopes show it.
        if (std::exchange(scene->fences_stale, false))
            enclosures_changed(scene, assets);
        // Which enclosure tiles animals may walk on, from what stands in the enclosures: their own houses and toys
        // are walked into, and a safari ride's track is walked over where it lies low.
        if (std::exchange(scene->walk_stale, false) && !scene->enclosures.tiles.empty())
        {
            std::unordered_set<u64> safari_pieces;
            for (usize i = 0; i < scene->rides.rides.size() && i < scene->track_rules.size(); ++i)
                if (scene->track_rules[i].crosses_enclosures && !scene->rides.rides[i].base.demolished && scene->rides.rides[i].track)
                    for (const save::model::TrackPiece& p : scene->rides.rides[i].track->pieces)
                        safari_pieces.insert(p.scenery);
            // shortcut: only what stands on an enclosure's tile counts; take in items over several tiles reaching in
            // from outside if animals are seen walking through them.
            std::vector<save::model::PlacedObject> standing;
            std::vector<save::model::PlacedObject> safari;
            for (const save::model::PlacedObject& o : scene->objects)
                if (!o.hidden && scene->enclosures.at(o.col, o.row) && !o.overlay.starts_with("Enclosures/"))
                    (safari_pieces.contains(o.id) ? safari : standing).push_back(o);
            const auto safari_solids = rct3::park::path::solid_tiles(safari, &scene->models, &scene->grid);
            const auto standing_solids = rct3::park::path::solid_tiles(standing, &scene->models, &scene->grid);
            rct3::park::animal_walkable(&scene->animal_walkable, &scene->enclosures, &scene->grid, &standing_solids, &safari_solids, scene->footpaths.paths, scene->footpaths.water.bodies);
            scene->animal_tiles.stale = true;
        }
        if (std::exchange(scene->gates_stale, false))
        {
            std::erase_if(scene->boned_rides, [&](const ParkScene::BonedRide& b) { return b.ride == entt::null && b.gate && scene->objects[b.object.value].hidden; });
            for (usize k = 0; k < scene->objects.size(); ++k)
            {
                const save::model::PlacedObject& o = scene->objects[k];
                const auto model = scene->models.find(rct3::park::object::model_ref(&o));
                if (o.hidden || !o.symbol.ends_with("Gate") || model == scene->models.end() || !model->second.rig || scene->stepped_panels.contains(o.id) || !std::ranges::contains(scene->enclosure_panels, o.id) || std::ranges::contains(scene->boned_rides, save::model::PlacedObjectIndex { k }, &ParkScene::BonedRide::object))
                    continue;
                const auto& names = model->second.animation_names;
                const auto opening = std::ranges::find_if(names, [](const std::string& n) { return n.ends_with("Open"); });
                const auto shutting = std::ranges::find_if(names, [](const std::string& n) { return n.ends_with("Close"); });
                if (opening == names.end() || shutting == names.end())
                    continue;
                const auto open = static_cast<usize>(opening - names.begin());
                const auto shut = static_cast<usize>(shutting - names.begin());
                ParkScene::BonedRide& boned = scene->boned_rides.emplace_back();
                boned.object = save::model::PlacedObjectIndex { k };
                boned.placed = rct3::park::object::placed_transform(&o, &model->second, &scene->grid, &scene->fitted);
                auto [meshes, bones] = rct3::park::boned_meshes(&o, &model->second, &scene->grid);
                boned.mesh = std::move(meshes);
                boned.bones = std::move(bones);
                boned.first_seat = scene->seat_carriers.size();
                boned.reach = scene->grid.tile_size_x;
                boned.gate = { shut, open, open, shut };
                add_textures(device, scene, boned.mesh.mesh.batches);
            }
            scene->levels = { };
            scene->since_rebuild = kObjectRebuildInterval;
        }
    }

    void update_overlays(render::Device* device, ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, units::Seconds elapsed)
    {
        ui::Desktop& desktop = *scene->desktop;
        update_view_lines(device, scene);
        if (auto heights = desktop.root().find_as<ui::widgets::WorldLabels>(kHeightsName))
        {
            const ui::Rect view = desktop.root().rect();
            heights->labels = height_labels(scene, { view.width(), view.height() }, info_units(assets, options).distance);
            // While the park bar's highlights are on, the people the player picked have their name and what
            // they are doing floating over them.
            if (const auto bar = desktop.root().find_as<ui::screens::park_view::ParkBar>(kBarName); bar && bar->highlights() && view.width() > 0 && view.height() > 0)
            {
                constexpr units::Distance kHighlightLift { 2.4f }; ///< Chosen by eye: over their feet, clear of their head
                const glm::mat4 camera = rct3::park::view_projection(&scene->camera, view.width() / view.height());
                for (const ShownPerson& p : scene->shown_people)
                {
                    const ui::screens::info::PersonFacts f { .guest = p.staff ? nullptr : &scene->people.guests[p.saved], .staff = p.staff ? &scene->people.staff[p.saved] : nullptr, .people = &scene->people, .rides = &scene->rides };
                    if (!f.person()->highlight)
                        continue;
                    const glm::vec4 clip = camera * (p.pose.world * glm::vec4(0, kHighlightLift.value, 0, 1));
                    const glm::vec2 ndc = glm::vec2(clip) / clip.w;
                    if (clip.w > 0 && std::abs(ndc.x) <= 1 && std::abs(ndc.y) <= 1)
                        heights->labels.push_back({ { (ndc.x + 1) / 2 * view.width(), (1 - ndc.y) / 2 * view.height() }, ui::screens::info::person_name(&f, &*assets->strings) + u"\n" + ui::screens::info::person_doing(&f, &*assets->strings) });
                }
            }
        }
        if (auto money = desktop.root().find_as<ui::widgets::MoneyFloaters>(kMoneyName))
        {
            const ui::Rect view = desktop.root().rect();
            const ui::Currency currency = ui::currency(&*assets->strings, options->choice(config::game::GameOption::Currency));
            money->floats = money_floats(scene, { view.width(), view.height() }, &currency, elapsed);
        }
        update_mixmaster(scene, assets);
        update_camera_recorder(scene, assets, elapsed);
        if (const auto picked = update_park_map(device, &scene->map, &desktop, &scene->grid, &scene->camera, aspect(device), [&] { return map_people(scene->shown_people, &scene->sim); }, elapsed))
        {
            scene->camera.target = { picked->x, scene->camera.target.y, picked->y };
            scene->camera = rct3::park::on_ground(scene->camera, &scene->grid);
        }
    }

} // namespace rct3::scene::park::frame
