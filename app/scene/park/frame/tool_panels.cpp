// SPDX-License-Identifier: GPL-3.0-or-later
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

namespace rct3::scene::park::frame
{

    namespace
    {

        namespace skins = ui::game_skins;

    } // namespace

    bool tool_panel_out(const ParkScene* scene)
    {
        const bool placing = scene->placing.item && (scene->placing.step == RidePlacing::Step::Ride || scene->placing.step == RidePlacing::Step::Scenery);
        const bool land = scene->land.tool == LandTools::Tool::Shape || scene->land.tool == LandTools::Tool::Paint || scene->land.tool == LandTools::Tool::Buy;
        return scene->building.ride || placing || land || footpath_panel_open(*scene) || pool_panel_open(*scene) || scene->deleting.tool == DeleteTools::Tool::Area || scene->structures.tool != StructureTools::Tool::None;
    }

    void hide_info(ParkScene* scene)
    {
        if (auto info = scene->desktop->root().find_as<ui::screens::info::InfoPanel>(kInfoName); info && info->visible)
            info->hide();
        scene->shown.reset();
        scene->shown_person.reset();
        scene->shown_prop.reset();
        scene->shown_animal.reset();
        scene->shown_party.clear();
    }

    void put_tools_away(ParkScene* scene, bool keep_doors)
    {
        track::close_track_building(*scene);
        if (!keep_doors || scene->placing.step == RidePlacing::Step::Ride || scene->placing.step == RidePlacing::Step::Scenery)
            stop_ride_placing(*scene);
        close_footpath_panel(*scene);
        stop_land_tools(*scene);
        stop_deleting(*scene);
        stop_structure_tools(*scene);
        stop_pooling(*scene);
        stop_enclosing(*scene);
        scene->ride_looks.ride.reset();
    }

    void follow_tool_row(render::Device* device, ParkScene* scene, ui::InterfaceAssets* assets, const config::game::GameOptions* options, std::optional<ui::screens::info::InfoPanel&> info)
    {
        ui::Desktop& desktop = *scene->desktop;
        if (auto tools = desktop.root().find_as<ui::screens::park_view::ToolRow>(kToolsName))
        {
            // A menu opening puts the tool out away, and an item list goes with the menu it came from. The view
            // menu's switches are for use while building, so it leaves the tool out.
            if (const auto menu = tools->open_menu(); menu != scene->menu_shown)
            {
                close_build_list(desktop.root());
                if (menu && *menu != ui::screens::park_view::ParkTool::View)
                {
                    put_tools_away(scene);
                    hide_info(scene);
                }
                scene->menu_shown = menu;
            }
            const std::optional<ui::screens::park_view::ParkTool> pressed = tools->take_pressed();
            if (pressed == ui::screens::park_view::ParkTool::Leave)
                ask_leave(*scene, *assets->strings, assets->palette);
            else if (pressed == ui::screens::park_view::ParkTool::Map)
            {
                put_tools_away(scene);
                hide_info(scene);
                toggle_park_map(scene->map, desktop, *assets->strings, assets->palette);
            }
            else if (pressed == ui::screens::park_view::ParkTool::Paths)
            {
                tools->close_menu();
                track::close_track_building(*scene); // One tool panel at the bottom left at a time
                stop_ride_placing(*scene);
                stop_land_tools(*scene);
                stop_deleting(*scene);
                stop_structure_tools(*scene);
                stop_pooling(*scene);
                toggle_footpath_panel(*device, *scene, *assets, *options);
            }
            if (const auto item = tools->take_item())
            {
                if (*item == ui::screens::park_view::ToolItem::ShapeGround || *item == ui::screens::park_view::ToolItem::PaintGround || *item == ui::screens::park_view::ToolItem::Water || *item == ui::screens::park_view::ToolItem::Waterfalls)
                {
                    track::close_track_building(*scene);
                    stop_ride_placing(*scene);
                    close_footpath_panel(*scene);
                    stop_deleting(*scene);
                    stop_structure_tools(*scene);
                    stop_pooling(*scene);
                    using enum LandTools::Tool;
                    toggle_land_tool(*scene, *item == ui::screens::park_view::ToolItem::ShapeGround ? Shape : (*item == ui::screens::park_view::ToolItem::PaintGround ? Paint : (*item == ui::screens::park_view::ToolItem::Water ? Water : Waterfall)), *assets);
                }
                else if (*item == ui::screens::park_view::ToolItem::DeleteOne || *item == ui::screens::park_view::ToolItem::DeleteArea)
                {
                    track::close_track_building(*scene);
                    stop_ride_placing(*scene);
                    close_footpath_panel(*scene);
                    stop_land_tools(*scene);
                    stop_structure_tools(*scene);
                    stop_pooling(*scene);
                    const auto tool = *item == ui::screens::park_view::ToolItem::DeleteOne ? DeleteTools::Tool::One : DeleteTools::Tool::Area;
                    const bool out = scene->deleting.tool == tool;
                    stop_deleting(*scene);
                    if (!out)
                        scene->deleting.tool = tool;
                    if (!out && tool == DeleteTools::Tool::Area)
                        desktop.root().add<ui::screens::build::DeleteAreaPanel>(std::string(kDeleteAreaName), skins::delete_area_panel_style(), *assets->strings);
                }
                else if (*item == ui::screens::park_view::ToolItem::StructureGrab || *item == ui::screens::park_view::ToolItem::StructureList)
                {
                    track::close_track_building(*scene);
                    stop_ride_placing(*scene);
                    close_footpath_panel(*scene);
                    stop_land_tools(*scene);
                    stop_deleting(*scene);
                    stop_pooling(*scene);
                    toggle_structure_tool(*scene, *item == ui::screens::park_view::ToolItem::StructureGrab ? StructureTools::Tool::Grab : StructureTools::Tool::Place, *assets);
                }
                else if (*item == ui::screens::park_view::ToolItem::Pools)
                {
                    // The pools button opens the pool panel, as in the game, not a list.
                    track::close_track_building(*scene);
                    stop_ride_placing(*scene);
                    close_footpath_panel(*scene);
                    stop_land_tools(*scene);
                    stop_deleting(*scene);
                    stop_structure_tools(*scene);
                    stop_enclosing(*scene);
                    close_build_list(desktop.root());
                    toggle_pool_panel(*device, *scene, *assets, ui::currency(*assets->strings, options->choice(config::game::GameOption::Currency)));
                }
                else if (*item == ui::screens::park_view::ToolItem::People)
                    scene->show_people = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::Scenery)
                {
                    scene->show_scenery = tools->switched_on(*item);
                    ++scene->still_changes;
                }
                else if (*item == ui::screens::park_view::ToolItem::SeeThroughGround)
                    scene->see_through_ground = !tools->switched_on(*item); // Switched on, the ground shows whole
                else if (*item == ui::screens::park_view::ToolItem::Grid)
                    scene->show_grid = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::Contours)
                    scene->show_contours = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::AnimalTiles)
                    scene->show_animal_tiles = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::PathHeights)
                    scene->show_path_heights = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::RideHeights)
                    scene->show_ride_heights = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::Money)
                    scene->show_money = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::GuestPayments)
                    scene->show_guest_payments = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::Supports)
                {
                    scene->show_supports = tools->switched_on(*item);
                    scene->levels = { };
                    scene->since_rebuild = kObjectRebuildInterval;
                }
                else if (*item == ui::screens::park_view::ToolItem::Options || *item == ui::screens::park_view::ToolItem::About || *item == ui::screens::park_view::ToolItem::Save || *item == ui::screens::park_view::ToolItem::Load)
                {
                    put_tools_away(scene);
                    hide_info(scene);
                    scene->window_requests.push_back(*item);
                }
                else if (const auto topic = ui::screens::management::management_topic(*item))
                    toggle_management_window(desktop, *topic, management_facts(scene), *assets->strings, assets->palette, info_units(*assets, *options));
                else
                    open_build_list(scene->build, desktop.root(), *item, tools->item(*item), *tools, *assets->strings, assets->palette, ui::currency(*assets->strings, options->choice(config::game::GameOption::Currency)));
            }
            // A ride's window names it after its kind, looked up by the kind's symbol; some kinds' files give their
            // name under another key, so once the items are read each such kind's name is kept under its symbol too.
            if (!scene->build.kinds_named && items_loaded(&scene->build))
            {
                scene->build.kinds_named = true;
                for (const rct3::park::BuildItem& item : scene->build.items.get())
                {
                    const std::string own = std::format("{}Name", item.symbol);
                    if (const auto name = assets->strings->get(item.name_text); !name.empty() && assets->strings->get_ignoring_case(own).empty())
                        assets->strings->add(own, std::u16string(name));
                }
                // A ride's window opened before then named it from the kind's name it could not yet find.
                if (info && info->visible)
                    show_info_page(*scene, *info, *assets, *options);
            }
            // The saved designs are read once the folders are known: the player's own, in our folder and in the
            // game's, then the install's.
            // shortcut: read once a park; a design saved meanwhile shows in the next park.
            if (!scene->build.designs.valid() && assets->install && scene->saves.data)
            {
                std::vector<std::filesystem::path> folders { scene->saves.data->folder(config::UserFolder::Coasters) };
                if (const auto name = config::game::game_saves_folder(config::UserFolder::Coasters); scene->saves.game_saves && name)
                    folders.push_back(*scene->saves.game_saves / *name);
                folders.push_back(assets->install->find("Coaster Designs").value_or(std::filesystem::path { }));
                start_design_scan(scene->build, std::move(folders));
            }
            if (const auto picked = update_build_menus(scene->build, desktop.root(), scene->park.cash))
            {
                bool building = false;
                if (start_pooling(*scene, *picked))
                {
                    stop_enclosing(*scene);
                    stop_ride_placing(*scene);
                    track::close_track_building(*scene);
                    close_footpath_panel(*scene);
                    stop_land_tools(*scene);
                    stop_deleting(*scene);
                    stop_structure_tools(*scene);
                }
                else if (start_enclosing(*scene, *picked))
                {
                    stop_pooling(*scene);
                    stop_ride_placing(*scene);
                    track::close_track_building(*scene);
                    close_footpath_panel(*scene);
                    stop_land_tools(*scene);
                    stop_deleting(*scene);
                    stop_structure_tools(*scene);
                }
                else if (start_ride_placing(*scene, *picked))
                {
                    stop_enclosing(*scene);
                    stop_pooling(*scene);
                    track::close_track_building(*scene);
                    close_footpath_panel(*scene);
                    stop_land_tools(*scene);
                    stop_deleting(*scene);
                    stop_structure_tools(*scene);
                    building = picked->kind != rct3::park::BuildKind::Scenery;
                }
                else if (track::new_tracked_ride(*scene, *picked, *assets))
                {
                    stop_enclosing(*scene);
                    stop_pooling(*scene);
                    stop_ride_placing(*scene);
                    close_footpath_panel(*scene);
                    stop_land_tools(*scene);
                    stop_deleting(*scene);
                    stop_structure_tools(*scene);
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
    }

    void share_bottom_panels(ParkScene* scene, std::optional<ui::screens::info::InfoPanel&> info)
    {
        // The window of a ride, a stall, a person or a piece of scenery shares its place with the tools' panels: the
        // one that opens puts the other away. The doors of a ride just placed go on being placed beside its window.
        if (info)
        {
            if (info->visible && tool_panel_out(scene))
            {
                if (scene->info_shown)
                    hide_info(scene);
                else
                    put_tools_away(scene, true);
            }
            scene->info_shown = info->visible;
        }
    }

} // namespace rct3::scene::park::frame
