// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/park/scene.hpp"

#include "career/career_file.hpp"
#include "config/game/saves.hpp"
#include "core/hash.hpp"
#include "core/maybe.hpp"
#include "core/types.hpp"
#include "logging/log.hpp"
#include "ovl/overlay.hpp"
#include "park/animal_walk.hpp"
#include "park/chain_lifts.hpp"
#include "park/daylight.hpp"
#include "park/edge_walls.hpp"
#include "park/enclosures.hpp"
#include "park/item_category.hpp"
#include "park/object/models.hpp"
#include "park/object/pick.hpp"
#include "park/object/placement.hpp"
#include "park/person/motions.hpp"
#include "park/ride/placement.hpp"
#include "park/sky/look.hpp"
#include "park/tile_shaping.hpp"
#include "parkfile/park_file.hpp"
#include "parkfile/saved_park.hpp"
#include "profiling/profiler.hpp"
#include "save/model/park.hpp"
#include "save/model/people.hpp"
#include "save/model/rides.hpp"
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
#include "scene/park/map_view.hpp"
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
#include "scene/track/laying.hpp"
#include "scene/track/trains.hpp"
#include "scene/zoo_animals.hpp"
#include "simulation/animals.hpp"
#include "simulation/awards.hpp"
#include "simulation/boat.hpp"
#include "simulation/challenges.hpp"
#include "simulation/components.hpp"
#include "simulation/enjoyment.hpp"
#include "simulation/fence_wear.hpp"
#include "simulation/fireworks.hpp"
#include "simulation/galleries.hpp"
#include "simulation/guests.hpp"
#include "simulation/holding.hpp"
#include "simulation/import_park.hpp"
#include "simulation/opinion.hpp"
#include "simulation/park/campaigns.hpp"
#include "simulation/parties.hpp"
#include "simulation/rides.hpp"
#include "simulation/staff/care.hpp"
#include "simulation/staff/patrol.hpp"
#include "simulation/stalls.hpp"
#include "simulation/swimming.hpp"
#include "simulation/systems.hpp"
#include "simulation/toys.hpp"
#include "simulation/tuning.hpp"
#include "simulation/vip.hpp"
#include "simulation/weather_cycle.hpp"
#include "strings/ascii.hpp"
#include "strings/unicode.hpp"
#include "ui/animal_names.hpp"
#include "ui/extra_skins.hpp"
#include "ui/game_style.hpp"
#include "ui/language.hpp"
#include "ui/screens/build/delete_area.hpp"
#include "ui/screens/build/pools.hpp"
#include "ui/screens/info/attraction.hpp"
#include "ui/screens/park_view/messages.hpp"
#include "ui/screens/park_view/ride_camera.hpp"
#include "ui/screens/park_view/tool_menus.hpp"
#include "ui/screens/park_view/tool_row.hpp"
#include "ui/screens/tutorial/guide.hpp"
#include "ui/string_format.hpp"
#include "ui/thought_text.hpp"
#include "ui/widgets/edit_box.hpp"
#include "ui/widgets/label.hpp"
#include "ui/widgets/question_box.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <future>
#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace rct3::scene::park
{

    namespace
    {

        namespace skins = ui::game_skins;

        constexpr f32 kFocusZoomOut = 2;  ///< A message's camera looks from this many times the round view's distance (ours)
        constexpr f32 kFocusClosest = 20; ///< But no closer, so a small stall shows with what is round it (ours)
        constexpr i32 kFahrenheit = 1;    ///< The temperature units option's choice for Fahrenheit
        constexpr std::string_view kOk = "SMB_Label_OK";
        constexpr std::string_view kYes = "SMB_Label_Yes";
        constexpr std::string_view kNo = "SMB_Label_No";
        constexpr std::string_view kPrizeName = "prize_won"; ///< The box telling a prize won, one at a time
        constexpr std::string_view kChallengeName = "challenge_offered";

    } // namespace

    namespace
    {
    } // namespace

    save::model::AttractionCommon* attraction_common(ParkScene& scene, rct3::park::AttractionRef ref)
    {
        if (ref.kind == rct3::park::AttractionRef::Kind::Stall)
            return ref.index < scene.rides.stalls.size() ? &scene.rides.stalls[ref.index].base : nullptr;
        return ref.index < scene.rides.rides.size() ? &scene.rides.rides[ref.index].base : nullptr;
    }

    bool clickable_prop(const ParkScene& scene, const save::model::PlacedObject& o)
    {
        if (scene.attractions.contains(o.id) || o.fixture)
            return false;
        const auto model = scene.models.find(rct3::park::object::model_ref(o));
        return model != scene.models.end() && rct3::park::is_prop(model->second.category) && rct3::park::object::on_owned_land(o, model->second.squares, scene.grid);
    }

    bool typing(const ParkScene& scene)
    {
        // A label has the focus only while its text is selected for copying, and Control+C is a game key too.
        const ui::Widget* focus = scene.desktop ? core::as_pointer(scene.desktop->keyboard_focus()) : nullptr;
        return dynamic_cast<const ui::widgets::EditBox*>(focus) != nullptr || dynamic_cast<const ui::widgets::Label*>(focus) != nullptr;
    }

    bool ripple_at(ParkScene& scene, ui::Point at, ui::Point size)
    {
        if (size.x <= 0 || size.y <= 0)
            return false;
        const glm::vec2 ndc { 2 * at.x / size.x - 1, 1 - 2 * at.y / size.y };
        return ripple_park_water(scene.water, rct3::park::view_ray(scene.camera, size.x / size.y, ndc), scene.grid);
    }

    simulation::actions::World action_world(ParkScene& scene)
    {
        static const std::vector<rct3::park::BuildItem> kNothingListed;
        static const std::vector<std::string> kNoTricks;
        const bool listed = items_loaded(&scene.build);
        return { .sim = scene.sim,
                 .park = scene.park,
                 .model = scene.park_model,
                 .rides = scene.rides,
                 .research = scene.research,
                 .research_items = scene.research_items,
                 .ledger_month = scene.ledger_month,
                 .day_clock = scene.day_clock,
                 .carried = scene.carried,
                 .unjoined_stalls = scene.placing.unjoined_stalls,
                 .track_rules = scene.track_rules,
                 .courses = scene.courses,
                 .pools = scene.pools,
                 .building = scene.building.ride,
                 .readying = scene.readying,
                 .shows = scene.shows,
                 .people = scene.people,
                 .staff_walkers = scene.staff_walkers,
                 .wardrobe = scene.wardrobe,
                 .costumes_given = scene.costumes_given,
                 .simulating = scene.simulate,
                 .objects = scene.objects,
                 .changed = scene.actions.changed,
                 .grid = scene.grid,
                 .enclosures = scene.enclosures,
                 .train_kinds = scene.train_kinds,
                 .car_fits = scene.car_fits,
                 .models = scene.models,
                 .placed = scene.placed,
                 .bins = scene.bins,
                 .signs = scene.signs,
                 .sandbox = scene.game.sandbox,
                 .paths = scene.footpaths.paths,
                 .water = scene.footpaths.water,
                 .waterfalls = scene.footpaths.waterfalls,
                 .stroke = scene.land.shaping,
                 .path_styles = scene.footpaths.styles,
                 .pool_extras = scene.scenery_pool_extras,
                 .build_items = listed ? scene.build.items.get() : kNothingListed,
                 .show_tricks = scene.placing.trick_names ? *scene.placing.trick_names : kNoTricks,
                 .track_catalogues = scene.building.catalogues,
                 .platform_names = scene.building.platform_names };
    }

    void update_park_scene(render::Device& device, ParkScene& scene, ui::InterfaceAssets& assets, const config::game::GameOptions& options, const ParkInput& given_input, const ui::KeyboardState& keyboard, units::Seconds elapsed)
    {
        const ParkInput limited_input = scene.desktop->limit ? frame::tutorial_input(&given_input) : ParkInput { };
        const ParkInput& input = scene.desktop->limit ? limited_input : given_input;
        const f32 scale = frame::lay_out_interface(&device, &scene, &assets);
        ui::Desktop& desktop = *scene.desktop;
        const ui::KeyboardState keys = frame::take_escape(&scene, &assets, &keyboard);
        const auto [pointer, over_interface] = frame::update_interface(&device, &scene, &assets, &options, &input, &keys, scale, elapsed);
        // Riding along, the park takes no clicks: the whole screen counts as interface.
        const bool over = over_interface || scene.riding_along();
        frame::ride_along_input(&scene, &assets, &options, &input, scale, over_interface, elapsed);
        frame::fly_darts(&scene, elapsed);
        frame::move_view(&scene, &input, over, &options, elapsed);
        auto info = desktop.root().find_as<ui::screens::info::InfoPanel>(kInfoName);
        frame::pick_hover(&scene, pointer, over, info, elapsed);
        if (info)
        {
            const profiling::Scope zone("InfoPanel");
            frame::follow_info_window(&scene, &assets, &options, &input, pointer, over, &*info);
            frame::use_park_tools(&device, &scene, &assets, &input, pointer, over, elapsed);
            frame::click_park(&device, &scene, &assets, &options, &input, pointer, over, &*info);
            frame::info_window_actions(&device, &scene, &assets, &options, &*info, elapsed);
            frame::info_window_picks(&scene, &assets, &options, &*info);
        }
        frame::open_requested(&scene, &assets, &options, info);
        frame::update_track_tool(&device, &scene, &assets, &options, &input, pointer, over, elapsed);
        const glm::vec3 viewer = frame::refresh_view_and_objects(&device, &scene, &assets, elapsed);
        frame::advance_park_effects(&device, &scene, &options, viewer, elapsed);
        frame::place_people_and_animals(&device, &scene, viewer, elapsed);
        auto bar = desktop.root().find_as<ui::screens::park_view::ParkBar>(kBarName);
        if (bar)
        {
            if (const auto asked = bar->take_speed())
                simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetSpeed { .speed = *asked });
            if (const auto mode = bar->take_day_mode())
                simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetDayMode { .mode = *mode });
            if (bar->objective_button().take_click())
                open_management_window(desktop, ui::screens::management::ManagementTopic::Objectives, 0, frame::management_facts(&scene), *assets.strings, assets.palette, info_units(assets, options));
            if (bar->take_finances())
                open_management_window(desktop, ui::screens::management::ManagementTopic::Finances, 0, frame::management_facts(&scene), *assets.strings, assets.palette, info_units(assets, options));
            if (bar->rating_button().take_click())
                open_management_window(desktop, ui::screens::management::ManagementTopic::ParkOperations, ui::screens::management::kRatingTab, frame::management_facts(&scene), *assets.strings, assets.palette, info_units(assets, options));
            if (const std::vector<entt::entity> loose = loose_animals(scene); bar->escaped_button().take_click() && !loose.empty())
                ride_animal(scene, assets, loose.front(), AnimalEye::DartCam);
        }
        frame::play_commands(&scene, &assets, &input);
        profiling::section("Simulation", [&] { frame::run_simulation(&device, &scene, &assets, &options, viewer, elapsed); });
        profiling::section("Daylight", [&] { frame::show_time_of_day(&scene, viewer); });

        const profiling::Scope zone("Bar");
        if (bar)
        {
            ui::screens::park_view::ParkBarUnits units;
            units.currency = ui::currency(*assets.strings, options.choice(config::game::GameOption::Currency));
            units.fahrenheit = options.choice(config::game::GameOption::TemperatureUnits) == kFahrenheit;
            // The game writes its times with am and pm in English only.
            units.twelve_hour = assets.fonts.language == ui::kDefaultLanguage;
            const auto& ledger = scene.park_model.finance.ledger;
            ui::screens::park_view::ParkBarValues values = ui::screens::park_view::park_bar_values(scene.park, scene.day_clock.time, *assets.strings, units, ledger.size() > 1 ? std::optional(-ledger[1].raw_sum()) : std::nullopt);
            // The player chooses how the day goes in a sandbox, whatever its money.
            if (scene.game.sandbox)
                values.day_mode = scene.day_clock.mode;
            values.animals_loose = !loose_animals(scene).empty();
            bar->show(values);
        }
        if (auto messages = desktop.root().find_as<ui::screens::park_view::MessageDrawer>(kMessagesName))
        {
            // shortcut: only rides and stalls can be gone to, not people or path items; add them when a message names one.
            // Saved parks keep messages without their subject's name, so it is filled in from the attraction.
            ui::screens::park_view::name_subjects(scene.park.messages, scene.rides.rides, scene.rides.stalls, *assets.strings);
            std::vector<ui::screens::park_view::DrawerMessage> shown = ui::screens::park_view::drawer_messages(scene.park.messages, *assets.strings, messages->style());
            // A message about an attraction shows the attraction's own icon, the one it has in the build lists, and
            // the camera when it has none.
            const auto items = loaded_items(&scene.build);
            for (usize i = 0; i < shown.size(); ++i)
            {
                // An invention shows the item's icon and leads to it in its build list.
                if (const auto& b = scene.park.messages.list[i].build_item; b && *b < items.size())
                {
                    if (!items[*b].icon.empty())
                        shown[i].icon = items[*b].icon;
                    shown[i].clickable = true;
                    continue;
                }
                // A display's shows the fireworks, while they last.
                if (scene.park.messages.list[i].text_key == kDisplayMessage)
                {
                    shown[i].icon = "Firework_Icon";
                    shown[i].clickable = !scene.fireworks.playing.empty();
                    continue;
                }
                const auto& subject = scene.park.messages.list[i].subject;
                const auto ref = subject ? frame::attraction_with(&scene, *subject) : std::nullopt;
                if (!ref)
                    continue;
                std::string overlay = ref->kind == rct3::park::AttractionRef::Kind::Stall ? scene.rides.stalls[ref->index].base.overlay_path : scene.rides.rides[ref->index].base.overlay_path;
                std::ranges::replace(overlay, '\\', '/');
                const auto item = std::ranges::find_if(items, [&](const rct3::park::BuildItem& it) { return !it.icon.empty() && strings::equals_ignoring_case(it.overlay, overlay); });
                if (item != items.end())
                    shown[i].icon = item->icon;
                shown[i].clickable = true;
            }
            messages->show(shown);
            scene.message_alert = scene.message_alert || messages->take_alert();
            const auto serial = messages->take_clicked();
            const auto message = serial ? std::ranges::find(scene.park.messages.list, *serial, &simulation::park::ParkMessage::serial) : scene.park.messages.list.end();
            // An award's icon opens the park's awards, as the game does.
            if (const auto show = message != scene.park.messages.list.end() && message->text_key == kDisplayMessage ? park_display_view(scene, scene.camera.yaw) : std::nullopt)
                scene.camera = *show;
            else if (message != scene.park.messages.list.end() && message->award)
                open_management_window(desktop, ui::screens::management::ManagementTopic::ParkOperations, ui::screens::management::kAwardsTab, frame::management_facts(&scene), *assets.strings, assets.palette, info_units(assets, options));
            // An invention's opens its build list with it marked, from the menu item that opens that list.
            else if (const auto tools = desktop.root().find_as<ui::screens::park_view::ToolRow>(kToolsName); message != scene.park.messages.list.end() && message->build_item && *message->build_item < items.size() && tools)
            {
                for (auto t = std::to_underlying(ui::screens::park_view::ToolItem::DeleteOne); t <= std::to_underlying(ui::screens::park_view::ToolItem::GuestPayments); ++t)
                {
                    const auto item = static_cast<ui::screens::park_view::ToolItem>(t);
                    if (ui::screens::build::build_list(item) == items[*message->build_item].list && open_build_list(scene.build, desktop.root(), item, tools->item(item), *tools, *assets.strings, assets.palette, ui::currency(*assets.strings, options.choice(config::game::GameOption::Currency)), message->build_item))
                        break;
                }
            }
            // One that points out a spot takes the view there.
            else if (message != scene.park.messages.list.end() && message->place)
            {
                scene.camera.target = *message->place;
                scene.camera.distance = std::min(scene.camera.distance, kFocusClosest * kFocusZoomOut);
                scene.camera = rct3::park::on_ground(scene.camera, scene.grid);
            }
            // An attraction's takes the view to it and opens the info panel on it.
            else if (const auto ref = message != scene.park.messages.list.end() && message->subject ? frame::attraction_with(&scene, *message->subject) : std::nullopt; ref && info)
            {
                // At the tab the message names; one the attraction lacks opens its view.
                open_info(scene, *info, *ref, assets, options, ui::screens::info::message_tab(message->panel.value_or(-1)));
                // The middle of the whole attraction, the same on every click, as in the game.
                const glm::vec3 at = scene.view_camera.target;
                // Close enough to make it out, never further out than the player was.
                scene.camera.target = { at.x, scene.camera.target.y, at.z };
                scene.camera.distance = std::min(scene.camera.distance, std::max(scene.view_camera.distance * kFocusZoomOut, kFocusClosest));
                scene.camera = rct3::park::on_ground(scene.camera, scene.grid);
                // It shows in the middle of what the drawer leaves of the screen, not behind the drawer: the view
                // slides on along the ground until it does, found by the secant method from no slide.
                const ui::Rect screen = desktop.root().rect();
                const f32 want = (messages->rect().y1 + screen.y1) / 2;
                const auto off = [&](f32 slide) {
                    const glm::vec4 clip = rct3::park::view_projection(rct3::park::panned(scene.camera, 0, slide), screen.width() / screen.height()) * glm::vec4(at, 1.0f);
                    return clip.w > 0 ? (1 - clip.y / clip.w) / 2 * screen.height() - want : 0.0f;
                };
                f32 before = 0;
                f32 slide = 1;
                for (i32 i = 0; i < 4 && screen.height() > 0; ++i)
                {
                    const f32 a = off(before);
                    const f32 b = off(slide);
                    if (std::abs(b - a) < 1e-3f)
                        break;
                    before = std::exchange(slide, slide - b * (slide - before) / (b - a));
                }
                scene.camera = rct3::park::on_ground(rct3::park::panned(scene.camera, 0, slide), scene.grid);
            }
        }
        if (auto tools = desktop.root().find_as<ui::screens::park_view::ToolRow>(kToolsName))
        {
            // A menu opening puts the tool out away, and an item list goes with the menu it came from. The view
            // menu's switches are for use while building, so it leaves the tool out.
            if (const auto menu = tools->open_menu(); menu != scene.menu_shown)
            {
                close_build_list(desktop.root());
                if (menu && *menu != ui::screens::park_view::ParkTool::View)
                {
                    frame::put_tools_away(&scene);
                    frame::hide_info(&scene);
                }
                scene.menu_shown = menu;
            }
            const std::optional<ui::screens::park_view::ParkTool> pressed = tools->take_pressed();
            if (pressed == ui::screens::park_view::ParkTool::Leave)
                ask_leave(scene, *assets.strings, assets.palette);
            else if (pressed == ui::screens::park_view::ParkTool::Map)
            {
                frame::put_tools_away(&scene);
                frame::hide_info(&scene);
                toggle_park_map(scene.map, desktop, *assets.strings, assets.palette);
            }
            else if (pressed == ui::screens::park_view::ParkTool::Paths)
            {
                tools->close_menu();
                track::close_track_building(scene); // One tool panel at the bottom left at a time
                stop_ride_placing(scene);
                stop_land_tools(scene);
                stop_deleting(scene);
                stop_structure_tools(scene);
                stop_pooling(scene);
                toggle_footpath_panel(device, scene, assets, options);
            }
            if (const auto item = tools->take_item())
            {
                if (*item == ui::screens::park_view::ToolItem::ShapeGround || *item == ui::screens::park_view::ToolItem::PaintGround || *item == ui::screens::park_view::ToolItem::Water || *item == ui::screens::park_view::ToolItem::Waterfalls)
                {
                    track::close_track_building(scene);
                    stop_ride_placing(scene);
                    close_footpath_panel(scene);
                    stop_deleting(scene);
                    stop_structure_tools(scene);
                    stop_pooling(scene);
                    using enum LandTools::Tool;
                    toggle_land_tool(scene, *item == ui::screens::park_view::ToolItem::ShapeGround ? Shape : (*item == ui::screens::park_view::ToolItem::PaintGround ? Paint : (*item == ui::screens::park_view::ToolItem::Water ? Water : Waterfall)), assets);
                }
                else if (*item == ui::screens::park_view::ToolItem::DeleteOne || *item == ui::screens::park_view::ToolItem::DeleteArea)
                {
                    track::close_track_building(scene);
                    stop_ride_placing(scene);
                    close_footpath_panel(scene);
                    stop_land_tools(scene);
                    stop_structure_tools(scene);
                    stop_pooling(scene);
                    const auto tool = *item == ui::screens::park_view::ToolItem::DeleteOne ? DeleteTools::Tool::One : DeleteTools::Tool::Area;
                    const bool out = scene.deleting.tool == tool;
                    stop_deleting(scene);
                    if (!out)
                        scene.deleting.tool = tool;
                    if (!out && tool == DeleteTools::Tool::Area)
                        desktop.root().add<ui::screens::build::DeleteAreaPanel>(std::string(kDeleteAreaName), skins::delete_area_panel_style(), *assets.strings);
                }
                else if (*item == ui::screens::park_view::ToolItem::StructureGrab || *item == ui::screens::park_view::ToolItem::StructureList)
                {
                    track::close_track_building(scene);
                    stop_ride_placing(scene);
                    close_footpath_panel(scene);
                    stop_land_tools(scene);
                    stop_deleting(scene);
                    stop_pooling(scene);
                    toggle_structure_tool(scene, *item == ui::screens::park_view::ToolItem::StructureGrab ? StructureTools::Tool::Grab : StructureTools::Tool::Place, assets);
                }
                else if (*item == ui::screens::park_view::ToolItem::Pools)
                {
                    // The pools button opens the pool panel, as in the game, not a list.
                    track::close_track_building(scene);
                    stop_ride_placing(scene);
                    close_footpath_panel(scene);
                    stop_land_tools(scene);
                    stop_deleting(scene);
                    stop_structure_tools(scene);
                    stop_enclosing(scene);
                    close_build_list(desktop.root());
                    toggle_pool_panel(device, scene, assets, ui::currency(*assets.strings, options.choice(config::game::GameOption::Currency)));
                }
                else if (*item == ui::screens::park_view::ToolItem::People)
                    scene.show_people = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::Scenery)
                {
                    scene.show_scenery = tools->switched_on(*item);
                    ++scene.still_changes;
                }
                else if (*item == ui::screens::park_view::ToolItem::SeeThroughGround)
                    scene.see_through_ground = !tools->switched_on(*item); // Switched on, the ground shows whole
                else if (*item == ui::screens::park_view::ToolItem::Grid)
                    scene.show_grid = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::Contours)
                    scene.show_contours = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::AnimalTiles)
                    scene.show_animal_tiles = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::PathHeights)
                    scene.show_path_heights = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::RideHeights)
                    scene.show_ride_heights = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::Money)
                    scene.show_money = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::GuestPayments)
                    scene.show_guest_payments = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::Supports)
                {
                    scene.show_supports = tools->switched_on(*item);
                    scene.levels = { };
                    scene.since_rebuild = kObjectRebuildInterval;
                }
                else if (*item == ui::screens::park_view::ToolItem::Options || *item == ui::screens::park_view::ToolItem::About || *item == ui::screens::park_view::ToolItem::Save || *item == ui::screens::park_view::ToolItem::Load)
                {
                    frame::put_tools_away(&scene);
                    frame::hide_info(&scene);
                    scene.window_requests.push_back(*item);
                }
                else if (const auto topic = ui::screens::management::management_topic(*item))
                    toggle_management_window(desktop, *topic, frame::management_facts(&scene), *assets.strings, assets.palette, info_units(assets, options));
                else
                    open_build_list(scene.build, desktop.root(), *item, tools->item(*item), *tools, *assets.strings, assets.palette, ui::currency(*assets.strings, options.choice(config::game::GameOption::Currency)));
            }
            // A ride's window names it after its kind, looked up by the kind's symbol; some kinds' files give their
            // name under another key, so once the items are read each such kind's name is kept under its symbol too.
            if (!scene.build.kinds_named && items_loaded(&scene.build))
            {
                scene.build.kinds_named = true;
                for (const rct3::park::BuildItem& item : scene.build.items.get())
                {
                    const std::string own = std::format("{}Name", item.symbol);
                    if (const auto name = assets.strings->get(item.name_text); !name.empty() && assets.strings->get_ignoring_case(own).empty())
                        assets.strings->add(own, std::u16string(name));
                }
                // A ride's window opened before then named it from the kind's name it could not yet find.
                if (info && info->visible)
                    show_info_page(scene, *info, assets, options);
            }
            // The saved designs are read once the folders are known: the player's own, in our folder and in the
            // game's, then the install's.
            // shortcut: read once a park; a design saved meanwhile shows in the next park.
            if (!scene.build.designs.valid() && assets.install && scene.saves.data)
            {
                std::vector<std::filesystem::path> folders { scene.saves.data->folder(config::UserFolder::Coasters) };
                if (const auto name = config::game::game_saves_folder(config::UserFolder::Coasters); scene.saves.game_saves && name)
                    folders.push_back(*scene.saves.game_saves / *name);
                folders.push_back(assets.install->find("Coaster Designs").value_or(std::filesystem::path { }));
                start_design_scan(scene.build, std::move(folders));
            }
            if (const auto picked = update_build_menus(scene.build, desktop.root(), scene.park.cash))
            {
                bool building = false;
                if (start_pooling(scene, *picked))
                {
                    stop_enclosing(scene);
                    stop_ride_placing(scene);
                    track::close_track_building(scene);
                    close_footpath_panel(scene);
                    stop_land_tools(scene);
                    stop_deleting(scene);
                    stop_structure_tools(scene);
                }
                else if (start_enclosing(scene, *picked))
                {
                    stop_pooling(scene);
                    stop_ride_placing(scene);
                    track::close_track_building(scene);
                    close_footpath_panel(scene);
                    stop_land_tools(scene);
                    stop_deleting(scene);
                    stop_structure_tools(scene);
                }
                else if (start_ride_placing(scene, *picked))
                {
                    stop_enclosing(scene);
                    stop_pooling(scene);
                    track::close_track_building(scene);
                    close_footpath_panel(scene);
                    stop_land_tools(scene);
                    stop_deleting(scene);
                    stop_structure_tools(scene);
                    building = picked->kind != rct3::park::BuildKind::Scenery;
                }
                else if (track::new_tracked_ride(scene, *picked, assets))
                {
                    stop_enclosing(scene);
                    stop_pooling(scene);
                    stop_ride_placing(scene);
                    close_footpath_panel(scene);
                    stop_land_tools(scene);
                    stop_deleting(scene);
                    stop_structure_tools(scene);
                    building = true;
                }
                // Building a ride puts the build menus away, as in the game; scenery keeps its list out for the
                // next piece.
                if (building)
                {
                    close_build_list(desktop.root());
                    if (auto tools = desktop.root().find_as<ui::screens::park_view::ToolRow>(kToolsName); tools && tools->open_menu() && (*tools->open_menu() == ui::screens::park_view::ParkTool::Rides || *tools->open_menu() == ui::screens::park_view::ParkTool::Shops || *tools->open_menu() == ui::screens::park_view::ParkTool::Scenery || *tools->open_menu() == ui::screens::park_view::ParkTool::Paths))
                        tools->close_menu();
                }
            }
        }
        // The window of a ride, a stall, a person or a piece of scenery shares its place with the tools' panels: the
        // one that opens puts the other away. The doors of a ride just placed go on being placed beside its window.
        if (info)
        {
            if (info->visible && frame::tool_panel_out(&scene))
            {
                if (scene.info_shown)
                    frame::hide_info(&scene);
                else
                    frame::put_tools_away(&scene, true);
            }
            scene.info_shown = info->visible;
        }
        frame::refresh_enclosures(&device, &scene, &assets);
        frame::update_overlays(&device, &scene, &assets, &options, elapsed);
        // What the staff window shows of each worker that the save does not hold: their clothes and patrol.
        scene.staff_looks.assign(scene.people.staff.size(), { });
        for (const ShownPerson& p : scene.shown_people)
        {
            if (!p.staff || p.saved >= scene.staff_looks.size())
                continue;
            ui::screens::management::StaffLook& look = scene.staff_looks[p.saved];
            look.colours = { p.pose.look.colours.at(ui::screens::info::kUpperPalette), p.pose.look.colours.at(ui::screens::info::kUpperPalette + 1) };
            if (const auto* patrol = scene.sim.registry.valid(p.guest) ? scene.sim.registry.try_get<simulation::staff::Patrol>(p.guest) : nullptr)
                look.patrol_tiles = patrol->tiles.size();
            look.painting_patrol = p.guest != entt::null && p.guest == shown_staff(scene) && scene.painting_patrol;
        }
        const ui::screens::management::ManagementFacts facts = frame::management_facts(&scene);
        const ManagementAsks asks = update_management_windows(desktop, facts, *assets.strings, info_units(assets, options));
        if (asks.activated_row && info)
            open_row(scene, *info, *asks.activated_row, assets, options);
        if (asks.export_ledger && scene.saves.data)
        {
            // A new file each time, beside those written before.
            auto folder = scene.saves.data->make_folder(config::UserFolder::Exports);
            std::filesystem::path path;
            for (i32 n = 1; folder && (path.empty() || std::filesystem::exists(path)); ++n)
                path = *folder / std::format("ledger_{}.csv", n);
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            out << ui::screens::management::ledger_csv(facts, *assets.strings);
            if (folder && out)
                simulation::park::post(scene.park.messages, { .text_key = "Rct3pp_Finance_Exported", .subject_name = path.string() });
            else
                logging::logger("ui").warning("ledger: writing {} failed", folder ? path.string() : folder.error());
        }
        // A worker hired is handed to the pointer once the park takes them on (show_changed_people).
        if (asks.staff.hire)
            simulation::actions::ask(scene.actions, scene.sim, simulation::actions::HireStaff { .kind = *asks.staff.hire });
        // The staff window names workers by their place in the park's staff; the scene by the person shown.
        const auto shown_worker = [&](usize staff) -> std::optional<usize> {
            const auto p = std::ranges::find_if(scene.shown_people, [&](const ShownPerson& p) { return p.staff && p.saved == staff; });
            return p != scene.shown_people.end() ? std::optional(static_cast<usize>(p - scene.shown_people.begin())) : std::nullopt;
        };
        // A worker's patrol button in the list opens their details, where painting their area is done.
        if (asks.staff.change && asks.staff.change->what.id == ui::screens::info::person_control(ui::screens::info::PersonControl::PatrolPaint))
            scene.person_tab = ui::screens::info::PersonTab::General;
        if (const auto who = asks.staff.open ? shown_worker(*asks.staff.open) : std::nullopt; who && info)
            open_person(scene, *info, *who, assets, options);
        if (const auto who = asks.staff.centre ? shown_worker(*asks.staff.centre) : std::nullopt)
        {
            const glm::vec3 at = scene.shown_people[*who].pose.world[3];
            scene.camera.target = { at.x, scene.camera.target.y, at.z };
            scene.camera = rct3::park::on_ground(scene.camera, scene.grid);
        }
        if (const auto paint = asks.staff.paint; paint && shown_worker(paint->staff))
            paint_person(scene, *shown_worker(paint->staff), paint->pot, paint->colour);
        if (const auto change = asks.staff.change; change && shown_worker(change->staff))
        {
            const usize who = *shown_worker(change->staff);
            if (change->what.id == ui::screens::info::person_control(ui::screens::info::PersonControl::Sack))
                simulation::actions::ask(scene.actions, scene.sim, simulation::actions::FireStaff { .worker = scene.people.staff.at(change->staff).person.id });
            else
            {
                // The info panel's changes go to the worker it shows; this one is shown for the change alone,
                // unless the patrol button opened their panel for painting.
                const auto kept = std::exchange(scene.shown_person, who);
                const bool changed = change_person(scene, who, change->what);
                if (change->what.id != ui::screens::info::person_control(ui::screens::info::PersonControl::PatrolPaint))
                    scene.shown_person = kept;
                if (changed && info && scene.shown_person == who)
                    show_info_page(scene, *info, assets, options);
            }
        }
        // Each listed ride that may take the state takes it; the others stay as they are.
        for (const ui::screens::management::ManagementRow& r : asks.listed)
        {
            if (r.kind == ui::screens::management::ManagementRow::Kind::Ride && r.index < scene.rides.rides.size())
                simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetAttractionState { .attraction = scene.rides.rides[r.index].base.id, .state = *asks.state_all, .tell = false });
            else if (r.kind == ui::screens::management::ManagementRow::Kind::Stall && r.index < scene.rides.stalls.size())
                simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetAttractionState { .attraction = scene.rides.stalls[r.index].base.id, .state = *asks.state_all, .tell = false });
        }
        if (asks.park_open)
            simulation::actions::ask(scene.actions, scene.sim, simulation::actions::OpenPark { .open = *asks.park_open });
        // Each press goes to the next entrance, round to the first.
        if (asks.centre_entrance)
        {
            std::vector<usize> entrances;
            for (usize i = 0; i < scene.objects.size(); ++i)
                if (frame::park_entrance(&scene, scene.objects[i]))
                    entrances.push_back(i);
            if (!entrances.empty())
            {
                const save::model::PlacedObject& o = scene.objects[entrances[scene.entrance_centred++ % entrances.size()]];
                const glm::vec2 middle = rct3::park::object::footprint_middle(o, scene.models.at(rct3::park::object::model_key(o)).squares);
                scene.camera.target = { scene.grid.origin_x + middle.x * scene.grid.tile_size_x, scene.camera.target.y, scene.grid.origin_z + middle.y * scene.grid.tile_size_z };
                scene.camera = rct3::park::on_ground(scene.camera, scene.grid);
            }
        }
        if (asks.buy_land || asks.buy_rights)
            buy_land_tool(scene, asks.buy_rights ? rct3::park::LandBuy::Rights : rct3::park::LandBuy::Land, assets);
        if (asks.borrow)
            simulation::actions::ask(scene.actions, scene.sim, simulation::actions::LoanStep { .move = *asks.borrow ? simulation::park::LoanMove::Borrow : simulation::park::LoanMove::Repay });
        if (asks.loan)
            simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetLoan { .to = *asks.loan });
        if (asks.research_budget)
            simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetResearchBudget { .per_month = *asks.research_budget });
        if (asks.campaign_kind)
            scene.campaign.kind = *asks.campaign_kind;
        if (asks.start_campaign)
            simulation::actions::ask(scene.actions, scene.sim, simulation::actions::StartCampaign { .order = *asks.start_campaign });
        if (asks.research_focus)
            simulation::actions::ask(scene.actions, scene.sim, simulation::actions::FocusResearch { .item = *asks.research_focus });
        if (const auto& p = asks.research_priority)
            simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetResearchPriority { .area = p->first, .weight = p->second });
        // Every broken path item back new at once, at the full price of each: the dear way, a handyman's the free one.
        if (asks.replace_broken && facts.broken_items > 0)
            simulation::actions::ask(scene.actions, scene.sim, simulation::actions::ReplaceBrokenItems { });
        profiling::section("Footpaths", [&] { update_footpaths(device, scene, assets, options); });
        profiling::section("Supports", [&] { refresh_supports(scene, assets); });
        follow_footpaths(scene, elapsed);
        if (auto guide = desktop.root().find_as<ui::screens::tutorial::TutorialGuide>(kGuideName); guide && guide->take_quit())
            ask_leave(scene, *assets.strings, assets.palette);
        if (auto question = desktop.root().find_as<ui::widgets::QuestionBox>(kQuestionName))
        {
            if (const auto answer = question->take_answer())
                scene.leave = scene.leave || *answer == 0;
        }
        if (auto question = desktop.root().find_as<ui::widgets::QuestionBox>(kSellPoolName))
        {
            if (const auto answer = question->take_answer(); answer && *answer == 0)
                if (const auto room = std::exchange(scene.pool_complex_asked, std::nullopt); room && *room < scene.pools.rooms.size())
                {
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SellPoolComplex { .room = { scene.pools.rooms[*room].col, scene.pools.rooms[*room].row } });
                    if (auto info = desktop.root().find_as<ui::screens::info::InfoPanel>(kInfoName); info && scene.shown_prop)
                    {
                        scene.shown_prop.reset();
                        info->hide();
                    }
                }
        }
        if (auto question = desktop.root().find_as<ui::widgets::QuestionBox>(kSellAnimalName))
        {
            if (const auto answer = question->take_answer(); answer && *answer == 0)
                if (const auto animal = std::exchange(scene.animal_sale_asked, std::nullopt))
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SellAnimal { .animal = *animal });
        }
        if (auto question = desktop.root().find_as<ui::widgets::QuestionBox>(kLakeName))
        {
            if (const auto answer = question->take_answer(); answer && *answer == 0)
                if (const auto tile = std::exchange(scene.land.lake_asked, std::nullopt))
                    remove_lake(scene, *tile);
        }
        if (auto question = desktop.root().find_as<ui::widgets::QuestionBox>(kFloodName))
        {
            if (const auto answer = question->take_answer(); answer && *answer == 0)
                remove_falls(scene, std::exchange(scene.land.falls_asked, { }));
        }
        if (auto question = desktop.root().find_as<ui::widgets::QuestionBox>(kReleaseName))
        {
            if (const auto answer = question->take_answer(); answer && *answer == 0)
                if (const auto animal = std::exchange(scene.release_asked, std::nullopt))
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::ReleaseAnimal { .animal = *animal });
        }
        if (auto question = desktop.root().find_as<ui::widgets::QuestionBox>(kDemolishName))
        {
            if (const auto answer = question->take_answer(); answer && *answer == 0)
                for (const rct3::park::AttractionRef ref : std::exchange(scene.demolish_asked, { }))
                    demolish(scene, assets, ref);
        }
        // Prizes won are told in a box each, as the player closes the one before.
        if (auto box = desktop.root().find_as<ui::widgets::QuestionBox>(kPrizeName))
            (void)box->take_answer();
        else if (!scene.left_out.empty())
        {
            std::u16string groups;
            for (const std::string_view key : std::exchange(scene.left_out, { }))
                groups += u"\n- " + std::u16string(assets.strings->get(key));
            const std::array<ui::FormatArg, 1> args { { { u"groups", groups } } };
            const ui::widgets::QuestionBoxStyle style = skins::question_box_style(assets.palette);
            desktop.root().add<ui::widgets::QuestionBox>(std::string(kPrizeName), style, ui::format_string(assets.strings->get("Rct3pp_LeftOut"), args), std::vector<ui::widgets::QuestionAnswer> { { std::u16string(assets.strings->get(kOk)), style.confirm_icon } });
        }
        else if (!scene.prizes.empty())
        {
            const ui::widgets::QuestionBoxStyle style = skins::question_box_style(assets.palette);
            desktop.root().add<ui::widgets::QuestionBox>(std::string(kPrizeName), style, std::u16string(assets.strings->get(scene.prizes.front())), std::vector<ui::widgets::QuestionAnswer> { { std::u16string(assets.strings->get(kOk)), style.confirm_icon } });
            scene.prizes.erase(scene.prizes.begin());
        }
        else if (!scene.challenge_notes.empty())
        {
            const ui::widgets::QuestionBoxStyle style = skins::question_box_style(assets.palette);
            desktop.root().add<ui::widgets::QuestionBox>(std::string(kPrizeName), style, std::move(scene.challenge_notes.front()), std::vector<ui::widgets::QuestionAnswer> { { std::u16string(assets.strings->get(kOk)), style.confirm_icon } });
            scene.challenge_notes.erase(scene.challenge_notes.begin());
        }
        // A challenge offered asks in a box of its own: take it on, put it off (only once) or turn it down. Closing
        // the box gives the last answer.
        save::model::ObjectiveSet& goals = scene.park_model.objectives;
        const std::optional<usize> offered = simulation::challenge_offered(goals);
        std::vector<simulation::ChallengeAnswer> answers { simulation::ChallengeAnswer::Accept };
        if (offered && simulation::may_postpone(goals.challenges[*offered]))
            answers.push_back(simulation::ChallengeAnswer::Postpone);
        answers.push_back(simulation::ChallengeAnswer::Decline);
        if (auto box = desktop.root().find_as<ui::widgets::QuestionBox>(kChallengeName))
        {
            if (const auto answer = box->take_answer(); answer && offered && *answer < answers.size())
            {
                simulation::answer_challenge(goals, *offered, answers[*answer]);
                // Taken on, some challenges give a hint.
                if (const std::u16string_view hint = assets.strings->get_ignoring_case(goals.challenges[*offered].acceptance_key); answers[*answer] == simulation::ChallengeAnswer::Accept && !hint.empty())
                    scene.challenge_notes.emplace_back(hint);
            }
        }
        else if (offered && !desktop.root().find_as<ui::widgets::QuestionBox>(kPrizeName))
        {
            const ui::widgets::QuestionBoxStyle style = skins::question_box_style(assets.palette);
            std::u16string asked = std::u16string(assets.strings->get("ChallengeWindow_NewChallenge")) + u"\n\n" + ui::screens::management::challenge_text(goals, *offered, *assets.strings, info_units(assets, options)) + u"\n\n" + std::u16string(assets.strings->get("ChallengeWindow_DoYouAccept"));
            if (!simulation::may_postpone(goals.challenges[*offered]))
                asked += u"\n" + std::u16string(assets.strings->get("ChallengeWindow_PostponeOnce"));
            std::vector<ui::widgets::QuestionAnswer> named;
            for (const simulation::ChallengeAnswer a : answers)
                named.push_back(a == simulation::ChallengeAnswer::Accept ? ui::widgets::QuestionAnswer { std::u16string(assets.strings->get(kYes)), style.confirm_icon } : a == simulation::ChallengeAnswer::Postpone ? ui::widgets::QuestionAnswer { std::u16string(assets.strings->get("ChallengeWindow_Postpone")), { } } : ui::widgets::QuestionAnswer { std::u16string(assets.strings->get(kNo)), style.cancel_icon });
            desktop.root().add<ui::widgets::QuestionBox>(std::string(kChallengeName), style, std::move(asked), named);
        }
    }

    bool take_park_leave(ParkScene& scene)
    {
        return std::exchange(scene.leave, false);
    }

    bool take_park_alert(ParkScene& scene)
    {
        return std::exchange(scene.message_alert, false);
    }

    rct3::park::object::LevelScales level_scales(const config::game::GameOptions& options)
    {
        static_assert(config::game::kDetailPairs.size() == rct3::park::kDetailKinds); // In the same order
        rct3::park::object::LevelScales scales;
        for (usize i = 0; i < scales.size(); ++i)
            scales[i] = { .detail = options.get(config::game::kDetailPairs[i].detail), .distance = options.get(config::game::kDetailPairs[i].distance) };
        return scales;
    }

    render::Color park_background(const ParkScene& scene)
    {
        return scene.horizon;
    }

    ui::CursorKind park_scene_cursor(const ParkScene& scene)
    {
        ui::ParkPointer pointer;
        pointer.interface = scene.desktop->cursor();
        pointer.turning = scene.turning;
        pointer.panning = scene.dragging;
        pointer.zooming = scene.zooming;
        pointer.over_pickable = scene.hover_pickable;
        // While the path panel shows its controls, a click on the ground starts a path there.
        if (auto paths = scene.desktop->root().find_as<const ui::screens::build::FootpathPanel>(kFootpathPanelName); paths && paths->showing() && paths->page() == ui::screens::build::FootpathPage::Controls)
            pointer.tool = ui::PointerTool::Path;
        return ui::park_cursor(pointer);
    }

    std::vector<std::byte> save_park(const ParkScene& scene)
    {
        parkfile::SavedPark saved;
        saved.base = scene.base;
        saved.rides = scene.rides;
        // What was pulled down only keeps its place while the park is shown.
        std::erase_if(saved.rides.rides, [](const save::model::Ride& r) { return r.base.demolished; });
        std::erase_if(saved.rides.stalls, [](const save::model::Stall& s) { return s.base.demolished; });
        // What each attraction has taken goes into its totals, which the simulation counts afresh from when loaded.
        for (const auto [e, a] : scene.sim.registry.view<simulation::Attraction>().each())
        {
            const auto fold = [&](save::model::AttractionCommon& c) {
                if (a.saved != 0 && c.id == a.saved)
                {
                    c.total_profit += a.income;
                    c.total_guests += a.customers;
                }
            };
            std::ranges::for_each(saved.rides.rides, [&](save::model::Ride& r) { fold(r.base); });
            std::ranges::for_each(saved.rides.stalls, [&](save::model::Stall& s) { fold(s.base); });
        }
        saved.objects = parkfile::kept_objects(scene.objects, scene.own_objects, scene.placed, scene.footpaths.paths, saved.rides);
        if (auto summary = save::read_summary(scene.base))
            saved.summary = std::move(*summary);
        // shortcut: the picture stays the original park's and the day is the week's first; draw the park and
        // count days when the calendar does.
        saved.summary.year = static_cast<i32>(scene.park.date.year) + 1;
        saved.summary.month = scene.park.date.month;
        saved.summary.day = scene.park.date.week * 7 + 1;
        saved.summary.minutes = static_cast<i32>(scene.day_clock.time * 24 * 60);
        saved.summary.guests = scene.park.guests;
        saved.grid = scene.grid;
        saved.paths = scene.footpaths.paths;
        saved.bins = scene.bins;
        saved.signs = scene.signs;
        const simulation::park::ParkState& park = scene.park;
        saved.progress = { .cash = park.cash,
                           .loan = park.loan,
                           .rating = park.rating,
                           .rating_parts = park.rating_parts,
                           .time = park.time,
                           .zero_time = park.zero_time,
                           .date = park.date,
                           .weather = park.weather,
                           .forecast = park.forecast,
                           .temperature = park.temperature,
                           .day_time = scene.day_clock.time,
                           .climate = park.climate,
                           .weather_hold = park.weather_hold,
                           .wind = park.wind,
                           .wind_change = park.wind_change,
                           .ledger = scene.park_model.finance.ledger,
                           .max_loan = scene.park_model.finance.max_loan,
                           .interest_rate_percent = scene.park_model.finance.interest_rate_percent,
                           .ledger_month = scene.ledger_month };
        {
            parkfile::SavedProgress& p = saved.progress;
            const save::model::Finance& m = scene.park_model.finance;
            p.cash_less_loan = m.cash_less_loan;
            p.company_value = m.company_value;
            p.expenditure = m.expenditure;
            p.income = m.income;
            p.park_value = m.park_value;
            p.share_price = m.share_price;
            p.weekly_profit = m.weekly_profit;
            const save::model::Park& g = scene.park_model.park;
            p.park_rating = g.park_rating;
            p.guests_in_park = g.guests_in_park;
            p.adults_in_park = g.adults_in_park;
            p.teenagers_in_park = g.teenagers_in_park;
            p.children_in_park = g.children_in_park;
            p.guest_intake = g.guest_intake;
            p.publicity_level = g.publicity_level;
            const auto [intake, income] = frame::week_totals(&scene);
            p.week_intake = intake - scene.week_began.intake;
            p.week_income = income - scene.week_began.income;
            p.week_cash = scene.week_began.cash;
        }
        saved.camera = scene.camera;
        std::unordered_map<entt::entity, i32> looks;
        for (const ShownPerson& p : scene.shown_people)
        {
            if (p.guest != entt::null)
                looks.emplace(p.guest, static_cast<i32>(p.saved));
        }
        saved.people = parkfile::keep_people(scene.sim, scene.people, looks);
        saved.simulation = parkfile::keep_simulation(scene.sim, { scene.sim_time });
        saved.simulation->wages_seen = scene.wages_seen;
        saved.simulation->supplies_seen = scene.supplies_seen;
        saved.simulation->receipts_seen = scene.receipts_seen;
        saved.simulation->vandalism_seen = scene.vandalism_seen;
        saved.simulation->vandalism_warnings_seen = scene.vandalism_warnings_seen;
        saved.simulation->awards_month = scene.awards_month;
        saved.simulation->goals_day = scene.goals_day;
        saved.simulation->research_time = scene.research_time;
        saved.simulation->themes_judged = scene.themes_judged;
        saved.simulation->wind_wait = scene.park.wind_wait;
        saved.simulation->sites_due = scene.sites_due;
        saved.world = parkfile::write_park_file(scene.sim);
        saved.queues = parkfile::keep_queues(scene.sim);
        saved.runs = parkfile::keep_runs(scene.sim);
        saved.campaigns = scene.park_model.campaigns;
        saved.displays = park_display_states(scene.fireworks);
        saved.litter = parkfile::keep_litter(scene.sim);
        saved.no_queue_signs.assign(scene.led_signs.hidden.begin(), scene.led_signs.hidden.end());
        saved.shows = scene.shows;
        if (saved.shows)
            std::erase_if(*saved.shows, [&](const save::model::RideShow& show) { return !std::ranges::contains(saved.rides.rides, show.ride, [](const save::model::Ride& r) { return r.base.id; }); });
        saved.waterfalls = scene.footpaths.waterfalls;
        saved.day_mode = scene.day_clock.mode;
        saved.animals = parkfile::keep_animals(scene.sim, scene.enclosures);
        saved.pools = scene.pools; // Even none, so the game's pools stay sold
        // Each room keeps how it has run, and its complex's dirt in the game's parks' measure.
        for (const auto [e, door] : scene.sim.registry.view<const simulation::PoolDoor>().each())
            for (rct3::park::pools::PoolRoom& room : saved.pools->rooms)
                if (room.col == door.col && room.row == door.row)
                {
                    const auto& r = scene.sim.registry;
                    if (const auto* attraction = r.try_get<const simulation::Attraction>(e))
                    {
                        room.saved.guests = attraction->customers;
                        room.saved.takings = attraction->income;
                    }
                    if (const auto* upkeep = r.try_get<const simulation::Upkeep>(e))
                    {
                        room.saved.broken = upkeep->broken;
                        room.saved.since_inspection = upkeep->since_inspection;
                        const auto row = std::ranges::find(simulation::kInspectionSeconds, upkeep->inspect_every);
                        room.saved.inspect_every = static_cast<i32>(row != simulation::kInspectionSeconds.end() ? row - simulation::kInspectionSeconds.begin() : simulation::kRoomInspection);
                    }
                    if (const auto* tank = r.try_get<const simulation::PoolTank>(e))
                        room.saved.fluid_left = tank->left;
                    if (const auto* pool = r.valid(door.pool) ? r.try_get<const simulation::SwimPool>(door.pool) : nullptr)
                        room.dirt = pool->dirt.value * static_cast<f32>(pool->water.size()) * simulation::kTuning.pools.saved_dirt;
                }
        for (const auto [e, item] : scene.sim.registry.view<const simulation::PathItem>().each())
            if (item.broken && item.object != 0)
                saved.broken_items.push_back(item.object);
        for (const auto [e, bed] : scene.sim.registry.view<const simulation::FlowerBed>().each())
            saved.flower_beds.push_back({ .object_ref = bed.object, .water = bed.water });
        if (!scene.park_model.objectives.objectives.empty())
            saved.goals = parkfile::SavedGoals { .objectives = scene.park_model.objectives };
        saved.research = scene.research;
        saved.cheats_used = scene.park.cheats_used;
        return parkfile::write_saved_park(saved);
    }

} // namespace rct3::scene::park
