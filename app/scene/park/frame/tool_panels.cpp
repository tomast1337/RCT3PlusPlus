// SPDX-License-Identifier: GPL-3.0-or-later
#include "config/game/saves.hpp"
#include "scene/enclosure_tools.hpp"
#include "scene/park/actions.hpp"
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
#include "scene/park/mixmaster.hpp"
#include "scene/park/patrol.hpp"
#include "scene/park/people.hpp"
#include "scene/park/questions.hpp"
#include "scene/park/ride_camera.hpp"
#include "scene/park/setup.hpp"
#include "scene/park/view.hpp"
#include "scene/picture_browsing.hpp"
#include "scene/pool_tools.hpp"
#include "scene/track/building.hpp"
#include "scene/track/trains.hpp"
#include "scene/zoo_animals.hpp"
#include "simulation/challenges.hpp"
#include "simulation/weather_cycle.hpp"
#include "ui/game_style.hpp"
#include "ui/screens/build/delete_area.hpp"
#include "ui/screens/park_view/tool_menus.hpp"
#include "ui/screens/park_view/tool_row.hpp"
#include "units/units.hpp"

#include <filesystem>
#include <format>
#include <future>
#include <string>
#include <string_view>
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
        return scene->building.ride || placing || land || footpath_panel_open(scene) || pool_panel_open(scene) || enclosure_panel_open(scene) || scene->deleting.tool == DeleteTools::Tool::Area || scene->structures.tool != StructureTools::Tool::None;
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
        track::close_track_building(scene);
        if (!keep_doors || scene->placing.step == RidePlacing::Step::Ride || scene->placing.step == RidePlacing::Step::Scenery)
            stop_ride_placing(scene);
        close_footpath_panel(scene);
        stop_land_tools(scene);
        stop_deleting(scene);
        stop_structure_tools(scene);
        stop_pooling(scene);
        stop_enclosing(scene);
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
                close_build_list(&desktop.root());
                if (menu && *menu != ui::screens::park_view::ParkTool::View)
                {
                    put_tools_away(scene);
                    hide_info(scene);
                }
                scene->menu_shown = menu;
            }
            // What the interface's buttons asked for since the last frame, done here, between the interface's
            // update and the frame's own use of it, where windows may open and close.
            ui::ActionContext context { device, scene, assets, options };
            scene->interface_actions->context = &context;
            scene->interface_actions->run_pressed();
            scene->interface_actions->context = nullptr;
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
                    stop_enclosing(scene);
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
                    stop_enclosing(scene);
                    const auto tool = *item == ui::screens::park_view::ToolItem::DeleteOne ? DeleteTools::Tool::One : DeleteTools::Tool::Area;
                    const bool out = scene->deleting.tool == tool;
                    stop_deleting(scene);
                    if (!out)
                        scene->deleting.tool = tool;
                    if (!out && tool == DeleteTools::Tool::Area)
                    {
                        // The layout was checked when the program started.
                        if (auto held = ui::screens::build::build_delete_area_panel(scene->layout, ui::screens::build::kDeleteAreaPart, &*assets->strings))
                            desktop.root().add<ui::screens::build::DeleteAreaPanel>(std::string(kDeleteAreaName), std::move(*held), skins::over_tool_row(scene->tool_row_edge));
                    }
                }
                else if (*item == ui::screens::park_view::ToolItem::StructureGrab || *item == ui::screens::park_view::ToolItem::StructureList)
                {
                    track::close_track_building(scene);
                    stop_ride_placing(scene);
                    close_footpath_panel(scene);
                    stop_land_tools(scene);
                    stop_deleting(scene);
                    stop_pooling(scene);
                    stop_enclosing(scene);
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
                    close_build_list(&desktop.root());
                    const ui::Currency currency = ui::currency(&*assets->strings, options->choice(config::game::GameOption::Currency));
                    toggle_pool_panel(device, scene, assets, &currency);
                }
                else if (*item == ui::screens::park_view::ToolItem::Enclosures)
                {
                    // The enclosures button opens the enclosure panel, as in the game, not a list.
                    track::close_track_building(scene);
                    stop_ride_placing(scene);
                    close_footpath_panel(scene);
                    stop_land_tools(scene);
                    stop_deleting(scene);
                    stop_structure_tools(scene);
                    stop_pooling(scene);
                    close_build_list(&desktop.root());
                    const ui::Currency currency = ui::currency(&*assets->strings, options->choice(config::game::GameOption::Currency));
                    toggle_enclosure_panel(scene, assets, &currency);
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
                {
                    const ui::screens::management::ManagementFacts facts = management_facts(scene);
                    const ui::screens::info::InfoUnits units = info_units(assets, options);
                    toggle_management_window(&desktop, scene->layout, *topic, &facts, &*assets->strings, &assets->palette, &units);
                }
                else
                {
                    const ui::Currency currency = ui::currency(&*assets->strings, options->choice(config::game::GameOption::Currency));
                    open_build_list(&scene->build, &desktop.root(), *item, &tools->item(*item), &*tools, &*assets->strings, &assets->palette, scene->layout, &currency);
                    if (*item == ui::screens::park_view::ToolItem::Fireworks)
                        open_mixmaster(scene, assets);
                }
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
                    show_info_page(scene, &*info, assets, options);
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
                start_design_scan(&scene->build, std::move(folders));
            }
            update_picture_browsing(device, scene, assets, options->choice(config::game::GameOption::Currency));
            // The placing panel's first tab opens the list of its scenery again, with it marked.
            if (std::exchange(scene->placing.expose, false) && scene->placing.item)
            {
                const std::span<const rct3::park::BuildItem> items = loaded_items(&scene->build);
                const auto item = std::ranges::find_if(items, [&](const rct3::park::BuildItem& i) { return i.symbol == scene->placing.item->symbol && i.overlay == scene->placing.item->overlay; });
                if (const auto tools = desktop.root().find_as<ui::screens::park_view::ToolRow>(kToolsName); item != items.end() && tools)
                {
                    const ui::Currency currency = ui::currency(&*assets->strings, options->choice(config::game::GameOption::Currency));
                    open_list_of(&scene->build, &desktop.root(), static_cast<usize>(item - items.begin()), &*tools, &*assets->strings, &assets->palette, scene->layout, &currency);
                }
            }
            if (const auto picked = update_build_menus(&scene->build, &desktop.root(), scene->park.cash))
            {
                bool building = false;
                std::string picture = std::exchange(scene->build.asked_picture, { });
                if (start_pooling(scene, &*picked))
                {
                    stop_enclosing(scene);
                    stop_ride_placing(scene);
                    track::close_track_building(scene);
                    close_footpath_panel(scene);
                    stop_land_tools(scene);
                    stop_deleting(scene);
                    stop_structure_tools(scene);
                }
                else if (start_enclosing(scene, &*picked))
                {
                    stop_pooling(scene);
                    stop_ride_placing(scene);
                    track::close_track_building(scene);
                    close_footpath_panel(scene);
                    stop_land_tools(scene);
                    stop_deleting(scene);
                    stop_structure_tools(scene);
                }
                else if (start_ride_placing(scene, &*picked))
                {
                    scene->placing.picture = std::move(picture);
                    stop_enclosing(scene);
                    stop_pooling(scene);
                    track::close_track_building(scene);
                    close_footpath_panel(scene);
                    stop_land_tools(scene);
                    stop_deleting(scene);
                    stop_structure_tools(scene);
                    building = picked->kind != rct3::park::BuildKind::Scenery;
                }
                else if (track::new_tracked_ride(scene, &*picked, assets))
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
                    close_build_list(&desktop.root());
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
