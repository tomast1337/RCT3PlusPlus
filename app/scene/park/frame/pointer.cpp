// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "park/item_category.hpp"
#include "park/object/models.hpp"
#include "park/object/pick.hpp"
#include "park/tile_shaping.hpp"
#include "profiling/profiler.hpp"
#include "save/model/world.hpp"
#include "scene/enclosure_tools.hpp"
#include "scene/park/animal_sale.hpp"
#include "scene/park/attraction_state.hpp"
#include "scene/park/camera_controls.hpp"
#include "scene/park/debug_tab.hpp"
#include "scene/park/deleting.hpp"
#include "scene/park/footpaths.hpp"
#include "scene/park/frame/steps.hpp"
#include "scene/park/ground.hpp"
#include "scene/park/holding.hpp"
#include "scene/park/info_panel.hpp"
#include "scene/park/management.hpp"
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
#include "simulation/animals.hpp"
#include "simulation/balloons.hpp"
#include "simulation/components.hpp"
#include "simulation/fence_wear.hpp"
#include "simulation/guests.hpp"
#include "simulation/holding.hpp"
#include "simulation/parties.hpp"
#include "simulation/rides.hpp"
#include "simulation/staff/patrol.hpp"
#include "simulation/stalls.hpp"
#include "simulation/swimming.hpp"
#include "simulation/systems.hpp"
#include "simulation/toys.hpp"
#include "ui/screens/build/delete_area.hpp"
#include "ui/screens/info/attraction.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <string_view>
#include <utility>

namespace rct3::scene::park::frame
{

    namespace
    {

        /// Of the pointer between pressing and letting go, in interface units, beyond which it is no click.
        constexpr f32 kClickSlack = 4;
        constexpr glm::vec4 kDeleteMarkColour { 1.0f, 0.35f, 0.3f, 0.9f };

        constexpr units::Seconds kHoverPickInterval { 0.1f }; ///< Between looks at what is under the pointer, for its look

        /// What the pointer is on: an attraction, a person of the shown people, a prop of the objects or a zoo
        /// animal, in its crate or out.
        struct Picked
        {
            std::optional<rct3::park::AttractionRef> attraction;
            std::optional<usize> person;
            std::optional<save::model::PlacedObjectIndex> prop;
            std::optional<entt::entity> animal;
            std::optional<entt::entity> balloon; ///< A loose one, floating off
        };
        /// What is under the pointer at `at`, in interface units on a screen of `size`: the nearest of an
        /// attraction, a prop and a person.
        Picked picked_at(const ParkScene* scene, ui::Point at, ui::Point size)
        {
            if (size.x <= 0 || size.y <= 0)
                return { };
            const glm::vec2 ndc { 2 * at.x / size.x - 1, 1 - 2 * at.y / size.y };
            const rct3::park::Ray ray = rct3::park::view_ray(&scene->camera, size.x / size.y, ndc);
            // What is hidden cannot be clicked.
            if (scene->pick_boxes_of != scene->objects.size())
                place_objects(scene);
            const auto object = rct3::park::object::pick_object(ray, scene->pick_boxes, &scene->grid, [&](usize i) {
                const save::model::PlacedObject& o = scene->objects[i];
                return scene->show_scenery && !o.hidden && (scene->attractions.contains(o.id) || o.fixture || clickable_prop(scene, &o) || park_entrance(&scene->models, &o) || launcher_to_tie(scene, i));
            });
            std::vector<glm::mat4> placements;
            if (scene->show_people)
            {
                placements.reserve(scene->shown_people.size());
                for (const ShownPerson& p : scene->shown_people)
                    placements.push_back(scene->simulate && p.guest != entt::null ? glm::translate(glm::mat4(1.0f), standing_at(scene, &p)) : p.pose.world);
            }
            const auto person = rct3::park::object::pick_person(ray, placements, &scene->grid);
            // An animal is hit in the box round its body at rest, a crate in about the crate's.
            std::optional<entt::entity> animal;
            f32 animal_distance = rct3::park::object::ground_hit(ray, &scene->grid).value_or(rct3::park::kFar);
            const auto hit_animal = [&](entt::entity e, const glm::mat4& world, glm::vec3 low, glm::vec3 high) {
                const glm::mat4 back = glm::inverse(world);
                const rct3::park::Ray local { glm::vec3(back * glm::vec4(ray.origin, 1.0f)), glm::vec3(back * glm::vec4(ray.direction, 0.0f)) };
                if (const auto t = rct3::park::object::box_hit(local, low, high); t && *t < animal_distance)
                {
                    animal_distance = *t;
                    animal = e;
                }
            };
            if (scene->show_scenery)
            {
                const DrawnAnimals& drawn = scene->drawn_animals;
                for (usize i = 0; i < drawn.placed.size() && i < drawn.placed_animals.size(); ++i)
                    hit_animal(drawn.placed_animals[i], drawn.placed[i].world, drawn.placed[i].body->low, drawn.placed[i].body->high);
                constexpr glm::vec3 kCrateHalf { 0.8f, 1.6f, 0.8f };
                for (const entt::entity e : drawn.crated)
                    if (const auto* pose = scene->sim.registry.try_get<simulation::Pose>(e))
                        hit_animal(e, glm::translate(glm::mat4(1.0f), pose->position), { -kCrateHalf.x, 0, -kCrateHalf.z }, kCrateHalf);
                // A toy, in about its size; it opens its own window as an animal does.
                constexpr glm::vec3 kToyHalf { 0.5f, 0.8f, 0.5f };
                for (const auto [e, toy, pose] : scene->sim.registry.view<const simulation::Toy, const simulation::Pose>().each())
                    hit_animal(e, glm::translate(glm::mat4(1.0f), pose.position), { -kToyHalf.x, 0, -kToyHalf.z }, kToyHalf);
            }
            // A loose balloon, in a box about its balloon above the string, unless the ground, an animal, a person or an
            // attraction is nearer. Scenery's boxes are loose round its models (the camera may even be inside a tree's),
            // so a balloon seen through one takes the click.
            {
                constexpr glm::vec3 kBalloonLow { -0.35f, 1.0f, -0.35f }, kBalloonHigh { 0.35f, 1.8f, 0.35f }; ///< About the balloon of its shape
                std::optional<entt::entity> balloon;
                const bool attraction_hit = object && scene->attractions.contains(scene->objects[object->index].id);
                f32 nearest = std::min({ animal_distance, person ? person->distance : rct3::park::kFar, attraction_hit ? object->distance : rct3::park::kFar });
                for (const auto [e, loose] : scene->sim.registry.view<const simulation::LooseBalloon>().each())
                {
                    const glm::vec3 at = simulation::balloon_place(&scene->sim, e, scene->sim_time);
                    if (const auto t = rct3::park::object::box_hit({ ray.origin - at, ray.direction }, kBalloonLow, kBalloonHigh); t && *t < nearest)
                    {
                        nearest = *t;
                        balloon = e;
                    }
                }
                if (balloon)
                    return { .balloon = balloon };
            }
            // Scenery's boxes are loose round its models, so an animal seen through one takes the click; only a
            // nearer attraction or person keeps it.
            const bool attraction_first = object && object->distance < animal_distance && scene->attractions.contains(scene->objects[object->index].id);
            if (animal && (!person || animal_distance < person->distance) && !attraction_first)
                return { .animal = animal };
            if (person && (!object || person->distance < object->distance))
                return { .attraction = std::nullopt, .person = person->index, .prop = std::nullopt };
            // A fence the park built takes the click and does nothing with it, as in the game; a changing room
            // opens its panel.
            if (!object || (scene->objects[object->index].fixture && !pool_room(scene, &scene->objects[object->index])))
                return { };
            const auto owner = scene->attractions.find(scene->objects[object->index].id);
            if (owner != scene->attractions.end())
                return { .attraction = owner->second, .person = std::nullopt, .prop = std::nullopt };
            return { .attraction = std::nullopt, .person = std::nullopt, .prop = save::model::PlacedObjectIndex { object->index } };
        }

    } // namespace

    bool park_entrance(const rct3::park::object::ObjectModels* models, const save::model::PlacedObject* o)
    {
        const auto model = models->find(rct3::park::object::model_ref(o));
        return !o->hidden && model != models->end() && model->second.category == std::to_underlying(rct3::park::ItemCategory::ParkEntrance);
    }

    void pick_hover(ParkScene* scene, ui::PointerState pointer, bool over, std::optional<ui::screens::info::InfoPanel&> info, units::Seconds elapsed)
    {
        const ui::Desktop& desktop = *scene->desktop;
        // What a click would open, for the pointer's look; not looked at every frame, as picking walks the park.
        scene->since_hover_pick += elapsed;
        if (over || !pointer.present || !info || scene->turning || scene->dragging)
            scene->hover_pickable = false;
        else if (scene->since_hover_pick >= kHoverPickInterval)
        {
            const profiling::Scope zone("HoverPick");
            const ui::Rect screen = desktop.root().rect();
            const Picked picked = picked_at(scene, pointer.position, { screen.width(), screen.height() });
            scene->hover_pickable = picked.person || picked.attraction || picked.prop || picked.animal || picked.balloon;
            scene->since_hover_pick = { };
        }
    }

    void use_park_tools(render::Device* device, ParkScene* scene, const ui::InterfaceAssets* assets, const ParkInput* input, ui::PointerState pointer, bool over, units::Seconds elapsed)
    {
        ui::Desktop& desktop = *scene->desktop;
        const ui::Rect view = desktop.root().rect();
        // A person picked up hangs over what the pointer is on; a right click puts them back.
        hold_person(scene, pointer.position, { view.width(), view.height() }, input->right && !over ? Hold::GiveBack : Hold::Carry);
        // A stroke over the ground while the path panel shows its controls lays paths on every tile it spans.
        const bool going = !scene->footpaths.brush.empty() || scene->footpaths.slope_press.has_value();
        footpath_drag(scene, pointer.position, { view.width(), view.height() }, { .down = pointer.down && !input->middle && (going || !over), .over_interface = over, .shift = input->shift, .control = input->control, .cancel = input->right });
        // The tools below work with the left button alone.
        const ToolInput tool_input { .down = pointer.down && !input->right && !input->middle, .over_interface = over, .shift = input->shift, .control = input->control };
        update_ride_looks(device, scene, assets);
        update_ride_placing(device, scene, assets, pointer.position, { view.width(), view.height() }, tool_input, input->commands);
        update_land_tools(device, scene, assets, pointer.position, { view.width(), view.height() }, tool_input, elapsed);
        update_enclosing(device, scene, assets, pointer.position, { view.width(), view.height() }, tool_input);
        update_pooling(device, scene, assets, pointer.position, { view.width(), view.height() }, tool_input, typing(scene) ? std::span<const ui::PlayCommand> { } : std::span(input->commands));
        // The area delete tool marks the tiles a drag spans; its panel clears them or deletes what stands there.
        DeleteTools& deleting = scene->deleting;
        const bool area = deleting.tool == DeleteTools::Tool::Area;
        const auto tile = area && !over ? ground_tile(scene, pointer.position, { view.width(), view.height() }) : std::nullopt;
        if (area && pointer.down && !input->right && !input->middle && (deleting.dragging || tile))
        {
            if (!deleting.dragging)
                deleting.corner = tile;
            deleting.dragging = true;
            if (tile)
                deleting.other = tile;
        }
        else
            deleting.dragging = false;
        if (auto panel = desktop.root().find_as<ui::screens::build::DeleteAreaPanel>(kDeleteAreaName); panel && area)
        {
            panel->set_marked(deleting.corner.has_value());
            const auto asked = panel->take_action();
            if (asked == ui::screens::build::DeleteAreaAction::Delete && deleting.corner && deleting.other)
                delete_area(scene, assets, *deleting.corner, *deleting.other);
            if (asked)
            {
                deleting.corner.reset();
                deleting.other.reset();
            }
        }
        std::optional<std::array<i32, 4>> marks;
        if (area && deleting.corner && deleting.other)
            marks = std::array { std::min(deleting.corner->col, deleting.other->col), std::min(deleting.corner->row, deleting.other->row), std::max(deleting.corner->col, deleting.other->col), std::max(deleting.corner->row, deleting.other->row) };
        else if (tile)
            marks = std::array { tile->col, tile->row, tile->col, tile->row };
        if (marks != deleting.drawn)
        {
            rct3::park::TerrainMesh mesh;
            if (marks)
                rct3::park::tile_marks(&mesh, &scene->grid, (*marks)[0], (*marks)[1], (*marks)[2], (*marks)[3], rct3::park::TilePart::Whole, kDeleteMarkColour);
            set_view_lines(device, &scene->delete_marks, &mesh);
            deleting.drawn = marks;
        }
        update_structure_tools(device, scene, assets, pointer.position, { view.width(), view.height() }, tool_input, input->commands);
    }

    void click_park(const render::Device* device, ParkScene* scene, ui::InterfaceAssets* assets, const config::game::GameOptions* options, const ParkInput* input, ui::PointerState pointer, bool over, ui::screens::info::InfoPanel* info)
    {
        ui::Desktop& desktop = *scene->desktop;
        const ui::Rect view = desktop.root().rect();
        // What the delete menu's tool takes at `at`: an attraction is asked about first; a changing room, a prop
        // or a path goes at once, and the tool stays out.
        const auto delete_under = [&](ui::Point at, ui::Point size) {
            const Picked picked = picked_at(scene, at, size);
            if (picked.attraction)
                ask_demolish(scene, &*assets->strings, &assets->palette, { *picked.attraction });
            else if (const auto room = picked.prop ? pool_room(scene, &scene->objects[picked.prop->value]) : std::nullopt)
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::RemovePoolRoom { .room = { scene->pools.rooms[*room].col, scene->pools.rooms[*room].row } });
            else if (picked.prop)
                ask_delete_props(scene, std::span(&*picked.prop, 1));
            else if (const auto path = footpath_at(scene, at, size))
                remove_footpaths(scene, assets, std::span(&*path, 1));
            // What was taken stays among the objects, hidden: the tools out see its room free again.
            scene->placing.solids_of.reset();
            scene->footpaths.solids_of.reset();
        };
        // A click is the left button pressed and let go over the park without the pointer going far.
        if (pointer.down && !scene->press && !over && !input->right && !input->middle)
        {
            scene->press = pointer.position;
            scene->stroke.clear();
        }
        // While pressed, the pointer's way over a pool's water, for the waves it may draw there.
        if (pointer.down && scene->press && view.width() > 0 && view.height() > 0)
        {
            const glm::vec2 ndc { 2 * pointer.position.x / view.width() - 1, 1 - 2 * pointer.position.y / view.height() };
            const rct3::park::Ray ray = rct3::park::view_ray(&scene->camera, view.width() / view.height(), ndc);
            if (const auto hit = rct3::park::water::water_hit(ray, &scene->water.surface))
                if (const glm::vec3 at = ray.origin + ray.direction * *hit; rct3::park::pools::on_pool_water(&scene->pools, &scene->grid, { at.x, at.z }))
                    scene->stroke.push_back({ at.x, at.z, scene->clock });
        }
        if (!pointer.down && scene->press)
        {
            const ui::Point from = *std::exchange(scene->press, std::nullopt);
            const bool still = std::abs(pointer.position.x - from.x) <= kClickSlack && std::abs(pointer.position.y - from.y) <= kClickSlack;
            const ui::Rect screen = desktop.root().rect();
            // While the path panel shows its controls, a click on the ground picks where the path starts.
            // While painting a patrol area, the left button paints and does not pick.
            if (scene->holding)
                hold_person(scene, pointer.position, { screen.width(), screen.height() }, still && !over ? Hold::PutDown : Hold::Carry);
            else if (painting_patrol(scene) || land_tool(scene) || scene->deleting.tool == DeleteTools::Tool::Area || scene->structures.tool == StructureTools::Tool::Grab || scene->enclosing.item || scene->pooling.item)
                ;
            else if (!still && scene->deleting.tool == DeleteTools::Tool::None && scene->structures.tool == StructureTools::Tool::None && !ride_placing(scene) && !scene->building.ride)
            {
                // With no tool out, a line or a circle drawn on a pool's water makes waves or a whirlpool there.
                if (auto wave = rct3::park::pools::drawn_wave(&scene->pools, &scene->grid, scene->stroke, scene->park_clock))
                {
                    constexpr usize kMostDrawn = rct3::park::pools::kMaxPoolWaves / 2; ///< Chosen by eye: the rest are the machines'
                    if (scene->drawn_waves.size() >= kMostDrawn)
                        scene->drawn_waves.erase(scene->drawn_waves.begin());
                    scene->drawn_waves.push_back(*wave);
                }
            }
            else if (still && !over && scene->deleting.tool == DeleteTools::Tool::One)
                delete_under(pointer.position, { screen.width(), screen.height() });
            else if (still && !over && (structure_tools_click(scene) || ride_placing_click(device, scene, assets) || track::track_building_click(scene, assets, pointer.position, { screen.width(), screen.height() })))
                ;
            else if (still && !over && !footpath_click(scene, pointer.position, { screen.width(), screen.height() }, input->control) && !footpath_panel_open(scene) && !scene->building.ride)
            {
                // Not with the path panel or track building out: a click they did not take would open a window
                // in their place and put them away.
                const Picked picked = picked_at(scene, pointer.position, { screen.width(), screen.height() });
                // A crate is opened by a click on it, with no window, and one round a darted animal is picked up
                // to carry home; an animal out of it opens its window.
                const auto* clicked = picked.animal ? scene->sim.registry.try_get<simulation::Animal>(*picked.animal) : nullptr;
                if (picked.balloon)
                    simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::PopBalloon { .balloon = *picked.balloon });
                else if (clicked != nullptr && clicked->job == simulation::AnimalJob::Crated)
                    simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::OpenCrate { .animal = *picked.animal });
                else if (clicked != nullptr && clicked->job == simulation::AnimalJob::AwaitingPickup)
                    (void)pick_up_animal(scene, *picked.animal);
                else if (picked.animal)
                    open_animal(scene, info, *picked.animal, assets, options);
                else if (picked.person)
                    open_person(scene, info, *picked.person, assets, options);
                else if (picked.attraction)
                    open_info(scene, info, *picked.attraction, assets, options);
                else if (picked.prop && tie_to_launcher(scene, picked.prop->value))
                    ;
                else if (picked.prop)
                {
                    // An entrance opens the park's window, and its own panel too on the park's land.
                    const save::model::PlacedObject& o = scene->objects[picked.prop->value];
                    if (park_entrance(&scene->models, &o))
                    {
                        const ui::screens::management::ManagementFacts facts = management_facts(scene);
                        const ui::screens::info::InfoUnits units = info_units(assets, options);
                        open_management_window(&desktop, scene->layout, ui::screens::management::ManagementTopic::ParkOperations, 0, &facts, &*assets->strings, &assets->palette, &units);
                    }
                    // A changing room's window opens on the tab last open in one.
                    if (pool_room(scene, &o))
                        open_prop(scene, info, *picked.prop, assets, options, scene->room_tab.value_or(ui::screens::info::SceneryTab::RoomDetails));
                    else if (clickable_prop(scene, &o))
                        open_prop(scene, info, *picked.prop, assets, options);
                }
                else
                    ripple_at(scene, pointer.position, { screen.width(), screen.height() });
            }
        }
        if (input->right || input->middle)
            scene->press.reset();
        // A right click deletes what is under the pointer with the tools that build or place things one by one, as
        // the delete menu's tools do, and with the structure and land tools; the tool stays out. Escape puts
        // any away.
        if (input->right && !scene->right_press && !over)
            scene->right_press = pointer.position;
        else if (!input->right && scene->right_press)
        {
            const ui::Point from = *std::exchange(scene->right_press, std::nullopt);
            const ui::Rect screen = desktop.root().rect();
            // Only a still click: a right drag moves the camera and leaves the tool out, as in the game.
            const bool still = std::abs(pointer.position.x - from.x) <= kClickSlack && std::abs(pointer.position.y - from.y) <= kClickSlack;
            if (!still)
                ;
            else if (scene->pooling.item)
            {
                // A pool tool takes up the pool square pointed at first.
                if (!over && !delete_pool_square(scene, pointer.position, { screen.width(), screen.height() }))
                    delete_under(pointer.position, { screen.width(), screen.height() });
            }
            else if (ride_placing(scene) || scene->deleting.tool != DeleteTools::Tool::None || scene->enclosing.item || scene->structures.tool != StructureTools::Tool::None)
            {
                if (!over)
                    delete_under(pointer.position, { screen.width(), screen.height() });
            }
            else if (land_tool(scene))
            {
                // A waterfall pointed at goes first.
                if (!over && !delete_waterfall(scene, pointer.position, { screen.width(), screen.height() }))
                    delete_under(pointer.position, { screen.width(), screen.height() });
            }
            else if (!over)
                (void)footpath_sell(scene, pointer.position, { screen.width(), screen.height() });
        }
    }

    void update_track_tool(render::Device* device, ParkScene* scene, ui::InterfaceAssets* assets, const config::game::GameOptions* options, const ParkInput* input, ui::PointerState pointer, bool over, units::Seconds elapsed)
    {
        const ui::Desktop& desktop = *scene->desktop;
        profiling::section("TrackBuilding", [&] {
            const ui::Rect screen = desktop.root().rect();
            track::update_track_building(device, scene, assets, options->choice(config::game::GameOption::Currency), info_units(assets, options).distance, pointer.position, { screen.width(), screen.height() }, { .over_interface = over, .shift = input->shift }, input->commands, elapsed);
        });
    }

} // namespace rct3::scene::park::frame
