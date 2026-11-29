// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/park/deleting.hpp"

#include "core/types.hpp"
#include "logging/log.hpp"
#include "park/demolish_refund.hpp"
#include "scene/enclosure_tools.hpp"
#include "scene/park/ground.hpp"
#include "scene/park/questions.hpp"
#include "scene/park/ride_camera.hpp"
#include "scene/park/scene.hpp"
#include "scene/park/setup.hpp"
#include "scene/park/view.hpp"
#include "simulation/actions/queue.hpp"
#include "simulation/components.hpp"
#include "simulation/import_park.hpp"
#include "simulation/systems.hpp"

#include <algorithm>
#include <string>
#include <utility>

namespace rct3::scene::park
{

    void stop_deleting(ParkScene& scene)
    {
        if (auto panel = scene.desktop->root().find(kDeleteAreaName))
            panel->close();
        scene.deleting = DeleteTools { .drawn = scene.deleting.drawn }; // The marks go on the next frame
    }

    void ask_delete_props(ParkScene& scene, std::span<const save::model::PlacedObjectIndex> indices)
    {
        std::vector<u64> going;
        for (const save::model::PlacedObjectIndex i : indices)
        {
            const auto model = scene.models.find(rct3::park::object::model_ref(scene.objects.at(i.value)));
            if (model != scene.models.end() && model->second.category == std::to_underlying(rct3::park::ItemCategory::ParkEntrance))
                scene.prizes.emplace_back(simulation::actions::kParkEntranceStays);
            else
                going.push_back(scene.objects[i.value].id);
        }
        if (!going.empty())
            simulation::actions::ask(scene.actions, scene.sim, simulation::actions::RemoveScenery { .objects = std::move(going) });
    }

    void delete_paths(render::Device& device, ParkScene& scene, const ui::InterfaceAssets& assets, std::span<const u64> ids)
    {
        std::vector<std::pair<i32, i32>> tiles;
        for (const save::model::PathTile& p : scene.footpaths.paths)
            if (std::ranges::contains(ids, p.id))
                tiles.emplace_back(p.col, p.row);
        std::ranges::sort(tiles);
        std::vector<u64> extras;
        for (const save::model::PlacedObject& o : scene.objects)
        {
            if (o.hidden || !std::ranges::binary_search(tiles, std::pair { o.col, o.row }))
                continue;
            const auto model = scene.models.find(rct3::park::object::model_ref(o));
            if (model != scene.models.end() && model->second.category >= std::to_underlying(rct3::park::ItemCategory::LitterBin) && model->second.category <= std::to_underlying(rct3::park::ItemCategory::PathFeature))
                extras.push_back(o.id);
        }
        // shortcut: pulled down at once, before the paths they stand on, as paths are not laid or taken through the
        // queue yet; ask for both together once they are.
        units::Money paid { };
        if (!extras.empty())
        {
            wait_for_build(scene);
            simulation::actions::World world = action_world(scene);
            if (const simulation::actions::Outcome done = simulation::actions::apply(world, simulation::actions::Action { simulation::actions::RemoveScenery { .objects = std::move(extras) } }))
            {
                paid = done->cost;
                // Shown here, its money floating with the paths'.
                simulation::actions::TakenScenery taken = std::move(scene.actions.changed.taken_scenery.back());
                scene.actions.changed.taken_scenery.pop_back();
                for (const u64 id : taken.objects)
                    if (const auto o = std::ranges::find(scene.objects, id, &save::model::PlacedObject::id); o != scene.objects.end())
                        change_object(device, scene, save::model::PlacedObjectIndex { static_cast<usize>(o - scene.objects.begin()) }, [](save::model::PlacedObject&) { });
            }
            else if (!done.error().told.empty())
                scene.prizes.push_back(done.error().told);
        }
        remove_footpaths(device, scene, assets, ids, -paid);
    }

    void demolish(ParkScene& scene, const ui::InterfaceAssets& assets, rct3::park::AttractionRef ref)
    {
        save::model::AttractionCommon* base = attraction_common(scene, ref);
        if (base == nullptr || base->demolished)
            return;
        const bool ride = ref.kind == rct3::park::AttractionRef::Kind::Ride;
        if (ride && scene.building.ride == ref.ride())
            track::close_track_building(scene);
        stop_ride_placing(scene);
        wait_for_build(scene);
        // shortcut: a flat ride or a stall gives back its item's price by the tracked rides' rule; use what its
        // kind's data says it is worth once that is read.
        const auto main = base->spot ? std::ranges::find(scene.objects, base->spot->object, &save::model::PlacedObject::id) : scene.objects.end();
        const auto model = main != scene.objects.end() ? scene.models.find(rct3::park::object::model_ref(*main)) : scene.models.end();
        const bool tracked = ride && scene.rides.rides[ref.index].kind == save::model::RideKind::Tracked;
        const units::Money value = tracked ? track::track_cost(scene, ref.ride(), assets) : units::Money { model != scene.models.end() ? model->second.price : 0 };
        const units::Money back = rct3::park::demolish_refund(value, (base->flags & save::model::AttractionCommon::kNeverOpened) == 0);
        std::set<u64> parts;
        // Its fence, which the park built round it, goes with it.
        if (const auto fence = scene.ride_fence_pieces.find(base->id); ride && fence != scene.ride_fence_pieces.end())
        {
            parts.insert(fence->second.begin(), fence->second.end());
            scene.ride_fence_pieces.erase(fence);
        }
        for (const auto& [id, owner] : scene.attractions)
            if (owner == ref)
                parts.insert(id);
        if (ride && scene.rides.rides[ref.index].track)
            for (const save::model::TrackPiece& piece : scene.rides.rides[ref.index].track->pieces)
                if (piece.platform)
                    parts.insert(piece.platform->id);
        std::optional<glm::vec3> at;
        for (usize i = 0; i < scene.objects.size(); ++i)
        {
            save::model::PlacedObject& o = scene.objects[i];
            if (o.hidden || !(parts.contains(o.id) || parts.contains(o.owner_ref)))
                continue;
            o.hidden = true;
            at = at.value_or(tile_point(scene.grid, { o.col, o.row }));
            std::erase_if(scene.boned_rides, [&](const ParkScene::BonedRide& b) { return b.object.value == i; });
        }
        for (const u64 id : parts)
            scene.attractions.erase(id);
        for (const auto [e, a] : scene.sim.registry.view<const simulation::Attraction>().each())
            if (a.saved == base->id)
            {
                scene.ride_cars.erase(e);
                scene.ride_seats.erase(e);
                scene.ride_seatings.erase(e);
                simulation::pull_down(scene.sim, e);
                break;
            }
        if (ride)
            drop_ride_cars(scene, ref.ride());
        if (ride && ref.index < scene.ride_entities.size())
            scene.ride_entities[ref.index] = entt::null;
        base->state = save::model::AttractionState::Closed;
        base->demolished = true;
        if (ride)
            rejoin_queues(scene, assets, ref.ride());
        if (ride && ref.index < scene.track_rules.size() && scene.track_rules[ref.index].crosses_enclosures && !scene.enclosures.tiles.empty())
            enclosures_changed(scene, assets); // Its gates close up

        simulation::park::book(scene.park, scene.park_model.finance, scene.ledger_month, -back, simulation::park::LedgerLine::RideConstruction, simulation::park::Charge::IfAffordable);
        if (at)
            float_money(scene, *at, back);
        if (scene.shown == ref)
        {
            scene.shown.reset();
            if (auto info = scene.desktop->root().find_as<ui::screens::info::InfoPanel>(kInfoName))
                info->hide();
        }
        logging::logger("park").info("demolished {}, {} back", base->name, back.value);
        scene.led_signs.stale = true;
        scene.levels = { };
        scene.since_rebuild = kObjectRebuildInterval;
        scene.supports.stale = true;
        refresh_pavings(scene);
        objects_changed(scene);
    }

    void delete_area(render::Device& device, ParkScene& scene, const ui::InterfaceAssets& assets, save::model::Tile a, save::model::Tile b)
    {
        const auto inside = [&](i32 col, i32 row) { return col >= std::min(a.col, b.col) && col <= std::max(a.col, b.col) && row >= std::min(a.row, b.row) && row <= std::max(a.row, b.row); };
        std::vector<save::model::PlacedObjectIndex> props;
        std::vector<rct3::park::AttractionRef> attractions;
        for (usize i = 0; i < scene.objects.size(); ++i)
        {
            const save::model::PlacedObject& o = scene.objects[i];
            if (o.hidden || !inside(o.col, o.row))
                continue;
            if (const auto owner = scene.attractions.find(o.id); owner != scene.attractions.end())
            {
                if (!std::ranges::contains(attractions, owner->second))
                    attractions.push_back(owner->second);
            }
            else if (clickable_prop(scene, o))
                props.emplace_back(i);
        }
        std::vector<u64> paths;
        for (const save::model::PathTile& p : scene.footpaths.paths)
            if (inside(p.col, p.row))
                paths.push_back(p.id);
        ask_delete_props(scene, props);
        delete_paths(device, scene, assets, paths);
        ask_demolish(scene, *assets.strings, assets.palette, std::move(attractions));
    }

} // namespace rct3::scene::park
