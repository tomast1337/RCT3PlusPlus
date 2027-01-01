// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/ride_looks.hpp"

#include "core/types.hpp"
#include "park/camera.hpp"
#include "park/object/mesh.hpp"
#include "park/object/pick.hpp"
#include "park/ride/styles.hpp"
#include "scene/ghosts.hpp"
#include "scene/objects.hpp"
#include "scene/park/scene.hpp"
#include "scene/park/setup.hpp"
#include "scene/ride_placing.hpp"
#include "strings/ascii.hpp"
#include "strings/unicode.hpp"
#include "ui/interface_assets.hpp"
#include "ui/screens/info/ride_looks.hpp"
#include "ui/screens/info/scenery.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <ranges>
#include <tuple>
#include <utility>
#include <vector>

namespace rct3::scene
{

    namespace
    {
        // The tabs' places on the panel's ring.
        constexpr i32 kBackSlot = 0;
        constexpr i32 kPaintSlot = 1;
        constexpr i32 kSmoothSlot = 2;
        constexpr i32 kSharpSlot = 3;
    } // namespace

    void update_ride_looks(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets)
    {
        RideLooks& looks = scene->ride_looks;
        RidePlacing& p = scene->placing;
        auto panel = scene->desktop->root().find_as<ui::screens::info::InfoPanel>(park::kPlacingName);
        const auto info = scene->desktop->root().find_as<ui::screens::info::InfoPanel>(park::kInfoName);
        const std::optional<save::model::RideIndex> was = looks.ride;
        const LookOf was_of = looks.of;
        // Out only beside the ride's own window.
        if (looks.ride && (looks.ride->value >= scene->rides.rides.size() || scene->rides.rides[looks.ride->value].base.demolished || !info || !info->visible || scene->shown != rct3::park::AttractionRef::of(*looks.ride)))
            looks.ride.reset();
        // While one of its doors is placed, the panel shows that door, the entrance and then the exit.
        const bool placing_door = looks.ride && p.item && (p.step == RidePlacing::Step::Entrance || p.step == RidePlacing::Step::Exit) && p.placed == rct3::park::AttractionRef::of(*looks.ride);
        if (placing_door)
            looks.of = p.step == RidePlacing::Step::Exit ? LookOf::Exit : LookOf::Entrance;
        const bool items_ready = items_loaded(&scene->build);
        const bool closed = panel && !looks.shown.empty() && panel->take_closed();
        if (closed && placing_door)
            stop_ride_placing(scene);
        if (closed)
            looks.ride.reset();
        // Another tool taking the panel, building or placing, has it to itself.
        const bool taken = scene->building.ride || (p.item && !placing_door);
        if (taken)
            looks.ride.reset();
        // The window's buttons show which panel is out.
        scene->info_after_actions = scene->info_after_actions || was != looks.ride || was_of != looks.of;
        if (!panel || !looks.ride || !items_ready)
        {
            if (!looks.shown.empty())
            {
                // The construction's controls are on the page; building clears it of the looks as it starts.
                if (panel && !scene->building.ride)
                {
                    const ui::screens::info::InfoPage empty;
                    panel->show_page(&empty);
                }
                if (panel && !taken)
                    panel->hide();
                if (!p.item)
                    p.preview_mesh = { };
                looks.shown.clear();
            }
            return;
        }

        const std::vector<rct3::park::BuildItem>& items = scene->build.items.get();
        const bool fenced = looks.of == LookOf::Fence;
        const bool exits = looks.of == LookOf::Exit;
        const save::model::RideIndex ride_index = *looks.ride;
        const save::model::Ride& ride = scene->rides.rides.at(ride_index.value);
        // The door shown: the one being placed, else the ride's first station's.
        const save::model::Station no_station;
        const save::model::Station& first = ride.stations.empty() ? no_station : ride.stations.front();
        const u64 door_id = exits ? first.exit : first.entrance;
        const auto door = door_id == 0 ? scene->objects.end() : std::ranges::find(scene->objects, door_id, &save::model::PlacedObject::id);
        auto fences = items | std::views::filter([&](const rct3::park::BuildItem& i) { return i.list == rct3::park::BuildList::Fences && scene->build.offer.offers(&i); });
        save::model::PlacedObject alone;
        alone.symbol = fenced ? ride.fence_symbol : placing_door ? (exits ? p.item->exit : p.item->entrance) : door != scene->objects.end() ? door->symbol : std::string();
        alone.overlay = fenced ? ride.fence_overlay : placing_door ? p.item->door_overlay : door != scene->objects.end() ? door->overlay : std::string();
        alone.force_absolute_height = true;
        std::ranges::copy(ride.fence_colours, alone.colours.begin());
        const bool modelled = !alone.symbol.empty() && load_object_model(scene, &p.models, assets, &alone);
        const ui::screens::info::SceneryFacts paint_facts { .colour_slots = modelled ? rct3::park::object::colour_slots(&scene->models.at(rct3::park::object::model_key(&alone))) : 0, .colours = alone.colours };

        // The tabs: the ride's window, as its view tab bears; the fence's paint; the levelling modes.
        const auto looks_tabs = [&] {
            std::vector<ui::screens::info::InfoTab> tabs;
            tabs.push_back({ .icon = "Guest_Rides", .help = std::u16string(assets->strings->get("AttractionDetails_ViewHelp")), .slot = kBackSlot, .choices = { }, .action = true, .paints = { }, .colours = 0 });
            // Doors take the fence's colours, painted from its panel.
            for (const ui::screens::info::SceneryTabInfo& t : ui::screens::info::scenery_tabs(&paint_facts))
            {
                if (t.tab == ui::screens::info::SceneryTab::Colour && fenced)
                    tabs.push_back({ .icon = std::string(t.icon), .help = std::u16string(assets->strings->get(t.help)), .slot = kPaintSlot, .choices = { }, .action = false, .paints = t.paints, .colours = 0 });
            }
            for (const auto& [flatten, mode, slot] : { std::tuple { rct3::park::ride::Flatten::Smooth, "Smooth", kSmoothSlot }, std::tuple { rct3::park::ride::Flatten::Sharp, "Sharp", kSharpSlot } })
                tabs.push_back({ .icon = std::format("TerrainFlattener_{}{}", mode, p.flatten == flatten ? "On" : "Off"), .help = std::u16string(assets->strings->get(std::format("TerrainFlattener_{}_ToolTip", mode))), .slot = slot, .choices = { }, .action = true, .paints = { }, .colours = 0 });
            return tabs;
        };

        // A press on a look gives it to the ride at once, once its model loads: a fence in the colours the ride's
        // had, a door to every station's door of that kind and to those placed after.
        if (const auto change = panel->take_change(); change && change->id >= 0)
        {
            const usize picked = static_cast<usize>(change->id);
            wait_for_build(scene); // The build beside the frame reads the models loaded here
            if (fenced && picked < static_cast<usize>(std::ranges::distance(fences)))
            {
                const rct3::park::BuildItem& fence = *std::ranges::next(fences.begin(), static_cast<std::ptrdiff_t>(picked));
                if (const save::model::PlacedObject look { .symbol = fence.symbol, .overlay = fence.overlay }; load_object_model(scene, &p.models, assets, &look))
                    simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::SetRideFence { .ride = ride.base.id, .symbol = fence.symbol, .overlay = fence.overlay, .colours = ride.fence_colours });
            }
            else if (const std::vector<rct3::park::ride::DoorStyle> doors = rct3::park::ride::door_styles(items); !fenced && picked < doors.size())
            {
                // shortcut: a pick sets the theme of both doors still to place, as an item carries one overlay for
                // its pair; keep an overlay for each if a ride should take one theme's entrance and another's exit.
                const rct3::park::ride::DoorStyle& style = doors[picked];
                const std::string& symbol = exits ? style.exit_symbol : style.symbol;
                if (const save::model::PlacedObject look { .symbol = symbol, .overlay = style.overlay }; load_object_model(scene, &p.models, assets, &look))
                {
                    simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::SetRideDoors { .ride = ride.base.id, .exits = exits, .symbol = symbol, .overlay = style.overlay });
                    if (placing_door)
                    {
                        p.item->entrance = style.symbol;
                        p.item->exit = style.exit_symbol;
                        p.item->door_overlay = style.overlay;
                        p.item->entrance_icon = style.icon;
                        p.item->exit_icon = style.exit_icon;
                    }
                }
            }
        }
        if (const auto paint = panel->take_paint(); paint && fenced)
        {
            const std::vector<usize> slots = ui::screens::info::scenery_paint_slots(&paint_facts);
            save::model::RideColours colours = ride.fence_colours;
            if (paint->pot < slots.size())
            {
                colours.at(slots[paint->pot]) = static_cast<u8>(paint->colour);
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::SetRideFence { .ride = ride.base.id, .symbol = ride.fence_symbol, .overlay = ride.fence_overlay, .colours = colours });
            }
        }
        // Of the levelling tabs, at most one is lit; pressing the lit one puts it out.
        if (const auto pressed = panel->take_action())
        {
            const std::vector<ui::screens::info::InfoTab> tabs = looks_tabs();
            const i32 slot = *pressed < tabs.size() ? tabs[*pressed].slot : kBackSlot;
            if (slot == kBackSlot)
                scene->info_requested = rct3::park::AttractionRef::of(ride_index);
            else
            {
                const rct3::park::ride::Flatten mode = slot == kSmoothSlot ? rct3::park::ride::Flatten::Smooth : rct3::park::ride::Flatten::Sharp;
                p.flatten = p.flatten == mode ? rct3::park::ride::Flatten::Off : mode;
            }
        }

        // Set up again when the look or the levelling changes; a new colour only draws the view again, so the
        // palette stays open.
        const std::string key = std::format("{} {} {}/{} {}", fenced ? "fence" : exits ? "exit" : "entrance", ride_index.value, alone.overlay, alone.symbol, std::to_underlying(p.flatten));
        const bool new_look = looks.shown != key;
        if (new_look)
        {
            std::vector<ui::screens::info::LookTile> tiles;
            std::optional<usize> picked;
            if (fenced)
            {
                for (const rct3::park::BuildItem& fence : fences)
                {
                    if (strings::equals_ignoring_case(fence.symbol, ride.fence_symbol))
                        picked = tiles.size();
                    // An item the strings do not name goes by its symbol.
                    const std::u16string_view name = assets->strings->get(fence.name_text);
                    tiles.push_back({ .icon = fence.icon, .name = name.empty() ? strings::to_utf16(fence.symbol) : std::u16string(name) });
                }
            }
            else
            {
                const std::vector<rct3::park::ride::DoorStyle> doors = rct3::park::ride::door_styles(items);
                picked = rct3::park::ride::style_of(doors, alone.symbol, alone.overlay, exits ? rct3::park::ride::DoorEnd::Exit : rct3::park::ride::DoorEnd::Entrance);
                for (const rct3::park::ride::DoorStyle& style : doors)
                {
                    // A door the strings do not name goes by its theme, else its symbol.
                    const std::u16string_view name = assets->strings->get(exits ? style.exit_name_text : style.name_text);
                    // Named after the door, as tutorial steps name the one to pick.
                    const std::string& symbol = exits ? style.exit_symbol : style.symbol;
                    tiles.push_back({ .icon = exits ? style.exit_icon : style.icon, .name = !name.empty() ? std::u16string(name) : strings::to_utf16(style.title.empty() ? symbol : style.title), .key = symbol });
                }
            }
            const std::vector<ui::screens::info::InfoTab> tabs = looks_tabs();
            panel->show(tabs, tabs.size());
            const auto page = ui::screens::info::looks_page(tiles, picked);
            panel->show_page(&page);
            looks.shown = key;
        }
        if (new_look || looks.painted != ride.fence_colours)
        {
            looks.painted = ride.fence_colours;
            p.preview_mesh = { };
            p.preview_bones.clear();
            if (modelled)
            {
                const std::array<save::model::PlacedObject, 1> one { alone };
                p.preview_mesh = rct3::park::object::object_mesh(one, &scene->models, &scene->grid);
                ghost_textures(device, scene, &p.preview_mesh);
            }
        }
        if (modelled)
            p.preview_camera = rct3::park::framed(rct3::park::object::object_corners(&alone, &scene->models, &scene->grid, &scene->fitted), kPreviewTurn * scene->clock, kPreviewPitch, kPreviewClosest);
    }

} // namespace rct3::scene
