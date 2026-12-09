// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/park/deleting.hpp"

#include "core/types.hpp"
#include "logging/log.hpp"
#include "scene/enclosure_tools.hpp"
#include "scene/park/ground.hpp"
#include "scene/park/questions.hpp"
#include "scene/park/ride_camera.hpp"
#include "scene/park/scene.hpp"
#include "scene/park/setup.hpp"
#include "scene/park/view.hpp"
#include "scene/track/laying.hpp"
#include "simulation/actions/queue.hpp"
#include "simulation/components.hpp"
#include "simulation/import_park.hpp"
#include "simulation/systems.hpp"

#include <algorithm>
#include <string>
#include <utility>

namespace rct3::scene::park
{

    void stop_deleting(ParkScene* scene)
    {
        if (auto panel = scene->desktop->root().find(kDeleteAreaName))
            panel->close();
        scene->deleting = DeleteTools { .drawn = scene->deleting.drawn }; // The marks go on the next frame
    }

    void ask_delete_props(ParkScene* scene, std::span<const save::model::PlacedObjectIndex> indices)
    {
        std::vector<u64> going;
        for (const save::model::PlacedObjectIndex i : indices)
        {
            const auto model = scene->models.find(rct3::park::object::model_ref(&scene->objects.at(i.value)));
            if (model != scene->models.end() && model->second.category == std::to_underlying(rct3::park::ItemCategory::ParkEntrance))
                scene->prizes.emplace_back(simulation::actions::kParkEntranceStays);
            else
                going.push_back(scene->objects[i.value].id);
        }
        if (!going.empty())
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::RemoveScenery { .objects = std::move(going) });
    }

    void demolish(ParkScene* scene, const ui::InterfaceAssets* assets, rct3::park::AttractionRef ref)
    {
        const save::model::AttractionCommon* base = attraction_common(scene, ref);
        if (base == nullptr || base->demolished)
            return;
        const bool ride = ref.kind == rct3::park::AttractionRef::Kind::Ride;
        if (ride && scene->building.ride == ref.ride())
            track::close_track_building(scene);
        stop_ride_placing(scene);
        // A tracked ride is worth its pieces, as its track's file prices them.
        if (const auto overlay = ride ? track::ride_track_overlay(scene, ref.ride()) : std::nullopt)
            (void)track::load_catalogue(&scene->building, &*overlay, assets);
        simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::DemolishAttraction { .attraction = base->id, .stall = !ride });
    }

    void show_changed_demolished(ParkScene* scene, const ui::InterfaceAssets* assets)
    {
        simulation::actions::Changed& changed = scene->actions.changed;
        for (const simulation::actions::DemolishedAttraction& gone : changed.demolished)
        {
            const auto in = [&](const auto& list) { return std::ranges::find(list, gone.attraction, [](const auto& a) { return a.base.id; }); };
            const auto ride = gone.stall ? scene->rides.rides.end() : in(scene->rides.rides);
            const auto stall = gone.stall ? in(scene->rides.stalls) : scene->rides.stalls.end();
            if (ride == scene->rides.rides.end() && stall == scene->rides.stalls.end())
                continue;
            const rct3::park::AttractionRef ref = gone.stall ? rct3::park::AttractionRef::of(save::model::StallIndex { static_cast<usize>(stall - scene->rides.stalls.begin()) }) : rct3::park::AttractionRef::of(save::model::RideIndex { static_cast<usize>(ride - scene->rides.rides.begin()) });
            const save::model::AttractionCommon& base = gone.stall ? stall->base : ride->base;
            std::optional<glm::vec3> at;
            for (const u64 id : gone.objects)
                if (const auto o = std::ranges::find(scene->objects, id, &save::model::PlacedObject::id); o != scene->objects.end())
                {
                    at = at.value_or(tile_point(&scene->grid, { o->col, o->row }));
                    const usize i = static_cast<usize>(o - scene->objects.begin());
                    std::erase_if(scene->boned_rides, [&](const ParkScene::BonedRide& b) { return b.object.value == i; });
                    scene->attractions.erase(id);
                }
            // Its fence, which the park built round it, goes with it.
            if (const auto fence = scene->ride_fence_pieces.find(base.id); !gone.stall && fence != scene->ride_fence_pieces.end())
            {
                for (save::model::PlacedObject& o : scene->objects)
                    if (std::ranges::contains(fence->second, o.id))
                        o.hidden = true;
                scene->ride_fence_pieces.erase(fence);
            }
            if (gone.simulated != entt::null)
            {
                scene->ride_cars.erase(gone.simulated);
                scene->ride_seats.erase(gone.simulated);
                scene->ride_seatings.erase(gone.simulated);
            }
            if (!gone.stall)
            {
                drop_ride_cars(scene, ref.ride());
                if (ref.index < scene->ride_entities.size())
                    scene->ride_entities[ref.index] = entt::null;
                rejoin_queues(scene, assets, ref.ride());
                if (ref.index < scene->track_rules.size() && scene->track_rules[ref.index].crosses_enclosures && !scene->enclosures.tiles.empty())
                    enclosures_changed(scene, assets); // Its gates close up
            }
            if (at)
                float_money(scene, *at, gone.back);
            if (scene->shown == ref)
            {
                scene->shown.reset();
                if (auto info = scene->desktop->root().find_as<ui::screens::info::InfoPanel>(kInfoName))
                    info->hide();
            }
            logging::logger("park").info("demolished {}, {} back", base.name, gone.back.value);
            scene->led_signs.stale = true;
            scene->levels = { };
            scene->since_rebuild = kObjectRebuildInterval;
            scene->supports.stale = true;
            refresh_pavings(scene);
            objects_changed(scene);
        }
        changed.demolished.clear();
    }

    void delete_area(ParkScene* scene, const ui::InterfaceAssets* assets, save::model::Tile a, save::model::Tile b)
    {
        const auto inside = [&](i32 col, i32 row) { return col >= std::min(a.col, b.col) && col <= std::max(a.col, b.col) && row >= std::min(a.row, b.row) && row <= std::max(a.row, b.row); };
        std::vector<save::model::PlacedObjectIndex> props;
        std::vector<rct3::park::AttractionRef> attractions;
        for (usize i = 0; i < scene->objects.size(); ++i)
        {
            const save::model::PlacedObject& o = scene->objects[i];
            if (o.hidden || !inside(o.col, o.row))
                continue;
            if (const auto owner = scene->attractions.find(o.id); owner != scene->attractions.end())
            {
                if (!std::ranges::contains(attractions, owner->second))
                    attractions.push_back(owner->second);
            }
            else if (clickable_prop(scene, &o))
                props.emplace_back(i);
        }
        std::vector<u64> paths;
        for (const save::model::PathTile& p : scene->footpaths.paths)
            if (inside(p.col, p.row))
                paths.push_back(p.id);
        ask_delete_props(scene, props);
        remove_footpaths(scene, assets, paths);
        ask_demolish(scene, &*assets->strings, &assets->palette, std::move(attractions));
    }

} // namespace rct3::scene::park
