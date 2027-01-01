// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/ride_placing.hpp"

#include "audio/ride_sounds.hpp"
#include "core/types.hpp"
#include "logging/log.hpp"
#include "ovl/overlay.hpp"
#include "park/bone_poses.hpp"
#include "park/build_arrows.hpp"
#include "park/camera.hpp"
#include "park/edge_walls.hpp"
#include "park/enclosures.hpp"
#include "park/item_category.hpp"
#include "park/object/pick.hpp"
#include "park/object/placement.hpp"
#include "park/off_map_trees.hpp"
#include "park/path/decks.hpp"
#include "park/path/furniture.hpp"
#include "park/ride/fences.hpp"
#include "park/ride/placement.hpp"
#include "park/ride/styles.hpp"
#include "park/scenery_fit.hpp"
#include "park/scenery_runs.hpp"
#include "park/support/columns.hpp"
#include "park/track/ground.hpp"
#include "park/water/fill.hpp"
#include "scene/enclosure_tools.hpp"
#include "scene/ghosts.hpp"
#include "scene/objects.hpp"
#include "scene/park/attraction_state.hpp"
#include "scene/park/deleting.hpp"
#include "scene/park/footpaths.hpp"
#include "scene/park/ground.hpp"
#include "scene/park/scene.hpp"
#include "scene/park/setup.hpp"
#include "scene/park/supports.hpp"
#include "scene/park/view.hpp"
#include "scene/track/building.hpp"
#include "scene/track/trains.hpp"
#include "simulation/actions/ids.hpp"
#include "simulation/import_park.hpp"
#include "simulation/systems.hpp"
#include "strings/ascii.hpp"
#include "strings/unicode.hpp"
#include "ui/screens/build/rows.hpp"
#include "ui/screens/info/attraction.hpp"
#include "ui/screens/info/scenery.hpp"
#include "ui/screens/park_view/tool_row.hpp"
#include "ui/widgets/label.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <numbers>
#include <tuple>
#include <unordered_map>
#include <utility>

namespace rct3::scene
{

    std::optional<glm::vec2> ground_spot(const park::ParkScene* scene, ui::Point at, ui::Point size)
    {
        if (size.x <= 0 || size.y <= 0)
            return std::nullopt;
        const rct3::park::Ray ray = rct3::park::view_ray(&scene->camera, size.x / size.y, { 2 * at.x / size.x - 1, 1 - 2 * at.y / size.y });
        const auto distance = rct3::park::object::ground_hit(ray, &scene->grid);
        if (!distance)
            return std::nullopt;
        const glm::vec3 hit = ray.origin + ray.direction * *distance;
        return glm::vec2 { (hit.x - scene->grid.origin_x) / scene->grid.tile_size_x, (hit.z - scene->grid.origin_z) / scene->grid.tile_size_z };
    }

    u64 last_id(const park::ParkScene* scene)
    {
        return simulation::actions::last_object_id(scene->objects, &scene->rides);
    }

    std::optional<save::model::Tile> ground_tile(const park::ParkScene* scene, ui::Point at, ui::Point size)
    {
        const auto spot = ground_spot(scene, at, size);
        if (!spot)
            return std::nullopt;
        const auto col = static_cast<i32>(std::floor(spot->x));
        const auto row = static_cast<i32>(std::floor(spot->y));
        if (!scene->grid.contains(col, row))
            return std::nullopt;
        return save::model::Tile { col, row };
    }

    std::optional<i32> lifted_height(const rct3::park::Ray* ray, glm::vec3 at, i32 height)
    {
        const auto y = rct3::park::upright_height(*ray, at);
        if (!y)
            return std::nullopt;
        return height + static_cast<i32>(std::lround(*y - at.y));
    }

    namespace
    {
        /// How far under an object's top the pointer may meet its box and still count as on the top.
        constexpr f32 kTopSlack = 0.05f;
        constexpr i32 kClimbReach = 24; ///< How far, in height units, an item raised with Shift climbs to find room
        constexpr i32 kDigReach = 64;   ///< How far, in height units, a ride lowered with Shift goes under the ground. Chosen by eye
        /// The placing panel's tabs' places on its ring.
        constexpr i32 kExposeSlot = 0; ///< Scenery's: opens its list again
        constexpr i32 kTurnSlot = 1;
        constexpr i32 kRideTurnSlot = 0; ///< A ride's turn comes first, its details after it, as in the game
        constexpr i32 kDetailsSlot = 1;
        constexpr i32 kColourSlot = 2;
        constexpr i32 kSmoothSlot = 3;
        constexpr i32 kSharpSlot = 4;
        constexpr i32 kScatterSlot = 5;     ///< After the levelling tabs, which scenery that is scattered may have too
        constexpr usize kUndoDepth = 32;    ///< How many placings back the undo key reaches
        constexpr f32 kScatterReach = 2.5f; ///< How far round the pointer, in tiles, a scatter brush puts items. Chosen by eye
        /// The scatter tab's help, by brush: what it does now and what a press makes it do.
        constexpr std::array<std::string_view, 3> kScatterHelp { "Rct3pp_ScatterOff", "Rct3pp_ScatterDense", "Rct3pp_ScatterSparse" };

        /// The rules scenery is placed by: a sandbox's or a park's.
        rct3::park::FitRules fit_rules(const ParkGame* game)
        {
            return game->sandbox ? rct3::park::FitRules::Sandbox : rct3::park::FitRules::Park;
        }

        /// The object the ghost shows: the ride, or the entrance or exit pointed at.
        std::optional<save::model::PlacedObject> ghost_object(const RidePlacing* p)
        {
            if (!p->item || !p->site)
                return std::nullopt;
            save::model::PlacedObject o;
            o.overlay = p->item->overlay;
            o.base_height = p->site->height;
            if (p->step == RidePlacing::Step::Scenery)
            {
                o.symbol = p->item->symbol;
                o.col = p->site->col;
                o.row = p->site->row;
                o.rotation = p->site->turn.value;
                o.quadrant = p->quadrant;
                o.height_offset = p->site->height - p->ground;
                o.force_absolute_height = p->absolute;
                o.colours = p->colours;
                return o;
            }
            o.force_absolute_height = true;
            if (p->step == RidePlacing::Step::Ride)
            {
                o.symbol = p->item->scenery;
                o.col = p->site->col;
                o.row = p->site->row;
                o.rotation = p->site->turn.value;
                return o;
            }
            if (!p->door)
                return std::nullopt;
            o.symbol = p->step == RidePlacing::Step::Entrance ? p->item->entrance : p->item->exit;
            o.overlay = p->item->door_overlay;
            o.col = p->door->col;
            o.row = p->door->row;
            o.rotation = p->door->turn.value;
            return o;
        }

        /// Gives `ride` its fence round it and beside the doors that stand, in place of the one it had, and paints
        /// the doors in the fence's colours.
        void fence_ride(park::ParkScene* scene, const ui::InterfaceAssets* assets, save::model::Ride* ride)
        {
            std::vector<u64>& fence = scene->ride_fence_pieces[ride->base.id];
            for (save::model::PlacedObject& o : scene->objects)
            {
                if (std::ranges::contains(fence, o.id))
                    o.hidden = true;
            }
            fence.clear();
            std::unordered_map<u64, const save::model::PlacedObject*> placed;
            for (const save::model::PlacedObject& o : scene->objects)
                placed.emplace(o.id, &o);
            std::vector<save::model::PlacedObject> pieces = rct3::park::ride::ride_fences(
                ride,
                [&](u64 object) -> const rct3::park::object::ObjectModel* {
                    const auto o = placed.find(object);
                    const auto found = o != placed.end() ? scene->models.find(rct3::park::object::model_ref(o->second)) : scene->models.end();
                    return found != scene->models.end() ? &found->second : nullptr;
                },
                save::model::last_look_id(scene->objects));
            if (pieces.empty() || !load_object_model(scene, &scene->placing.models, assets, &pieces.front()))
                return;
            const std::array<i32, 3> colours { ride->fence_colours[0], ride->fence_colours[1], ride->fence_colours[2] };
            // The doors are painted as the fence is.
            for (save::model::PlacedObject& o : scene->objects)
            {
                if (std::ranges::any_of(ride->stations, [&](const save::model::Station& s) { return o.id == s.entrance || o.id == s.exit; }))
                    o.colours = colours;
            }
            for (save::model::PlacedObject& piece : pieces)
            {
                piece.colours = colours;
                fence.push_back(piece.id);
                scene->objects.push_back(std::move(piece));
            }
            objects_changed(scene);
        }

    } // namespace

    void join_placed_rides(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets)
    {
        RidePlacing& p = scene->placing;
        std::erase_if(p.unjoined, [&](save::model::RideIndex index) {
            const usize i = index.value;
            if (i >= scene->rides.rides.size() || scene->rides.rides[i].base.demolished)
                return true;
            save::model::Ride& ride = scene->rides.rides[i];
            // One the park runs already has its doors moved, or a station given doors: its trains stop at every
            // station already, and its guests find the doors from the paths.
            if (i < scene->ride_entities.size() && scene->ride_entities[i] != entt::null)
            {
                (void)simulation::relink_attractions(&scene->sim, &scene->rides);
                return true;
            }
            // A tracked ride runs its train round the course it was built with. Trains made here stand at its
            // station, from where they run up to it in turn.
            const auto& course = i < scene->courses.size() ? scene->courses[i] : std::nullopt;
            // An unfinished track waits while the panel builds it: a test of it runs a ghost till then.
            if (scene->building.ride == index && course && !course->closed)
                if (const auto runs = simulation::coaster_of(&*course, &ride); runs && runs->shuttle == simulation::Shuttle::None)
                    return false;
            track::stand_trains(scene, index);
            const std::array coaster { course ? simulation::coaster_of(&*course, &ride) : std::nullopt };
            save::model::RideModel one;
            one.rides.push_back(ride);
            const auto timings = simulation::flat_ride_timings(&one, scene->objects, [&](const save::model::PlacedObject& o) -> const rct3::park::object::ObjectModel* {
                const auto found = scene->models.find(rct3::park::object::model_ref(&o));
                return found != scene->models.end() ? &found->second : nullptr;
            });
            auto added = simulation::import_rides(&scene->sim, &one, timings, coaster);
            if (!added.empty() && added.front() == entt::null && course)
                added.front() = simulation::import_climb_slide(&scene->sim, &ride, &*course);
            if (!added.empty() && added.front() == entt::null && course)
                added.front() = simulation::import_walk_through(&scene->sim, &ride, &*course, assets->install ? simulation::ride_guests(&one, [&](std::string_view path) { return assets->install->find(path); }).front() : std::nullopt);
            if (added.empty() || added.front() == entt::null)
                return false;
            scene->ride_entities.resize(scene->rides.rides.size(), entt::null);
            scene->ride_entities[i] = added.front();
            if (auto* cycle = scene->sim.registry.try_get<simulation::CycleRide>(added.front()); cycle != nullptr && i < scene->track_rules.size())
                cycle->untested = rct3::park::track::awaits_first_lap(&scene->track_rules[i], &ride);
            if (const auto seating = assets->install ? simulation::ride_seatings(&one, [&](std::string_view path) { return assets->install->find(path); }).front() : std::nullopt)
                scene->ride_seatings[added.front()] = static_cast<u8>(*seating);
            if (assets->install)
                simulation::bar_children(&scene->sim, added, simulation::ride_flags(&one, [&](std::string_view path) { return assets->install->find(path); }));
            if (const auto show = std::ranges::find(scene->shows, ride.base.id, &save::model::RideShow::ride); show != scene->shows.end())
                park::stage_show(scene, &*show);
            park::seat_flat_ride(device, scene, index);
            if (assets->install && ride.kind == save::model::RideKind::Tracked)
                park::replace_ride_cars(device, scene, &*assets->install, index);
            track::ready_boats(scene, index);
            logging::logger("park").info("{} joins the paths", ride.base.name);
            return true;
        });
        // A stall serves from the path on the tile it faces.
        std::erase_if(p.unjoined_stalls, [&](save::model::StallIndex stall) {
            const usize i = stall.value;
            if (i >= scene->rides.stalls.size() || scene->rides.stalls[i].base.demolished)
                return true;
            save::model::RideModel one;
            one.stalls.push_back(scene->rides.stalls[i]);
            return simulation::import_stalls(&scene->sim, &one, &scene->carried) > 0;
        });
        // A facility serves from a path on any side.
        std::erase_if(p.unjoined_facilities, [&](const std::pair<save::model::RideIndex, u32>& f) {
            if (f.first.value >= scene->rides.rides.size() || scene->rides.rides[f.first.value].base.demolished)
                return true;
            save::model::RideModel one;
            one.rides.push_back(scene->rides.rides[f.first.value]);
            return simulation::import_facilities(&scene->sim, &one, [&](const save::model::Ride&) { return std::optional(f.second); }) > 0;
        });
    }

    namespace
    {
        /// The middle of `site` at its height, where what it cost floats up from.
        glm::vec3 site_point(const save::model::TerrainGrid* grid, rct3::park::ride::RideSite site)
        {
            const save::model::TerrainGrid& g = *grid;
            return { g.world_x(site.col) + static_cast<f32>(site.span[0]) * g.tile_size_x / 2, static_cast<f32>(site.height), g.world_z(site.row) + static_cast<f32>(site.span[1]) * g.tile_size_z / 2 };
        }

        /// Places what the ghost shows, paying for it; false when not placing.
        bool place_ghost(park::ParkScene* scene, const ui::InterfaceAssets* assets);
    } // namespace

    bool start_ride_placing(park::ParkScene* scene, const rct3::park::BuildItem* item)
    {
        // An animal house is placed as scenery is, inside an enclosure.
        const bool scenery = (item->kind == rct3::park::BuildKind::Scenery || item->kind == rct3::park::BuildKind::Shelter) && !item->symbol.empty();
        // A stall or a facility is placed whole as a flat ride is, without doors.
        const bool whole = item->kind == rct3::park::BuildKind::FlatRide || item->kind == rct3::park::BuildKind::Shop;
        if (!scenery && (!whole || item->scenery.empty() || item->width == 0 || item->length == 0))
            return false;
        RidePlacing& p = scene->placing;
        p.item = *item;
        p.step = scenery ? RidePlacing::Step::Scenery : RidePlacing::Step::Ride;
        p.picked_colours.reset();
        p.moving.reset();
        p.drag.reset();
        p.solids_of.reset();
        p.site.reset();
        p.door.reset();
        p.entrance.reset();
        p.stations.clear();
        p.ghost_mesh = { };
        p.panel_item.clear();
        p.picture.clear();
        return true;
    }

    bool start_door_placing(park::ParkScene* scene, save::model::RideIndex ride, const rct3::park::BuildItem* item, std::vector<save::model::TrackPiece> stations, bool exit)
    {
        if (item->entrance.empty() || item->exit.empty() || ride.value >= scene->rides.rides.size())
            return false;
        save::model::Ride& r = scene->rides.rides[ride.value];
        if (stations.empty() && (r.kind != save::model::RideKind::Flat || !r.base.spot))
            return false;
        RidePlacing& p = scene->placing;
        p.item = *item;
        p.step = exit ? RidePlacing::Step::Exit : RidePlacing::Step::Entrance;
        p.placed = rct3::park::AttractionRef::of(ride);
        p.site.reset();
        if (stations.empty())
        {
            // A flat ride's doors go round the ground it stands on, its fence built again as each goes in.
            const save::model::PlacementSpot& spot = *r.base.spot;
            const std::array squares { static_cast<i32>(item->width), static_cast<i32>(item->length) };
            p.site = rct3::park::ride::RideSite { .col = spot.col, .row = spot.row, .turn = rct3::park::ride::spot_turn(&spot), .height = spot.height, .span = spot.direction % 2 == 0 ? squares : std::array { squares[1], squares[0] } };
            p.ground = rct3::park::ride::ride_site({ spot.col + (p.site->span[0] - 1) / 2, spot.row + (p.site->span[1] - 1) / 2 }, squares, p.site->turn, &scene->grid).height;
        }
        // A station standing on a base of its own (a tower's) takes its doors round the ground the base covers.
        p.base.reset();
        for (const save::model::TrackPiece& piece : stations)
        {
            const auto o = std::ranges::find(scene->objects, piece.scenery, &save::model::PlacedObject::id);
            const auto model = piece.scenery != 0 && o != scene->objects.end() ? scene->models.find(rct3::park::object::model_ref(&*o)) : scene->models.end();
            if (model == scene->models.end() || model->second.squares == std::array { 1, 1 })
                continue;
            save::model::PlacedObject at;
            at.col = piece.tile_x;
            at.row = piece.tile_z;
            at.rotation = piece.direction;
            const save::model::Tile a = rct3::park::object::square_tile(&at, model->second.squares, 0, 0);
            const save::model::Tile b = rct3::park::object::square_tile(&at, model->second.squares, model->second.squares[0] - 1, model->second.squares[1] - 1);
            p.base = rct3::park::ride::RideSite { .col = std::min(a.col, b.col), .row = std::min(a.row, b.row), .height = piece.height, .span = { std::abs(a.col - b.col) + 1, std::abs(a.row - b.row) + 1 } };
            break;
        }
        p.door.reset();
        p.ghost_mesh = { };
        p.panel_item.clear();
        p.stations = std::move(stations);
        // The other door keeps its tile.
        p.entrance.reset();
        if (const auto& doors = r.stations; !doors.empty())
        {
            if (const auto& other = exit ? doors.front().entrance_spot : doors.front().exit_spot)
                p.entrance = rct3::park::ride::DoorSpot::of(&*other);
        }
        return true;
    }

    std::optional<const rct3::park::BuildItem&> listed_scenery(const park::ParkScene* scene, const save::model::PlacedObject* object)
    {
        if (!items_loaded(&scene->build))
            return std::nullopt;
        const std::string overlay = slashes(object->overlay);
        for (const rct3::park::BuildItem& item : scene->build.items.get())
            if (item.kind == rct3::park::BuildKind::Scenery && strings::equals_ignoring_case(item.symbol, object->symbol) && strings::equals_ignoring_case(item.overlay, overlay))
                return item;
        return std::nullopt;
    }

    bool start_picked_placing(park::ParkScene* scene, save::model::PlacedObjectIndex index, Pick pick)
    {
        if (index.value >= scene->objects.size() || scene->objects[index.value].hidden)
            return false;
        const save::model::PlacedObject& o = scene->objects[index.value];
        const auto listed = listed_scenery(scene, &o);
        if (!listed)
            return false;
        rct3::park::BuildItem item = *listed;
        if (pick == Pick::Move)
            item.price = { };
        if (!start_ride_placing(scene, &item))
            return false;
        RidePlacing& p = scene->placing;
        p.turn = rct3::park::ModelTurn::from(o.rotation);
        p.picked_colours = o.colours;
        if (pick == Pick::Move)
            p.moving = index;
        return true;
    }

    void stop_ride_placing(park::ParkScene* scene)
    {
        scene->placing.item.reset();
        scene->placing.moving.reset();
        scene->placing.drag.reset();
        scene->placing.ghost_mesh = { };
        scene->placing.preview_mesh = { };
        scene->placing.preview_bones.clear();
        scene->placing.panel_item.clear();
        scene->placing.panel_shown.clear();
    }

    bool ride_placing(const park::ParkScene* scene)
    {
        return scene->placing.item.has_value();
    }

    void update_ride_placing(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets, ui::Point at, ui::Point size, ToolInput input, std::span<const ui::PlayCommand> commands)
    {
        RidePlacing& p = scene->placing;
        // A ride that is one building borrows the round panel while it is set down (scene/track/building.cpp).
        if (!p.item && scene->building.ride)
            return;
        auto panel = scene->desktop->root().find_as<ui::screens::info::InfoPanel>(park::kPlacingName);
        if (panel && panel->take_closed())
            stop_ride_placing(scene);
        const bool whole = p.step == RidePlacing::Step::Ride || p.step == RidePlacing::Step::Scenery;
        // The panel is lent to the looks of a ride's fence or of the door being placed (scene/ride_looks.hpp). An animal
        // house picked in the enclosure panel is turned from there.
        const bool enclosure_panel = enclosure_panel_open(scene);
        if (panel && panel->showing() && scene->ride_looks.shown.empty() && (!p.item || !whole || enclosure_panel))
            panel->hide();
        if (!p.item)
            return;
        if (whole && !park::typing(scene))
        {
            for (const ui::PlayCommand c : commands)
            {
                if (c == ui::PlayCommand::TurnItemRight)
                    p.turn = p.turn.turned(1);
                else if (c == ui::PlayCommand::TurnItemLeft)
                    p.turn = p.turn.turned(-1);
                else if (c == ui::PlayCommand::UndoPlacing && !p.placed_scenery.empty())
                {
                    // What was moved or pulled down since is left as it is.
                    RidePlacing::Placed last = std::move(p.placed_scenery.back());
                    p.placed_scenery.pop_back();
                    simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::TakeBackScenery { .objects = std::move(last.ids) });
                }
            }
        }
        if (whole)
        {
            // The item alone, at the grid's corner, for the round view; a ride as the scenery it is placed as.
            const bool scenery = p.step == RidePlacing::Step::Scenery;
            save::model::PlacedObject alone;
            alone.symbol = scenery ? p.item->symbol : p.item->scenery;
            alone.overlay = p.item->overlay;
            alone.force_absolute_height = true;
            alone.colours = p.colours;
            // Pointing at another piece of scenery in the open list shows it in the panel instead, with its own
            // colours and tabs, until the pointer leaves it.
            const std::span<const rct3::park::BuildItem> listed = loaded_items(&scene->build);
            const std::optional<usize> hovered = scene->build.hovered;
            bool hovering = scenery && !p.moving && hovered && *hovered < listed.size() && listed[*hovered].kind == rct3::park::BuildKind::Scenery && (listed[*hovered].symbol != alone.symbol || listed[*hovered].overlay != alone.overlay);
            save::model::PlacedObject shown = alone;
            if (hovering)
            {
                shown.symbol = listed[*hovered].symbol;
                shown.overlay = listed[*hovered].overlay;
                if (!load_object_model(scene, &p.models, assets, &shown))
                {
                    shown = alone;
                    hovering = false;
                }
            }
            const auto show_alone = [&] {
                shown.colours = hovering ? scene->models.at(rct3::park::object::model_key(&shown)).default_colours : p.colours;
                const std::array<save::model::PlacedObject, 1> one { shown };
                p.preview_mesh = rct3::park::object::object_mesh(one, &scene->models, &scene->grid);
                ghost_textures(device, scene, &p.preview_mesh);
                p.preview_bones.clear();
                if (const rct3::park::object::ObjectModel& model = scene->models.at(rct3::park::object::model_key(&shown)); model.rig)
                {
                    auto [meshes, bones] = rct3::park::boned_meshes(&shown, &model, &scene->grid);
                    p.preview_moving = std::move(meshes);
                    p.preview_bones = std::move(bones);
                    ghost_textures(device, scene, &p.preview_moving.mesh);
                }
            };
            // The panel's tabs: opening the list of scenery again, turning, painting scenery and, under a ride or
            // stall that stands on dry ground or scenery that levels its ground, levelling it smoothly or sharply.
            const auto placing_tabs = [&] {
                std::vector<ui::screens::info::InfoTab> tabs;
                const rct3::park::BuildItem& item = hovering ? listed[*hovered] : *p.item;
                // Its list's menu button's picture.
                if (const auto tools = scene->desktop->root().find_as<ui::screens::park_view::ToolRow>(park::kToolsName); scenery && !p.moving && tools)
                    if (const auto list = ui::screens::build::list_item(item.list))
                        tabs.push_back({ .icon = tools->item(*list).icon, .help = std::u16string(tools->item(*list).tooltip), .slot = kExposeSlot, .action = true });
                // Walls and other items that turn to the pointer have nothing to turn.
                const rct3::park::object::ObjectModel& model = scene->models.at(rct3::park::object::model_key(&shown));
                const auto positioning = static_cast<rct3::park::object::Positioning>(model.positioning);
                const bool levelled = scenery ? item.kind == rct3::park::BuildKind::Scenery && !p.moving && rct3::park::levels_ground(model.category) && !rct3::park::path::on_paths(positioning) : !p.item->water_only;
                if (!scenery || !rct3::park::object::snapped_turn(positioning, { }))
                {
                    ui::screens::info::InfoTab& turn = tabs.emplace_back();
                    turn.icon = "IconAttractionEditorRotate";
                    turn.help = assets->strings->get("ATE_TT_Rotate");
                    turn.slot = scenery ? kTurnSlot : kRideTurnSlot;
                    turn.action = true;
                }
                if (!scenery)
                {
                    // Its details' page, with its window's first page's picture.
                    for (const ui::screens::info::AttractionTabInfo& t : ui::screens::info::attraction_tabs(ui::screens::info::AttractionKind::Flat, save::model::AttractionState::Closed))
                        if (t.tab == ui::screens::info::AttractionTab::View)
                            tabs.push_back({ .icon = std::string(t.icon), .help = std::u16string(assets->strings->get(t.help)), .slot = kDetailsSlot });
                }
                const ui::screens::info::SceneryFacts scenery_facts { .colour_slots = rct3::park::object::colour_slots(&model), .colours = hovering ? model.default_colours : p.colours };
                for (const ui::screens::info::SceneryTabInfo& t : ui::screens::info::scenery_tabs(&scenery_facts))
                {
                    // A stall or a facility keeps its own colours.
                    if (t.tab != ui::screens::info::SceneryTab::Colour || p.item->kind == rct3::park::BuildKind::Shop)
                        continue;
                    ui::screens::info::InfoTab& colour = tabs.emplace_back();
                    colour.icon = t.icon;
                    colour.help = assets->strings->get(t.help);
                    colour.slot = kColourSlot;
                    colour.paints = t.paints;
                }
                // Items standing on a tile or a quarter of one may be scattered.
                if (scenery && item.kind == rct3::park::BuildKind::Scenery && !p.moving && (positioning == rct3::park::object::Positioning::Tile || positioning == rct3::park::object::Positioning::Quarter))
                    tabs.push_back(ui::screens::info::InfoTab { .icon = p.scatter == rct3::park::Scatter::Off ? "Land_Brush_Height_Mode_Drag" : "Land_Brush_Height_Mode_Spray", .help = std::u16string(assets->strings->get(kScatterHelp.at(std::to_underlying(p.scatter)))), .slot = kScatterSlot, .choices = { }, .action = true, .paints = { }, .colours = 0 });
                for (const auto& [flatten, name, slot] : { std::tuple { rct3::park::ride::Flatten::Smooth, "Smooth", kSmoothSlot }, std::tuple { rct3::park::ride::Flatten::Sharp, "Sharp", kSharpSlot } })
                {
                    if (!levelled)
                        break;
                    tabs.push_back(ui::screens::info::InfoTab { .icon = std::format("TerrainFlattener_{}{}", name, p.flatten == flatten ? "On" : "Off"), .help = std::u16string(assets->strings->get(std::format("TerrainFlattener_{}_ToolTip", name))), .slot = slot, .choices = { }, .action = true, .paints = { }, .colours = 0 });
                }
                return tabs;
            };
            // A ride's details: its name to type, its tune and why it may not stand where it is.
            const auto details = [&] {
                ui::screens::info::InfoPage page;
                page.controls.push_back({ .id = ui::screens::info::control_id(ui::screens::info::AttractionControl::Name), .name = "TT_AttractionDialogIconLabelButton", .kind = ui::screens::info::InfoControlKind::Text, .maximum = ui::screens::info::kLongestAttractionName, .text = p.title, .width = ui::screens::info::kNameWidth, .help = std::u16string(assets->strings->get("TT_AttractionDialogIconLabelButton")) });
                // A stall or a facility plays no tune.
                if (p.item->kind != rct3::park::BuildKind::FlatRide)
                {
                    page.controls.push_back({ .name = "status", .kind = ui::screens::info::InfoControlKind::Words });
                    return page;
                }
                ui::screens::info::InfoControl music { .id = ui::screens::info::control_id(ui::screens::info::AttractionControl::Music), .name = "AttractionViewDialogMusicToolTip", .kind = ui::screens::info::InfoControlKind::Choice, .value = static_cast<i32>(p.tune), .beside = true, .width = ui::screens::info::kNameWidth, .help = std::u16string(assets->strings->get("AttractionViewDialogMusicToolTip")) };
                music.items.emplace_back(assets->strings->get("AttractionViewDialogNoMusic"));
                music.items.insert(music.items.end(), scene->tune_labels.begin(), scene->tune_labels.end());
                page.controls.push_back(std::move(music));
                page.controls.push_back({ .name = "status", .kind = ui::screens::info::InfoControlKind::Words });
                return page;
            };
            // The tabs again, a ride's with its details open, as in the game.
            const auto show_tabs = [&] {
                std::vector<ui::screens::info::InfoTab> tabs = placing_tabs();
                const auto open = std::ranges::find(tabs, kDetailsSlot, &ui::screens::info::InfoTab::slot);
                const usize opened = !scenery && open != tabs.end() ? static_cast<usize>(open - tabs.begin()) : tabs.size();
                panel->show(std::move(tabs), opened);
                if (!scenery)
                {
                    const ui::screens::info::InfoPage page = details();
                    panel->show_page(&page);
                }
            };
            if (p.panel_item != alone.symbol && load_object_model(scene, &p.models, assets, &alone))
            {
                // A new pick starts in the item's own colours, with the name a new ride of its kind gets and no tune.
                p.panel_item = alone.symbol;
                p.colours = std::exchange(p.picked_colours, std::nullopt).value_or(scene->models.at(rct3::park::object::model_key(&alone)).default_colours);
                save::model::AttractionCommon named { .symbol = std::format("{}:{}", p.item->symbol, p.item->stall ? "sta" : p.item->kind == rct3::park::BuildKind::Shop ? "sat" : "anr") };
                named.name = p.item->stall ? rct3::park::ride::numbered_name(scene->rides.stalls, named.symbol) : rct3::park::ride::numbered_name(scene->rides.rides, named.symbol);
                p.title = scenery ? std::u16string { } : ui::screens::info::attraction_name(&named, &*assets->strings);
                p.tune = 0;
                p.panel_shown.clear();
            }
            if (p.panel_item == alone.symbol && (p.panel_shown != shown.symbol || p.panel_shown_overlay != shown.overlay))
            {
                p.panel_shown = shown.symbol;
                p.panel_shown_overlay = shown.overlay;
                show_alone();
                if (panel && !enclosure_panel)
                    show_tabs();
            }
            if (panel && panel->showing() && p.panel_item == alone.symbol)
            {
                // Each press of the turn tab turns it a quarter, always the same way. Of the levelling tabs, at most
                // one is lit; pressing the lit one puts it out.
                if (const auto pressed = panel->take_action())
                {
                    const auto tabs = placing_tabs();
                    const i32 slot = *pressed < tabs.size() ? tabs[*pressed].slot : -1;
                    if (slot == (scenery ? kTurnSlot : kRideTurnSlot))
                        p.turn = p.turn.turned(1);
                    else if (slot == kExposeSlot && scenery)
                        p.expose = true;
                    else if (slot == kScatterSlot && scenery)
                    {
                        // Off, close together, far apart, and off again.
                        p.scatter = static_cast<rct3::park::Scatter>((std::to_underlying(p.scatter) + 1) % kScatterHelp.size());
                        show_tabs();
                    }
                    else if (slot == kSmoothSlot || slot == kSharpSlot)
                    {
                        const rct3::park::ride::Flatten picked = slot == kSmoothSlot ? rct3::park::ride::Flatten::Smooth : rct3::park::ride::Flatten::Sharp;
                        p.flatten = p.flatten == picked ? rct3::park::ride::Flatten::Off : picked;
                        show_tabs();
                    }
                }
                if (const auto paint = panel->take_paint())
                {
                    const ui::screens::info::SceneryFacts facts { .colour_slots = rct3::park::object::colour_slots(&scene->models.at(rct3::park::object::model_key(&alone))), .colours = p.colours };
                    const auto slots = ui::screens::info::scenery_paint_slots(&facts);
                    if (paint->pot < slots.size())
                    {
                        p.colours.at(slots[paint->pot]) = static_cast<i32>(paint->colour);
                        show_alone();
                    }
                }
                if (const auto change = panel->take_change())
                {
                    if (change->id == ui::screens::info::control_id(ui::screens::info::AttractionControl::Name))
                        p.title = change->text;
                    else if (change->id == ui::screens::info::control_id(ui::screens::info::AttractionControl::Music))
                        p.tune = static_cast<usize>(std::max(change->value, 0));
                }
                if (const auto picked = panel->take_picked(); picked && !scenery && *picked < placing_tabs().size() && placing_tabs()[*picked].slot == kDetailsSlot)
                {
                    const ui::screens::info::InfoPage page = details();
                    panel->show_page(&page);
                }
                if (auto status = panel->find_as<ui::widgets::Label>("body/status_label"); status && !scenery)
                {
                    using enum rct3::park::ride::SiteProblem;
                    const std::string_view why = p.problem == NotOwned ? "PlaceObject_NotOwned" : p.problem == IntoGround ? "PlaceObject_IntersectsGround" : p.problem == OffWater ? "PlaceObject_MustBeOnWater" : p.problem != None ? "PlaceObject_Intersects" : !p.affordable ? "PlaceObject_NotEnoughMoney" : "";
                    if (const std::u16string_view words = why.empty() ? std::u16string_view { } : assets->strings->get(why); status->text != words)
                        status->text = words;
                }
                p.preview_camera = rct3::park::framed(rct3::park::object::object_corners(&shown, &scene->models, &scene->grid, &scene->fitted), kPreviewTurn * scene->clock, kPreviewPitch, kPreviewClosest);
                // It moves as it will in the park, as scenery standing still does.
                if (const rct3::park::object::ObjectModel& model = scene->models.at(rct3::park::object::model_key(&shown)); model.rig && !p.preview_bones.empty())
                {
                    const auto [motion, time] = rct3::park::flat_ride_motion(model.animation_seconds, 0, 0, false, scene->clock);
                    rct3::park::BoneMoves bones;
                    rct3::park::bone_moves(&*model.rig, motion, time, &bones);
                    const std::vector<glm::mat4>& moves = bones.moves;
                    const glm::mat4 placed = rct3::park::object::placed_transform(&shown, &model, &scene->grid, &scene->fitted);
                    std::vector<glm::mat4> places(p.preview_bones.size(), placed);
                    for (usize k = 0; k < places.size(); ++k)
                        if (static_cast<usize>(p.preview_bones[k]) < moves.size())
                            places[k] = placed * moves[static_cast<usize>(p.preview_bones[k])];
                    rct3::park::move_meshes(&p.preview_moving, places);
                }
            }
        }
        // shortcut: worked out again only when objects come or go, as path building does.
        if (p.solids_of != scene->objects.size())
        {
            // A prop being moved leaves its room to its ghost.
            std::vector<save::model::PlacedObject> without_moved;
            if (p.moving)
            {
                without_moved = scene->objects;
                without_moved.at(p.moving->value).hidden = true;
            }
            const std::span<const save::model::PlacedObject> standing = p.moving ? std::span<const save::model::PlacedObject>(without_moved) : std::span<const save::model::PlacedObject>(scene->objects);
            p.solids = rct3::park::path::solid_tiles(standing, &scene->models, &scene->grid);
            p.scenery_room = rct3::park::scenery_room(standing, &scene->models, &scene->grid, fit_rules(&scene->game));
            p.holds = rct3::park::ground::ground_holds(scene->objects, &scene->models, scene->footpaths.paths, &scene->grid);
            p.solids_of = scene->objects.size();
        }
        const auto show_ghost = [&] {
            p.ghost_mesh = { };
            const auto o = ghost_object(&p);
            if (!o || o->symbol.empty() || !load_object_model(scene, &p.models, assets, &*o))
                return;
            std::vector<save::model::PlacedObject> shown { *o };
            if (const rct3::park::support::SupportSets* sets = park::support_sets(scene, assets))
            {
                for (save::model::PlacedObject& piece : park::supports_under(scene, shown, sets))
                {
                    if (load_object_model(scene, &p.models, assets, &piece))
                        shown.push_back(std::move(piece));
                }
            }
            p.ghost_mesh = rct3::park::object::object_mesh(shown, &scene->models, &scene->grid);
            const glm::vec4 tint = p.problem == rct3::park::ride::SiteProblem::None && p.affordable ? kGhostTint : kRefusedTint;
            for (rct3::park::GroundVertex& v : p.ghost_mesh.vertices)
                v.colour *= tint;
            ghost_textures(device, scene, &p.ghost_mesh);
        };
        // While Shift is held the height follows the pointer up and down: scenery not below the ground, a ride also
        // down into it, to lie buried.
        const auto follow_lift = [&](const rct3::park::Ray& ray) {
            if (const auto height = lifted_height(&ray, p.lift->at, p.lift->height))
                p.site->height = std::max(p.step == RidePlacing::Step::Ride ? p.ground - kDigReach : p.ground, *height);
        };
        // Lowered into the ground, the ghost must lie wholly under it, under enough ground for a cave.
        const auto buried = [&] {
            const auto o = ghost_object(&p);
            return o && load_object_model(scene, &p.models, assets, &*o) && rct3::park::track::lies_buried(std::span { &*o, 1 }, &scene->models, &scene->grid);
        };
        // Each item of a run or a scatter is placed as a click places the ghost, set where the item goes.
        if (p.step == RidePlacing::Step::Scenery)
        {
            const bool was_held = std::exchange(p.held, input.down);
            const bool pressed = input.down && !was_held;
            const bool control_pressed = !std::exchange(p.control, input.control) && input.control;
            // A run or a scatter stroke is taken back as one.
            if (pressed)
                p.stroke_from = p.placed_scenery.size();
            const auto end_stroke = [&] {
                if (p.stroke_from && *p.stroke_from < p.placed_scenery.size())
                {
                    RidePlacing::Placed& stroke = p.placed_scenery[*p.stroke_from];
                    for (usize k = *p.stroke_from + 1; k < p.placed_scenery.size(); ++k)
                        stroke.ids.append_range(p.placed_scenery[k].ids);
                    p.placed_scenery.resize(*p.stroke_from + 1);
                }
                p.stroke_from.reset();
            };
            // A drag let go places the run its ghost showed; a run of one is left to the click.
            if (!input.down && p.drag)
            {
                const std::vector<save::model::PlacedObject> run = std::move(p.drag->fitting);
                p.drag.reset();
                if (run.size() >= 2)
                {
                    p.held_height = run.front().base_height;
                    simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::PlaceScenery { .objects = run, .flatten = p.flatten, .picture = p.picture });
                }
                end_stroke();
                p.ghost_mesh = { };
                return;
            }
            if (!input.down && was_held)
                end_stroke();
            // Scenery goes where the pointer meets the ground or, nearer, an object: then on top of it.
            std::optional<glm::vec3> hit;
            std::optional<f32> top;
            std::optional<rct3::park::Ray> ray;
            if (!input.over_interface && size.x > 0 && size.y > 0)
            {
                ray = rct3::park::view_ray(&scene->camera, size.x / size.y, { 2 * at.x / size.x - 1, 1 - 2 * at.y / size.y });
                if (scene->pick_boxes_of != scene->objects.size())
                    place_objects(scene);
                auto object = rct3::park::object::pick_object(*ray, scene->pick_boxes, &scene->grid, [&](usize i) { return scene->show_scenery && !scene->objects[i].hidden; });
                // Ctrl going down over an item takes its height for the items placed while Ctrl is held.
                if (object && control_pressed)
                {
                    const save::model::PlacedObject& under = scene->objects[object->index];
                    p.held_height = under.base_height.value_or(rct3::park::ride::ride_site({ under.col, under.row }, { 1, 1 }, { }, &scene->grid).height);
                }
                if (object)
                {
                    // Only a top pointed at takes the item; past a side, as of a tree's crown, it goes on the ground.
                    const auto box = std::ranges::find(scene->pick_boxes, object->index, &rct3::park::object::PickBox::object_index);
                    if ((ray->origin + ray->direction * object->distance).y >= box->park_high.y - kTopSlack)
                        top = box->park_high.y;
                    else
                        object.reset();
                }
                if (const auto distance = object ? std::optional(object->distance) : rct3::park::object::ground_hit(*ray, &scene->grid))
                    hit = ray->origin + ray->direction * *distance;
            }
            const std::array squares { std::max<i32>(1, static_cast<i32>(p.item->width)), std::max<i32>(1, static_cast<i32>(p.item->length)) };
            // Benches, bins, lamps and signs go only on paths, against the side or in the middle the path offers.
            save::model::PlacedObject probe;
            probe.overlay = p.item->overlay;
            probe.symbol = p.item->symbol;
            const auto model = load_object_model(scene, &p.models, assets, &probe) ? scene->models.find(rct3::park::object::model_ref(&probe)) : scene->models.end();
            const auto positioning = model != scene->models.end() ? static_cast<rct3::park::object::Positioning>(model->second.positioning) : rct3::park::object::Positioning::Tile;
            p.absolute = false;
            // An item with no scatter tab is not scattered, though the brush was left on for one before it.
            if (positioning != rct3::park::object::Positioning::Tile && positioning != rct3::park::object::Positioning::Quarter)
                p.scatter = rct3::park::Scatter::Off;
            if (rct3::park::path::on_paths(positioning))
            {
                p.lift.reset();
                const auto spot = hit ? rct3::park::path::furniture_spot(scene->footpaths.paths, &scene->grid, *hit, positioning, p.turn, model != scene->models.end() ? model->second.path_rules : rct3::park::object::PathRules { }) : std::nullopt;
                if (!spot)
                {
                    p.site.reset();
                    p.problem = rct3::park::ride::SiteProblem::OffPath;
                    p.ghost_mesh = { };
                    return;
                }
                p.site = rct3::park::ride::RideSite { spot->tile.col, spot->tile.row, spot->turn.value, spot->height, { 1, 1 } };
                // On the ground it follows the land; on a deck it keeps the deck's height.
                p.ground = spot->raised ? rct3::park::ride::ride_site({ spot->tile.col, spot->tile.row }, squares, { }, &scene->grid).height : spot->height;
                p.absolute = spot->raised;
                const save::model::PlacedObject o = *ghost_object(&p);
                p.problem = fit_rules(&scene->game) == rct3::park::FitRules::Park && !rct3::park::object::on_owned_land(&o, squares, &scene->grid) ? rct3::park::ride::SiteProblem::NotOwned : spot->refused || rct3::park::path::furniture_taken(scene->objects, &scene->models, &o, positioning) ? rct3::park::ride::SiteProblem::Blocked : rct3::park::ride::SiteProblem::None;
                p.affordable = !scene->park.cash || *scene->park.cash >= p.item->price;
                show_ghost();
                return;
            }
            if (input.shift && p.site && p.lift)
            {
                if (ray)
                    follow_lift(*ray);
            }
            else
            {
                const glm::vec2 spot = hit ? glm::vec2 { (hit->x - scene->grid.origin_x) / scene->grid.tile_size_x, (hit->z - scene->grid.origin_z) / scene->grid.tile_size_z } : glm::vec2 { -1.0f };
                const auto col = static_cast<i32>(std::floor(spot.x));
                const auto row = static_cast<i32>(std::floor(spot.y));
                if (!hit || !scene->grid.contains(col, row))
                {
                    p.site.reset();
                    p.lift.reset();
                    p.ghost_mesh = { };
                    return;
                }
                const glm::vec2 inside { spot.x - static_cast<f32>(col), spot.y - static_cast<f32>(row) };
                p.site = rct3::park::ride::ride_site({ col, row }, squares, rct3::park::object::snapped_turn(positioning, inside).value_or(p.turn), &scene->grid);
                p.ground = p.site->height;
                // Rounded up, less a hair, so an item lands on a top that is a whole unit high.
                if (top)
                    p.site->height = std::max(p.site->height, static_cast<i32>(std::ceil(*top - 0.005f)));
                if (input.control && p.held_height)
                    p.site->height = std::max(p.ground, *p.held_height);
                p.quadrant = (inside.x >= 0.5f ? 1 : 0) + (inside.y >= 0.5f ? 2 : 0);
                p.lift = input.shift ? std::optional(RidePlacing::Lift { *hit, p.site->height }) : std::nullopt;
            }
            const auto problem = [&] {
                const save::model::PlacedObject o = *ghost_object(&p);
                const rct3::park::ride::SiteProblem fit = rct3::park::scenery_problem(std::span(&o, 1), &scene->models, &p.scenery_room, scene->footpaths.paths, &scene->grid, fit_rules(&scene->game));
                if (fit != rct3::park::ride::SiteProblem::NotOwned && p.item->kind == rct3::park::BuildKind::Shelter && !rct3::park::enclosure_under(&scene->enclosures, { p.site->col, p.site->row }, p.site->span))
                    return rct3::park::ride::SiteProblem::OffEnclosure;
                return fit;
            };
            p.problem = problem();
            // Raised with Shift into something, it climbs onto the top of what is there; with no room near, it
            // drops back to where Shift went down.
            if (input.shift && p.lift && (p.problem == rct3::park::ride::SiteProblem::Blocked || p.problem == rct3::park::ride::SiteProblem::Path))
            {
                const i32 from = p.site->height;
                for (i32 step = 1; step <= kClimbReach && (p.problem == rct3::park::ride::SiteProblem::Blocked || p.problem == rct3::park::ride::SiteProblem::Path); ++step)
                {
                    p.site->height = from + step;
                    p.problem = problem();
                }
                if (p.problem != rct3::park::ride::SiteProblem::None)
                {
                    p.site->height = p.lift->height;
                    p.problem = problem();
                }
            }
            // Set on the ground with a levelling tab lit, the ground under it is levelled to it first, as the action
            // does (simulation/actions/scenery.hpp), for what that costs besides.
            p.levelling = { };
            if (const save::model::PlacedObject o = *ghost_object(&p); p.flatten != rct3::park::ride::Flatten::Off && !p.moving && model != scene->models.end() && rct3::park::levels_ground(model->second.category) && rct3::park::object::on_ground(&o))
            {
                p.levelling = rct3::park::ride::levelled_ground(&*p.site, p.flatten, &scene->grid);
                if (!rct3::park::ground::allow_cuts(&p.levelling, &scene->grid, &p.holds, scene->footpaths.water.bodies))
                    p.levelling = { };
            }
            p.levelling_cost = rct3::park::ground::cuts_cost(&p.levelling, &scene->grid);
            p.affordable = !scene->park.cash || *scene->park.cash >= p.item->price + p.levelling_cost;
            const bool runs = p.item->kind == rct3::park::BuildKind::Scenery && !p.moving && !p.absolute && !input.shift && !input.over_interface;
            const auto fits = [&](const save::model::PlacedObject& o) { return rct3::park::scenery_problem(std::span(&o, 1), &scene->models, &p.scenery_room, scene->footpaths.paths, &scene->grid, fit_rules(&scene->game)) == rct3::park::ride::SiteProblem::None; };
            // While the button is held the scatter brush puts an item a frame at a random spot round the pointer, in
            // a random turn, where it fits.
            if (p.scatter != rct3::park::Scatter::Off && runs && input.down && hit)
            {
                if (pressed)
                    p.scattered.clear();
                if (!p.scatter_stream)
                    p.scatter_stream = random::stream(scene->seed, random::RandomStream::Scenery);
                const glm::vec2 centre { (hit->x - scene->grid.origin_x) / scene->grid.tile_size_x, (hit->z - scene->grid.origin_z) / scene->grid.tile_size_z };
                if (const auto spot = rct3::park::scatter_spot(&*p.scatter_stream, centre, kScatterReach, p.scatter, p.scattered); spot && scene->grid.contains(static_cast<i32>(std::floor(spot->x)), static_cast<i32>(std::floor(spot->y))))
                {
                    p.scattered.push_back(*spot);
                    const save::model::Tile tile { static_cast<i32>(std::floor(spot->x)), static_cast<i32>(std::floor(spot->y)) };
                    const rct3::park::ride::RideSite ground = rct3::park::ride::ride_site(tile, squares, rct3::park::ModelTurn::from(static_cast<i32>(random::below(&*p.scatter_stream, 4))), &scene->grid);
                    save::model::PlacedObject o = *ghost_object(&p);
                    o.col = tile.col;
                    o.row = tile.row;
                    o.rotation = ground.turn.value;
                    o.quadrant = (spot->x - static_cast<f32>(tile.col) >= 0.5f ? 1 : 0) + (spot->y - static_cast<f32>(tile.row) >= 0.5f ? 2 : 0);
                    o.base_height = ground.height;
                    o.height_offset = 0;
                    if (fits(o))
                        simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::PlaceScenery { .objects = { o }, .flatten = p.flatten, .picture = p.picture });
                }
                p.ghost_mesh = { };
                return;
            }
            // A drag from where the button went down on a ghost that fits spans a run of the item; the ghost shows
            // those of it that fit (park/scenery_runs.hpp).
            if (pressed && runs && p.scatter == rct3::park::Scatter::Off && p.problem == rct3::park::ride::SiteProblem::None)
                p.drag = RidePlacing::Drag { .first = *ghost_object(&p), .fitting = { } };
            if (p.drag)
            {
                const bool across = p.drag->first.rotation % 2 != 0;
                p.drag->fitting.clear();
                for (save::model::PlacedObject& o : rct3::park::dragged_items(&p.drag->first, { p.site->col, p.site->row }, positioning, across ? std::array { squares[1], squares[0] } : squares))
                {
                    o.base_height = rct3::park::ride::ride_site({ o.col, o.row }, squares, rct3::park::ModelTurn::from(o.rotation), &scene->grid).height + o.height_offset;
                    if (fits(o))
                        p.drag->fitting.push_back(std::move(o));
                }
                p.affordable = !scene->park.cash || scene->park.cash->value >= p.item->price.value * static_cast<i64>(p.drag->fitting.size());
                p.ghost_mesh = rct3::park::object::object_mesh(p.drag->fitting, &scene->models, &scene->grid);
                const glm::vec4 tint = p.affordable ? kGhostTint : kRefusedTint;
                for (rct3::park::GroundVertex& v : p.ghost_mesh.vertices)
                    v.colour *= tint;
                ghost_textures(device, scene, &p.ghost_mesh);
                return;
            }
            show_ghost();
            return;
        }
        if (p.step == RidePlacing::Step::Ride && input.shift && p.site && p.lift)
        {
            // Raised, it stays on its tiles.
            if (!input.over_interface && size.x > 0 && size.y > 0)
                follow_lift(rct3::park::view_ray(&scene->camera, size.x / size.y, { 2 * at.x / size.x - 1, 1 - 2 * at.y / size.y }));
            p.problem = rct3::park::ride::site_problem(&*p.site, &scene->grid, scene->footpaths.paths, &p.solids);
            if (p.problem == rct3::park::ride::SiteProblem::None)
                p.problem = rct3::park::ride::water_problem(&*p.site, p.item->water_only, scene->footpaths.water.bodies);
            // Raised, it stands over the ground as it is, so none may rise into it; lowered, it lies wholly under it.
            if (p.problem == rct3::park::ride::SiteProblem::None && p.site->height > p.ground)
                p.problem = rct3::park::ride::ground_problem(&*p.site, &scene->grid);
            else if (p.problem == rct3::park::ride::SiteProblem::None && p.site->height < p.ground && !buried())
                p.problem = rct3::park::ride::SiteProblem::IntoGround;
            p.affordable = !scene->park.cash || *scene->park.cash >= p.item->price;
            show_ghost();
            return;
        }
        const auto tile = input.over_interface ? std::nullopt : ground_tile(scene, at, size);
        if (!tile)
        {
            if (p.step == RidePlacing::Step::Ride)
                p.site.reset();
            p.door.reset();
            p.ghost_mesh = { };
            return;
        }
        const std::span<const save::model::PathTile> paths = scene->footpaths.paths;
        if (p.step == RidePlacing::Step::Ride)
        {
            const std::array squares { static_cast<i32>(p.item->width), static_cast<i32>(p.item->length) };
            p.site = rct3::park::ride::ride_site({ tile->col, tile->row }, squares, p.turn, &scene->grid);
            // Unless the ground is levelled for it, it stands clear of the ground.
            if (p.flatten == rct3::park::ride::Flatten::Off)
                p.site->height = rct3::park::ride::clear_height(&*p.site, &scene->grid);
            p.ground = p.site->height;
            // A ride that goes only on water floats on it, the lake's floor left as it is.
            if (const auto surface = rct3::park::water::water_surface(scene->footpaths.water.bodies, *tile); p.item->water_only && surface)
                p.site->height = std::max(p.site->height, *surface);
            p.lift.reset();
            if (input.shift && size.x > 0 && size.y > 0)
            {
                const rct3::park::Ray ray = rct3::park::view_ray(&scene->camera, size.x / size.y, { 2 * at.x / size.x - 1, 1 - 2 * at.y / size.y });
                if (const auto distance = rct3::park::object::ground_hit(ray, &scene->grid))
                    p.lift = RidePlacing::Lift { ray.origin + ray.direction * *distance, p.site->height };
            }
            p.problem = rct3::park::ride::site_problem(&*p.site, &scene->grid, paths, &p.solids);
            if (p.problem == rct3::park::ride::SiteProblem::None)
                p.problem = rct3::park::ride::water_problem(&*p.site, p.item->water_only, scene->footpaths.water.bodies);
            // The ground under it is levelled, unless a tile of its footprint may not be; then, as when it is not
            // levelled, the ground may not rise over its base. A tile round it that may not be levelled stays.
            p.levelling = p.item->water_only ? rct3::park::ground::GroundCuts { } : rct3::park::ride::levelled_ground(&*p.site, p.flatten, &scene->grid);
            (void)rct3::park::ground::allow_cuts(&p.levelling, &scene->grid, &p.holds, scene->footpaths.water.bodies);
            p.levelling_cost = rct3::park::ground::cuts_cost(&p.levelling, &scene->grid);
            if (p.problem == rct3::park::ride::SiteProblem::None && p.levelling.footprint.empty())
                p.problem = rct3::park::ride::ground_problem(&*p.site, &scene->grid);
            p.affordable = !scene->park.cash || *scene->park.cash >= p.item->price + p.levelling_cost;
        }
        else
        {
            if (!p.stations.empty())
            {
                p.door = p.base ? rct3::park::ride::door_spot(&*p.base, { tile->col, tile->row }) : rct3::park::ride::station_door_spot(p.stations, { tile->col, tile->row });
                p.door->height = p.base ? p.base->height : p.door->height;
                p.ground = rct3::park::ride::ride_site({ p.door->col, p.door->row }, { 1, 1 }, { }, &scene->grid).height;
                p.site = rct3::park::ride::RideSite { .col = p.door->col, .row = p.door->row, .height = p.door->height };
                // The other door kept at the station this one goes to keeps its tile.
                const auto& kept = scene->rides.rides.at(p.placed.index).stations;
                const usize k = p.base ? 0 : rct3::park::ride::door_station(p.stations, kept, *p.door);
                const auto& other = k >= kept.size() ? std::nullopt : p.step == RidePlacing::Step::Exit ? kept[k].entrance_spot : kept[k].exit_spot;
                p.entrance = other ? std::optional(rct3::park::ride::DoorSpot::of(&*other)) : std::nullopt;
            }
            else
                p.door = rct3::park::ride::door_spot(&*p.site, { tile->col, tile->row });
            p.problem = rct3::park::ride::door_problem(&*p.site, *p.door, p.entrance, &scene->grid, paths, &p.solids);
            // The ride's own door of that kind standing there moves when this one is placed, so it is no block.
            const bool exit = p.step == RidePlacing::Step::Exit;
            if (p.problem == rct3::park::ride::SiteProblem::Blocked && std::ranges::any_of(scene->rides.rides.at(p.placed.index).stations, [&](const save::model::Station& st) {
                    const auto& old = exit ? st.exit_spot : st.entrance_spot;
                    return old && old->col == p.door->col && old->row == p.door->row;
                }))
                p.problem = rct3::park::ride::SiteProblem::None;
            p.affordable = true;
        }
        show_ghost();
    }

    void show_changed_looks(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets)
    {
        simulation::actions::Changed& changed = scene->actions.changed;
        if (!changed.painted_objects.empty())
            scene->advert_boards.stale = true;
        for (const u64 id : changed.painted_objects)
            if (const auto o = std::ranges::find(scene->objects, id, &save::model::PlacedObject::id); o != scene->objects.end())
                park::change_object(device, scene, save::model::PlacedObjectIndex { static_cast<usize>(o - scene->objects.begin()) }, [](save::model::PlacedObject&) { });
        // Repainted cars are drawn again where they stand; their trains run on.
        if (!changed.painted_cars.empty())
        {
            for (usize i = 0; i < scene->cars.size(); ++i)
                if (const save::model::Ride& ride = scene->rides.rides[scene->car_spots[i].ride.value]; std::ranges::contains(changed.painted_cars, ride.base.id))
                    scene->cars[i].colours = { ride.car_colours[0], ride.car_colours[1], ride.car_colours[2] };
            scene->car_meshes = rct3::park::moving_meshes(scene->cars, &scene->models, &scene->grid);
            rct3::park::move_meshes(&scene->car_meshes, scene->car_mesh_places);
            add_textures(device, scene, scene->car_meshes.mesh.batches);
            for (park::ParkScene::BonedCar& boned : scene->boned_cars)
                if (const auto model = scene->models.find(rct3::park::object::model_ref(&scene->cars[boned.car])); model != scene->models.end())
                {
                    boned.mesh = rct3::park::boned_meshes(&scene->cars[boned.car], &model->second, &scene->grid).meshes;
                    add_textures(device, scene, boned.mesh.mesh.batches);
                }
            changed.painted_cars.clear();
        }
        // New doors are placed again, and the fence round them, painted as it is.
        for (const save::model::ObjectId id : changed.redoored_rides)
            if (const auto ride = simulation::actions::ride_of(&scene->rides, id))
            {
                objects_changed(scene);
                fence_ride(scene, assets, &*ride);
            }
        // A new fence stands round the ride and rails its queues.
        for (const save::model::ObjectId id : changed.fenced_rides)
            if (const auto ride = simulation::actions::ride_of(&scene->rides, id))
            {
                wait_for_build(scene);
                fence_ride(scene, assets, &*ride);
                park::rejoin_queues(scene, assets, save::model::RideIndex { static_cast<usize>(&*ride - scene->rides.rides.data()) });
            }
        changed.painted_objects.clear();
        changed.redoored_rides.clear();
        changed.fenced_rides.clear();
    }

    void show_changed_scenery(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets)
    {
        simulation::actions::Changed& changed = scene->actions.changed;
        if (changed.taken_scenery.empty() && changed.put_scenery.empty() && changed.walled_tiles.empty())
            return;
        RidePlacing& p = scene->placing;
        const auto index_of = [&](u64 id) {
            const auto o = std::ranges::find(scene->objects, id, &save::model::PlacedObject::id);
            return o != scene->objects.end() ? std::optional(save::model::PlacedObjectIndex { static_cast<usize>(o - scene->objects.begin()) }) : std::nullopt;
        };
        const auto spot_of = [&](const save::model::PlacedObject& o) { return site_point(&scene->grid, { o.col, o.row, 0, o.base_height.value_or(0), { 1, 1 } }); };
        for (const simulation::actions::TakenScenery& taken : changed.taken_scenery)
        {
            std::optional<glm::vec3> first;
            std::optional<glm::vec3> last;
            for (const u64 id : taken.objects)
                if (const auto i = index_of(id))
                {
                    const save::model::PlacedObject& o = scene->objects[i->value];
                    first = first.value_or(park::tile_point(&scene->grid, { o.col, o.row }));
                    last = spot_of(o);
                    park::change_object(device, scene, *i, [](save::model::PlacedObject&) { }); // Its bones let it go
                    if (scene->shown_prop == *i)
                    {
                        scene->shown_prop.reset();
                        if (auto info = scene->desktop->root().find_as<ui::screens::info::InfoPanel>(park::kInfoName))
                            info->hide();
                    }
                }
            if (taken.by == simulation::actions::TakenScenery::By::Deleted && first)
                park::float_money(scene, *first, -taken.paid, true);
            else if (taken.by == simulation::actions::TakenScenery::By::TakenBack && last)
                park::float_money(scene, *last, -taken.paid);
        }
        // What was taken stays among the objects, hidden: the tools out see its room free again.
        if (!changed.taken_scenery.empty())
        {
            p.solids_of.reset();
            scene->footpaths.solids_of.reset();
        }
        if (!changed.put_scenery.empty())
            objects_changed(scene);
        for (const simulation::actions::PutScenery& put : changed.put_scenery)
        {
            const auto from = index_of(put.objects.front());
            if (!from)
                continue;
            ++scene->built;
            for (usize i = from->value; i < from->value + put.objects.size() && i < scene->objects.size(); ++i)
                park::animate_scenery(device, scene, save::model::PlacedObjectIndex { i });
            const save::model::PlacedObject placed = scene->objects[from->value];
            const bool item = put.by == simulation::actions::PutScenery::By::Item;
            if (item && p.item && p.item->kind == rct3::park::BuildKind::Scenery)
            {
                p.placed_scenery.push_back({ .ids = put.objects });
                if (p.placed_scenery.size() > kUndoDepth && !p.stroke_from)
                    p.placed_scenery.erase(p.placed_scenery.begin());
            }
            // The woods beyond the edge grow with the park's: a tree planted near it seeds some there.
            if (item && scene->off_map_stream && rct3::park::is_plant(&placed, &scene->models))
            {
                const auto rings = rct3::park::land_rings(&scene->grid, &scene->footpaths.water);
                std::vector<save::model::PlacedObject> trees = rct3::park::off_map_trees(scene->objects, from->value, &scene->models, &scene->grid, &rings, &*scene->off_map_stream);
                if (!trees.empty())
                {
                    logging::logger("park").info("{} more trees beyond the edge", trees.size());
                    scene->objects.insert(scene->objects.end(), std::make_move_iterator(trees.begin()), std::make_move_iterator(trees.end()));
                    objects_changed(scene);
                }
            }
            // Each item of a run floats what it cost, as a click each would; a structure floats its sum.
            if (item)
                for (const u64 id : put.objects)
                    if (const auto i = index_of(id))
                        if (const auto model = scene->models.find(rct3::park::object::model_ref(&scene->objects[i->value])); model != scene->models.end())
                            park::float_money(scene, spot_of(scene->objects[i->value]), -units::Money { model->second.price });
            if (put.by == simulation::actions::PutScenery::By::Structure)
                park::float_money(scene, spot_of(placed), -put.cost);
            logging::logger("park").info("{} {} ({} items) at {},{} height {}", put.by == simulation::actions::PutScenery::By::Move ? "moved" : "placed", placed.symbol, put.objects.size(), placed.col, placed.row, placed.base_height.value_or(0));
            if (put.by == simulation::actions::PutScenery::By::Move && p.moving)
                stop_ride_placing(scene);
            if (put.by == simulation::actions::PutScenery::By::Move && !scene->structures.moving.empty())
                stop_structure_tools(scene);
        }
        for (const save::model::Tile tile : changed.walled_tiles)
            park::wall_changed(device, scene, assets, tile);
        changed.taken_scenery.clear();
        changed.put_scenery.clear();
        changed.walled_tiles.clear();
    }

    void show_changed_attractions(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets)
    {
        simulation::actions::Changed& changed = scene->actions.changed;
        if (changed.built_attractions.empty() && changed.placed_doors.empty())
            return;
        RidePlacing& p = scene->placing;
        // The placing tool still out on what was placed carries on from it.
        const auto placing = [&](rct3::park::BuildKind kind) { return p.item && p.item->kind == kind && p.step == RidePlacing::Step::Ride; };
        const simulation::actions::World world = park::action_world(scene);
        for (const simulation::actions::BuiltAttraction& built : changed.built_attractions)
        {
            using Kind = simulation::actions::BuiltAttraction::Kind;
            if (built.kind == Kind::TrackedRide)
            {
                track::show_new_tracked_ride(scene, assets, built.attraction);
                continue;
            }
            const auto stall = built.kind == Kind::Stall ? simulation::actions::stall_of(&scene->rides, built.attraction) : std::nullopt;
            const auto ride = built.kind == Kind::Stall ? std::nullopt : simulation::actions::ride_of(&scene->rides, built.attraction);
            save::model::AttractionCommon* base = stall ? &stall->base : ride ? &ride->base : nullptr;
            if (base == nullptr || !base->spot)
                continue;
            const rct3::park::AttractionRef ref = stall ? rct3::park::AttractionRef::of(save::model::StallIndex { static_cast<usize>(&*stall - scene->rides.stalls.data()) }) : rct3::park::AttractionRef::of(save::model::RideIndex { static_cast<usize>(&*ride - scene->rides.rides.data()) });
            const save::model::PlacementSpot spot = *base->spot;
            const auto item = simulation::actions::built_from(&world, base);
            const std::array squares { item ? static_cast<i32>(item->width) : 1, item ? static_cast<i32>(item->length) : 1 };
            const rct3::park::ride::RideSite site { .col = spot.col, .row = spot.row, .turn = rct3::park::ride::spot_turn(&spot), .height = spot.height, .span = spot.direction % 2 == 0 ? squares : std::array { squares[1], squares[0] } };
            ++scene->built;
            scene->attractions[spot.object] = ref;
            objects_changed(scene);
            park::float_money(scene, site_point(&scene->grid, site), -built.cost);
            logging::logger("park").info("placed {} at {},{} height {}", base->symbol, spot.col, spot.row, spot.height);
            // Its window opens at once: a stall's or a facility's as the tool goes away, a ride's while its doors are placed.
            scene->info_requested = ref;
            // It takes the name typed in its panel.
            if ((placing(rct3::park::BuildKind::FlatRide) || placing(rct3::park::BuildKind::Shop)) && p.title.find_first_not_of(u' ') != std::u16string::npos && p.title != ui::screens::info::attraction_name(base, &*assets->strings))
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::RenameAttraction { .attraction = base->id, .name = strings::to_utf8(p.title) });
            if (built.kind == Kind::Stall)
            {
                if (const auto o = std::ranges::find(scene->objects, spot.object, &save::model::PlacedObject::id); o != scene->objects.end())
                    park::animate_scenery(device, scene, save::model::PlacedObjectIndex { static_cast<usize>(o - scene->objects.begin()) });
                if (placing(rct3::park::BuildKind::Shop))
                    stop_ride_placing(scene);
            }
            else if (built.kind == Kind::Facility)
            {
                p.unjoined_facilities.emplace_back(ref.ride(), item ? item->type : 0);
                if (placing(rct3::park::BuildKind::Shop))
                    stop_ride_placing(scene);
            }
            else
            {
                fence_ride(scene, assets, &*ride);
                // Rated by what its kind's item says it is worth, from its first test, path or none.
                if (assets->install)
                {
                    save::model::RideModel one;
                    one.rides.push_back(*ride);
                    simulation::value_flat_rides(&scene->sim, { }, &one, simulation::ride_worths(&one, [&](std::string_view path) { return assets->install->find(path); }));
                }
                if (placing(rct3::park::BuildKind::FlatRide))
                {
                    // It takes the tune and colours its panel was given.
                    if (p.tune > 0)
                        simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::SetRideMusic { .ride = ride->base.id, .file = audio::tune_file(p.tune, scene->tunes) });
                    if (const auto o = std::ranges::find(scene->objects, spot.object, &save::model::PlacedObject::id); o != scene->objects.end())
                        for (usize slot = 0; slot < p.colours.size(); ++slot)
                            if (o->colours.at(slot) != p.colours[slot])
                                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::PaintAttraction { .attraction = ride->base.id, .slot = slot, .colour = p.colours[slot] });
                    p.placed = ref;
                    // Its doors' looks show beside its window while they are placed, as a track ride's do.
                    scene->doors_requested = ref.ride();
                    p.step = RidePlacing::Step::Entrance;
                    p.door.reset();
                    p.ghost_mesh = { };
                }
            }
            park::refresh_pavings(scene);
            park::rebuild_ground(device, scene, assets);
        }
        for (const simulation::actions::PlacedDoor& placed : changed.placed_doors)
        {
            const auto ride = simulation::actions::ride_of(&scene->rides, placed.ride);
            if (!ride || placed.station >= ride->stations.size())
                continue;
            const save::model::RideIndex index { static_cast<usize>(&*ride - scene->rides.rides.data()) };
            const save::model::Station& station = ride->stations[placed.station];
            const auto& spot = placed.exit ? station.exit_spot : station.entrance_spot;
            if (!spot)
                continue;
            ++scene->built;
            scene->attractions[spot->object] = rct3::park::AttractionRef::of(index);
            objects_changed(scene);
            logging::logger("park").info("placed the {} of {} at {},{}", placed.exit ? "exit" : "entrance", ride->base.name, spot->col, spot->row);
            const bool tracked = ride->kind != save::model::RideKind::Flat;
            fence_ride(scene, assets, &*ride);
            park::rejoin_queues(scene, assets, index);
            // A ride with both doors joins the paths (join_placed_rides); one the park runs finds its moved door from them.
            if (station.entrance_spot && station.exit_spot && !std::ranges::contains(p.unjoined, index))
                p.unjoined.push_back(index);
            if (p.item && p.placed == rct3::park::AttractionRef::of(index) && (p.step == RidePlacing::Step::Entrance || p.step == RidePlacing::Step::Exit))
            {
                // The entrance down, the exit follows when its station has none, as in the game.
                const bool exit_follows = !placed.exit && !station.exit_spot;
                if (!exit_follows)
                    stop_ride_placing(scene);
                else if (tracked)
                {
                    const rct3::park::BuildItem item = *p.item;
                    if (!start_door_placing(scene, index, &item, std::vector(p.stations), true))
                        stop_ride_placing(scene);
                }
                else
                {
                    p.entrance = rct3::park::ride::DoorSpot::of(&*spot);
                    p.step = RidePlacing::Step::Exit;
                }
                p.door.reset();
                p.ghost_mesh = { };
            }
            park::refresh_pavings(scene);
            park::rebuild_ground(device, scene, assets);
        }
        changed.built_attractions.clear();
        changed.placed_doors.clear();
    }

    namespace
    {
        bool place_ghost(park::ParkScene* scene, const ui::InterfaceAssets* assets)
        {
            RidePlacing& p = scene->placing;
            if (!p.item)
                return false;
            const auto o = ghost_object(&p);
            if (!o || p.problem != rct3::park::ride::SiteProblem::None || !scene->models.contains(rct3::park::object::model_key(&*o)))
                return true;
            // The tool stays out for the next one, as in the game; a prop moved is set down once (show_changed_scenery).
            if (p.step == RidePlacing::Step::Scenery)
            {
                p.held_height = o->base_height;
                // An animal house brings its keeper's hut, whose model is read first.
                if (!p.moving && p.item->kind == rct3::park::BuildKind::Shelter && !p.item->scenery.empty())
                {
                    const save::model::PlacedObject hut { .symbol = p.item->scenery, .overlay = p.item->overlay };
                    (void)load_object_model(scene, &p.models, assets, &hut);
                }
                if (!p.moving)
                    simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::PlaceScenery { .objects = { *o }, .flatten = p.flatten, .picture = p.picture });
                else if (p.moving->value < scene->objects.size() && !scene->objects[p.moving->value].hidden)
                    simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::MoveScenery { .objects = { scene->objects[p.moving->value].id }, .to = { *o } });
                else // Pulled down meanwhile
                    stop_ride_placing(scene);
                p.ghost_mesh = { };
                return true;
            }
            if (p.step == RidePlacing::Step::Ride)
            {
                // The fence it takes, and the tricks a show ride knows (each has a picture in the game's main file,
                // "<trick>Skin"), are read for the action to give them.
                if (!p.item->fence.empty())
                {
                    const save::model::PlacedObject fence { .symbol = p.item->fence, .overlay = p.item->fence_overlay };
                    (void)load_object_model(scene, &scene->placing.models, assets, &fence);
                }
                if (!p.trick_names && assets->install)
                {
                    p.trick_names.emplace();
                    const auto main = assets->install->find("Main.common.ovl");
                    const auto overlay = main ? ovl::Overlay::load(&*main) : std::unexpected(ovl::Error { });
                    for (const ovl::Symbol& symbol : overlay ? overlay->common().symbols : std::vector<ovl::Symbol> { })
                        if (const ovl::SymbolName n = ovl::split_symbol_name(symbol.name); n.tag == "txt" && n.name.contains("Show") && n.name.ends_with("Skin"))
                            p.trick_names->emplace_back(n.name.substr(0, n.name.size() - 4));
                }
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::PlaceAttraction { .item = p.item->symbol, .overlay = p.item->overlay, .col = p.site->col, .row = p.site->row, .turn = p.site->turn, .height = p.site->height, .flatten = p.flatten });
                p.ghost_mesh = { };
                return true;
            }
            // Each door of a tracked ride goes to the station it stands beside; a station on a base of its own is the only one.
            const save::model::Ride& ride = scene->rides.rides.at(p.placed.index);
            const usize station = p.stations.empty() || p.base ? 0 : rct3::park::ride::door_station(p.stations, ride.stations, *p.door);
            // Its station's platforms, which show steps down to the door, are built as it is placed.
            if (ride.kind != save::model::RideKind::Flat)
                (void)track::read_platforms(scene, save::model::RideIndex { p.placed.index }, assets);
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::PlaceRideDoor { .ride = ride.base.id, .door = { .col = p.door->col, .row = p.door->row, .turn = p.door->turn, .height = p.site->height }, .exit = p.step == RidePlacing::Step::Exit, .station = station, .symbol = o->symbol, .overlay = o->overlay });
            p.door.reset();
            p.ghost_mesh = { };
            return true;
        }
    } // namespace

    bool ride_placing_click([[maybe_unused]] const render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets)
    {
        // With the scatter brush on, a click puts down only what the brush scattered while it was held.
        if (scene->placing.item && scene->placing.step == RidePlacing::Step::Scenery && scene->placing.scatter != rct3::park::Scatter::Off)
            return true;
        return place_ghost(scene, assets);
    }

    rct3::park::TerrainMesh stall_arrow(const park::ParkScene* scene)
    {
        const RidePlacing& p = scene->placing;
        constexpr f32 kArrowLift = 0.04f; ///< Over the ground or path under it, so it shows
        if (!p.item || p.item->kind != rct3::park::BuildKind::Shop || !p.item->stall || p.step != RidePlacing::Step::Ride || !p.site || p.ghost_mesh.vertices.empty())
            return { };
        return rct3::park::facing_arrow(p.site->col, p.site->row, static_cast<f32>(p.site->height) + kArrowLift, rct3::park::ride::served_side(p.site->turn), &scene->grid);
    }

    void draw_ride_placing_ghost(render::Device* device, const park::ParkScene* scene, glm::mat4 transform, const render::SceneLight* light)
    {
        if (scene->placing.item && !scene->placing.ghost_mesh.vertices.empty())
            draw_ghost_mesh(device, scene, &scene->placing.ghost_mesh, transform, light);
        const rct3::park::TerrainMesh arrow = stall_arrow(scene);
        park::draw_build_arrow(device, scene, &arrow, rct3::park::ground::kStallArrowPicture, transform);
    }

} // namespace rct3::scene
