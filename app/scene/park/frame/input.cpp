// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "park/object/pick.hpp"
#include "park/tile_shaping.hpp"
#include "physics/ground.hpp"
#include "physics/racer.hpp"
#include "physics/world.hpp"
#include "profiling/profiler.hpp"
#include "save/model/rides.hpp"
#include "save/model/tutorial.hpp"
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
#include "scene/park/patrol.hpp"
#include "scene/park/people.hpp"
#include "scene/park/questions.hpp"
#include "scene/park/refresh.hpp"
#include "scene/park/ride_camera.hpp"
#include "scene/park/setup.hpp"
#include "scene/park/view.hpp"
#include "scene/pool_tools.hpp"
#include "scene/track/building.hpp"
#include "scene/track/trains.hpp"
#include "scene/zoo_animals.hpp"
#include "simulation/crash.hpp"
#include "ui/screens/park_view/ride_camera.hpp"
#include "ui/screens/park_view/tool_row.hpp"
#include "ui/screens/tutorial/guide.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace rct3::scene::park::frame
{

    namespace
    {

        constexpr f32 kRidePullPerNotch = 0.5f; ///< Of the ride camera's pull back, per wheel notch
        constexpr f32 kRidePullMost = 3;        ///< The most it pulls back, which is squared into metres

    } // namespace

    ParkInput tutorial_input(const ParkInput* given)
    {
        ParkInput limited_input = *given;
        std::erase_if(limited_input.commands, [](ui::PlayCommand c) {
            using enum ui::PlayCommand;
            return std::ranges::contains(std::array { NextCoasterCamType, NextRideCamera, PreviousRideCamera, NextRide, PreviousRide, ToggleRideCamera, FlattenTerrainSmooth, FlattenTerrain, UndoPlacing }, c);
        });
        return limited_input;
    }

    f32 lay_out_interface(render::Device* device, ParkScene* scene, ui::InterfaceAssets* assets)
    {
        // The ground is built before the models that give the rides' and stalls' paving its size are read.
        if (scene->footpaths.pavings_stale)
            profiling::section("Ground", [&] { rebuild_ground(device, scene, assets); });
        profiling::section("LedSigns", [&] { update_led_signs(device, scene, assets); });
        profiling::section("AdvertBoards", [&] { update_advert_boards(device, scene); });
        const f32 scale = scale_for(device, scene);
        const render::Extent extent = device->extent();
        ui::Desktop& desktop = *scene->desktop;
        desktop.layout({ 0, 0, static_cast<f32>(extent.width) / scale, static_cast<f32>(extent.height) / scale });
        return scale;
    }

    ui::KeyboardState take_escape(ParkScene* scene, const ui::InterfaceAssets* assets, const ParkInput* input, const ui::KeyboardState* keyboard)
    {
        ui::Desktop& desktop = *scene->desktop;
        // The exit key (Escape unless rebound) closes what is on top, one thing a press: a person held is put down and
        // a ride left; then the window on top (an item list empties its search first), the open menu, a path trail
        // going on, the tool out with its panel, and the window of a ride or a person. With nothing left it asks to
        // leave, as the guide's quit does, and with that question open it answers it. A window being typed in takes
        // the key itself. The close key closes the window on top alone.
        const bool asking = desktop.root().find(kQuestionName).has_value();
        ui::KeyboardState keys = *keyboard;
        const auto is_escape = [](const ui::KeyPress& k) { return k.key == ui::Key::Escape; };
        const bool exit = std::ranges::contains(input->commands, ui::PlayCommand::ExitGame);
        const bool close = std::ranges::contains(input->commands, ui::PlayCommand::CloseTopmostWindow);
        if (!asking && (exit || close))
        {
            const auto window_of = [&](ui::Widget* w) {
                while (w != nullptr && w->parent() != nullptr && w->parent() != &desktop.root())
                    w = w->parent();
                return w != nullptr && w->name() != kGuideName ? dynamic_cast<ui::widgets::Window*>(w) : nullptr;
            };
            ui::widgets::Window* top = nullptr;
            const auto children = desktop.root().children();
            for (auto it = children.rbegin(); it != children.rend() && top == nullptr; ++it)
                if (auto* window = window_of(it->get()); window != nullptr && window->visible && !window->closing())
                    top = window;
            const auto focus = desktop.keyboard_focus();
            auto tools = desktop.root().find_as<ui::screens::park_view::ToolRow>(kToolsName);
            const bool tool_out = ride_placing(scene) || scene->building.ride || scene->structures.tool != StructureTools::Tool::None || scene->deleting.tool != DeleteTools::Tool::None || scene->pooling.item || scene->enclosing.item || land_tool(scene) || tool_panel_out(scene);
            bool taken = true;
            if (!exit)
            {
                if (top != nullptr && !(focus && window_of(&*focus) != nullptr))
                    top->on_key({ .key = ui::Key::Escape });
                taken = false;
            }
            else if (scene->holding)
                hold_person(scene, { }, { }, Hold::GiveBack);
            else if (scene->riding_along())
                stop_riding(scene);
            else if (focus && window_of(&*focus) != nullptr)
                taken = false; // Left in for the window typed in
            else if (top != nullptr)
                top->on_key({ .key = ui::Key::Escape });
            else if (tools && tools->open_menu())
                tools->close_menu();
            else if (drop_footpath_trail(scene))
                ;
            else if (tool_out)
                put_tools_away(scene);
            else if (auto info = desktop.root().find_as<ui::screens::info::InfoPanel>(kInfoName); info && info->visible)
                hide_info(scene);
            else
                ask_leave(scene, &*assets->strings, &assets->palette);
            if (taken)
                std::erase_if(keys.presses, is_escape);
        }
        return keys;
    }

    InterfacePointer update_interface(render::Device* device, ParkScene* scene, ui::InterfaceAssets* assets, const config::game::GameOptions* options, const ParkInput* input, const ui::KeyboardState* keys, f32 scale, units::Seconds elapsed)
    {
        ui::Desktop& desktop = *scene->desktop;
        // A stall's window shows what it sells by name and picture once those are read.
        if (!scene->carried_read && scene->shown && scene->shown->kind == rct3::park::AttractionRef::Kind::Stall)
        {
            load_carried(device, scene, assets);
            if (auto info = desktop.root().find_as<ui::screens::info::InfoPanel>(kInfoName))
                show_info_page(scene, &*info, assets, options);
        }

        ui::PointerState pointer = input->pointer;
        pointer.position = { pointer.position.x / scale, pointer.position.y / scale };
        scene->current_fonts = &ui::fonts_for(device, assets, desktop.root().rect().width());
        const bool over_interface = profiling::section("Interface", [&] { return desktop.update(pointer, keys, { elapsed, scene->current_fonts }); });
        std::optional<save::model::TutorialTrackTiles> tutorial_tiles;
        if (auto guide = desktop.root().find_as<ui::screens::tutorial::TutorialGuide>(kGuideName))
        {
            // What the player built: objects, and each ride's track pieces.
            usize built = scene->objects.size();
            for (const save::model::Ride& r : scene->rides.rides)
                built += r.track ? r.track->pieces.size() : 0;
            guide->lead(&desktop, built);
            // The usual view: the normal mode, looking half way down.
            if (guide->take_normal_camera())
            {
                scene->tutorial_camera = true;
                scene->camera.pitch = glm::quarter_pi<f32>();
            }
            if (guide->step() < guide->steps())
                tutorial_tiles = guide->script().steps[guide->step()].track_tiles;
        }
        else
            desktop.limit.reset();
        // The tiles a step asks the first piece of track on glow while it shows.
        if (tutorial_tiles != scene->tutorial_tiles_drawn)
        {
            constexpr glm::vec4 kEdgeColour { 1.0f, 0.95f, 0.55f, 0.95f };
            constexpr glm::vec4 kFillColour { 1.0f, 0.95f, 0.6f, 0.55f };
            constexpr f32 kLift = 0.05f; // World units over the ground, so the ground does not hide it
            rct3::park::TerrainMesh mesh;
            if (const auto& t = tutorial_tiles)
            {
                rct3::park::tile_marks(&mesh, &scene->grid, t->x0, t->y0, t->x1, t->y1, rct3::park::TilePart::Whole, kEdgeColour);
                for (i32 row = t->y0; row <= t->y1; ++row)
                    for (i32 col = t->x0; col <= t->x1; ++col)
                    {
                        if (!scene->grid.contains(col, row))
                            continue;
                        const auto first = static_cast<u32>(mesh.vertices.size());
                        for (const glm::vec2 corner : { glm::vec2 { 0, 0 }, glm::vec2 { 1, 0 }, glm::vec2 { 1, 1 }, glm::vec2 { 0, 1 } })
                        {
                            const f32 x = scene->grid.origin_x + (static_cast<f32>(col) + corner.x) * scene->grid.tile_size_x;
                            const f32 z = scene->grid.origin_z + (static_cast<f32>(row) + corner.y) * scene->grid.tile_size_z;
                            mesh.vertices.push_back({ .position = { x, scene->grid.height_at(x, z).value_or(0.0f) + kLift, z }, .colour = kFillColour, .normal = { 0, 1, 0 } });
                        }
                        // Both faces, so it shows from any side.
                        for (const u32 i : { 0u, 1u, 2u, 0u, 2u, 3u, 0u, 2u, 1u, 0u, 3u, 2u })
                            mesh.indices.push_back(first + i);
                    }
            }
            set_view_lines(device, &scene->tutorial_tiles, &mesh);
            scene->tutorial_tiles_drawn = tutorial_tiles;
        }
        return { .pointer = pointer, .over_interface = over_interface };
    }

    void ride_along_input(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, const ParkInput* input, f32 scale, bool over_interface, units::Seconds elapsed)
    {
        ui::Desktop& desktop = *scene->desktop;
        if (auto panel = scene->riding_along() ? desktop.root().find_as<ui::screens::park_view::RideCameraPanel>(kRideCameraName) : std::nullopt)
        {
            const glm::vec2 moved(input->pointer.position.x - scene->last_pointer.x, input->pointer.position.y - scene->last_pointer.y);
            panel->pointer_moved(glm::length(moved) / scale);
            // Dragging over the view looks round from the seat, the way the pointer goes; a drag begun on the panel
            // does not. In the DartCam the pointer aims the sights instead, the farther from the middle of the view
            // the farther off the animal, and holding the right button narrows them.
            const bool dartcam = scene->riding_animal && scene->animal_eye == AnimalEye::DartCam;
            const glm::vec2 screen(desktop.root().rect().width() * scale, desktop.root().rect().height() * scale);
            const f32 pitch = options->flag(config::game::GameOption::InvertRideCameraY) ? -1.0f : 1.0f;
            if (!input->pointer.down)
                scene->ride_dragging = false;
            else if (!over_interface && !scene->ride_dragging)
            {
                scene->ride_dragging = true;
                // A click over the DartCam's view fires a dart where its sights are.
                if (dartcam && scene->seat)
                {
                    scene->darts.push_back({ .at = glm::vec3((*scene->seat)[3]), .velocity = glm::normalize(glm::vec3((*scene->seat)[2])) * kDartSpeed.value, .left = kDartLife });
                    ++scene->darts_fired;
                }
            }
            else if (scene->ride_dragging && !dartcam)
                scene->ride_turn = rct3::park::look_round_limited(scene->ride_turn + glm::vec2(-moved.x / screen.x, -pitch * moved.y / screen.y) * rct3::park::kRideLookPerScreen);
            if (dartcam && screen.x > 0 && screen.y > 0)
            {
                const glm::vec2 off = (glm::vec2(input->pointer.position.x, input->pointer.position.y) - screen / 2.0f) / (screen / 2.0f);
                scene->ride_turn = glm::clamp(glm::vec2(-off.x, -pitch * off.y), -1.0f, 1.0f) * kDartCamAim.value;
                scene->dartcam_zoom = std::clamp(scene->dartcam_zoom + (input->right ? 1.0f : -1.0f) * elapsed.value / kDartCamZooming.value, 0.0f, 1.0f);
            }
            if (!over_interface)
                scene->ride_pull = std::clamp(scene->ride_pull - input->pointer.wheel.y * kRidePullPerNotch, 0.0f, kRidePullMost);
            scene->last_pointer = input->pointer.position;
            // The DartCam's animal once in a crate or home again: on to the next loose one, else back.
            if (const std::vector<entt::entity> loose = dartcam ? loose_animals(scene) : std::vector<entt::entity> { }; dartcam && !std::ranges::contains(loose, *scene->riding_animal) && !loose.empty() && std::ranges::contains(scene->drawn_animals.placed_animals, loose.front()))
                ride_animal(scene, assets, loose.front(), AnimalEye::DartCam);
            else if ((dartcam && !std::ranges::contains(loose, *scene->riding_animal)) || (scene->riding_person && *scene->riding_person >= scene->shown_people.size()) || (scene->riding_animal && !std::ranges::contains(scene->drawn_animals.placed_animals, *scene->riding_animal)))
                stop_riding(scene);
            if (const auto action = panel->take_action())
                ride_action(scene, assets, *action);
        }
    }

    void fly_darts(ParkScene* scene, units::Seconds elapsed)
    {
        // Darts fly on, falling a little, till they strike the ground or a loose animal, which falls asleep; one
        // that strikes nothing is gone after a while. Only loose animals take a dart; others it passes by.
        if (!scene->darts.empty())
        {
            const std::vector<entt::entity> loose = loose_animals(scene);
            const DrawnAnimals& drawn = scene->drawn_animals;
            std::erase_if(scene->darts, [&](Dart& dart) {
                const glm::vec3 from = dart.at;
                dart.velocity.y -= kDartFall * elapsed.value;
                dart.at += dart.velocity * elapsed.value;
                const f32 length = glm::distance(from, dart.at);
                const rct3::park::Ray ray { from, length > 0 ? (dart.at - from) / length : glm::vec3(0, -1, 0) };
                f32 nearest = scene->grid.height_at(dart.at.x, dart.at.z).value_or(-rct3::park::kFar) >= dart.at.y ? length : length + 1;
                std::optional<entt::entity> struck;
                for (usize i = 0; i < drawn.placed.size() && i < drawn.placed_animals.size(); ++i)
                {
                    if (!std::ranges::contains(loose, drawn.placed_animals[i]))
                        continue;
                    const glm::mat4 back = glm::inverse(drawn.placed[i].world);
                    const rct3::park::Ray local { glm::vec3(back * glm::vec4(ray.origin, 1.0f)), glm::vec3(back * glm::vec4(ray.direction, 0.0f)) };
                    if (const auto t = rct3::park::object::box_hit(local, drawn.placed[i].body->low, drawn.placed[i].body->high); t && *t <= nearest)
                    {
                        nearest = *t;
                        struck = drawn.placed_animals[i];
                    }
                }
                if (nearest > length)
                    return (dart.left -= elapsed).value <= 0;
                fire_park_particles(&scene->particles, "Dust", ray.origin + ray.direction * nearest, glm::vec3(0, 1, 0));
                if (struck)
                    simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::TranquiliseAnimal { .animal = *struck });
                return true;
            });
        }
    }

    void move_view(ParkScene* scene, const ParkInput* input, bool over, const config::game::GameOptions* options, units::Seconds elapsed)
    {
        // The racer goes on over the park, driven by the move keys and Space while the view rides along with it.
        if (scene->racer)
        {
            const bool driving = scene->riding_racer;
            const physics::RacerControls controls {
                .steer = driving ? (input->right_key ? 1.0f : 0.0f) - (input->left_key ? 1.0f : 0.0f) : 0,
                .throttle = driving ? (input->up_key ? 1.0f : 0.0f) - (input->down_key ? 1.0f : 0.0f) : 0,
                .righting = driving && input->righting_key,
            };
            const auto* wrecks_meet = scene->sim.registry.ctx().find<simulation::WreckSurroundings>();
            const physics::Surroundings land { .ground = [scene](glm::vec3 low, glm::vec3 high, std::vector<physics::Triangle>* out) { physics::ground_triangles(&scene->grid, low, high, out); } };
            profiling::section("Racer", [&] { physics::drive(&*scene->racer, controls, elapsed, wrecks_meet != nullptr ? &wrecks_meet->bodies : &land); });
        }
        if (!scene->riding_along())
            profiling::section("Camera", [&] { move_camera(scene, input, over, options, elapsed); });
        // A keyed flight takes the overhead view over from the player, going on while a ride is ridden.
        if (auto& flight = scene->camera_flight)
        {
            if (!scene->riding_along())
                scene->camera = rct3::park::posed(rct3::park::sample_path(flight->keys, flight->at));
            if (flight->at >= flight->keys.back().time)
                flight.reset();
            else if (!flight->paused)
                flight->at += elapsed;
        }
        scene->zooming = input->zoom_in_key == input->zoom_out_key ? 0 : (input->zoom_in_key ? 1 : -1);
    }

    void play_commands(ParkScene* scene, const ui::InterfaceAssets* assets, const ParkInput* input)
    {
        for (const ui::PlayCommand c : input->commands)
        {
            if (c == ui::PlayCommand::TogglePause)
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::TogglePause { });
            // The ride camera key leaves, or rides along on the ride whose window is open.
            else if (c == ui::PlayCommand::ToggleRideCamera && scene->riding_along())
                stop_riding(scene);
            else if (c == ui::PlayCommand::ToggleRideCamera && scene->shown && scene->shown->kind == rct3::park::AttractionRef::Kind::Ride)
                ride_cam(scene, assets, scene->shown->ride());
            // With no ride's window open, back to the racer, where there is one.
            else if (c == ui::PlayCommand::ToggleRideCamera && scene->racer)
                ride_racer(scene, assets, scene->racer_eye);
            else if (c == ui::PlayCommand::NextRideCamera)
                ride_action(scene, assets, ui::screens::park_view::RideCameraAction::NextCamera);
            else if (c == ui::PlayCommand::PreviousRideCamera)
                ride_action(scene, assets, ui::screens::park_view::RideCameraAction::PreviousCamera);
            else if (c == ui::PlayCommand::NextRide)
                ride_action(scene, assets, ui::screens::park_view::RideCameraAction::NextTrain);
            else if (c == ui::PlayCommand::PreviousRide)
                ride_action(scene, assets, ui::screens::park_view::RideCameraAction::PreviousTrain);
            else if (c == ui::PlayCommand::NextCoasterCamType)
                ride_action(scene, assets, ui::screens::park_view::RideCameraAction::ChangeType);
            else if (c == ui::PlayCommand::ResetCamera && !scene->riding_along())
                scene->camera = scene->opening_camera;
        }
    }

} // namespace rct3::scene::park::frame
