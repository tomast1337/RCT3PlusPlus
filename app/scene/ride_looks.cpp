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
#include <chrono>
#include <format>
#include <future>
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

    void update_ride_looks(render::Device& device, park::ParkScene& scene, const ui::InterfaceAssets& assets)
    {
        RideLooks& looks = scene.ride_looks;
        RidePlacing& p = scene.placing;
        auto panel = scene.desktop->root().find_as<ui::screens::info::InfoPanel>(park::kPlacingName);
        const auto info = scene.desktop->root().find_as<ui::screens::info::InfoPanel>(park::kInfoName);
        if (looks.fence && (looks.fence->value >= scene.rides.rides.size() || scene.rides.rides[looks.fence->value].base.demolished))
            looks.fence.reset();
        // A door being placed borrows the panel while the ride's window is away.
        const bool exits = p.step == RidePlacing::Step::Exit;
        const bool door = !looks.fence && p.item && (exits || p.step == RidePlacing::Step::Entrance) && p.placed.kind == rct3::park::AttractionRef::Kind::Ride && !(info && info->visible);
        const bool items_ready = scene.build.items.valid() && scene.build.items.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
        const bool closed = panel && !looks.shown.empty() && panel->take_closed();
        if (closed && looks.fence)
            looks.fence.reset();
        else if (closed)
            stop_ride_placing(scene);
        if (!panel || closed || (!looks.fence && !door) || !items_ready)
        {
            if (!looks.shown.empty())
            {
                if (panel)
                {
                    panel->show_page({ });
                    panel->hide();
                }
                p.preview_mesh = { };
                looks.shown.clear();
            }
            return;
        }

        const std::vector<rct3::park::BuildItem>& items = scene.build.items.get();
        const save::model::RideIndex ride_index = looks.fence ? *looks.fence : p.placed.ride();
        const save::model::Ride& ride = scene.rides.rides.at(ride_index.value);
        auto fences = items | std::views::filter([&](const rct3::park::BuildItem& i) { return i.list == rct3::park::BuildList::Fences && scene.build.offer.offers(i); });
        save::model::PlacedObject alone;
        alone.symbol = looks.fence ? ride.fence_symbol : exits ? p.item->exit : p.item->entrance;
        alone.overlay = looks.fence ? ride.fence_overlay : p.item->door_overlay;
        alone.force_absolute_height = true;
        std::ranges::copy(ride.fence_colours, alone.colours.begin());
        const bool modelled = !alone.symbol.empty() && load_object_model(scene, p.models, assets, alone);
        const ui::screens::info::SceneryFacts paint_facts { .colour_slots = modelled ? rct3::park::object::colour_slots(scene.models.at(rct3::park::object::model_key(alone))) : 0, .colours = alone.colours };

        // The tabs: back to the ride's window, which its kind's picture opens; the fence's paint; the levelling modes.
        const auto looks_tabs = [&] {
            std::vector<ui::screens::info::InfoTab> tabs;
            std::string overlay = ride.base.overlay_path;
            std::ranges::replace(overlay, '\\', '/');
            const std::string_view name = std::string_view(ride.base.symbol).substr(0, ride.base.symbol.find(':'));
            const auto kind = std::ranges::find_if(items, [&](const rct3::park::BuildItem& i) { return i.kind != rct3::park::BuildKind::Scenery && strings::equals_ignoring_case(i.overlay, overlay) && strings::equals_ignoring_case(i.symbol, name); });
            tabs.push_back({ .icon = kind != items.end() ? kind->icon : "Attraction_General_PickFence", .help = kind != items.end() ? std::u16string(assets.strings->get(kind->name_text)) : std::u16string(), .slot = kBackSlot, .choices = { }, .action = true, .paints = { }, .colours = 0 });
            // Doors take the fence's colours, painted from its panel.
            for (const ui::screens::info::SceneryTabInfo& t : ui::screens::info::scenery_tabs(paint_facts))
            {
                if (t.tab == ui::screens::info::SceneryTab::Colour && looks.fence)
                    tabs.push_back({ .icon = std::string(t.icon), .help = std::u16string(assets.strings->get(t.help)), .slot = kPaintSlot, .choices = { }, .action = false, .paints = t.paints, .colours = 0 });
            }
            for (const auto& [flatten, mode, slot] : { std::tuple { rct3::park::ride::Flatten::Smooth, "Smooth", kSmoothSlot }, std::tuple { rct3::park::ride::Flatten::Sharp, "Sharp", kSharpSlot } })
                tabs.push_back({ .icon = std::format("TerrainFlattener_{}{}", mode, p.flatten == flatten ? "On" : "Off"), .help = std::u16string(assets.strings->get(std::format("TerrainFlattener_{}_ToolTip", mode))), .slot = slot, .choices = { }, .action = true, .paints = { }, .colours = 0 });
            return tabs;
        };

        // A press on a look gives it to the ride at once, once its model loads: a fence in the colours the ride's
        // had, a door to every station's door of that kind and to those placed after.
        if (const auto change = panel->take_change(); change && change->id >= 0)
        {
            const usize picked = static_cast<usize>(change->id);
            wait_for_build(scene); // The build beside the frame reads the models loaded here
            if (looks.fence && picked < static_cast<usize>(std::ranges::distance(fences)))
            {
                const rct3::park::BuildItem& fence = *std::ranges::next(fences.begin(), static_cast<std::ptrdiff_t>(picked));
                if (load_object_model(scene, p.models, assets, { .symbol = fence.symbol, .overlay = fence.overlay }))
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetRideFence { .ride = ride.base.id, .symbol = fence.symbol, .overlay = fence.overlay, .colours = ride.fence_colours });
            }
            else if (const std::vector<rct3::park::ride::DoorStyle> doors = rct3::park::ride::door_styles(items); !looks.fence && picked < doors.size())
            {
                // shortcut: a pick sets the theme of both doors still to place, as an item carries one overlay for
                // its pair; keep an overlay for each if a ride should take one theme's entrance and another's exit.
                const rct3::park::ride::DoorStyle& style = doors[picked];
                const std::string& symbol = exits ? style.exit_symbol : style.symbol;
                if (load_object_model(scene, p.models, assets, { .symbol = symbol, .overlay = style.overlay }))
                {
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetRideDoors { .ride = ride.base.id, .exits = exits, .symbol = symbol, .overlay = style.overlay });
                    p.item->entrance = style.symbol;
                    p.item->exit = style.exit_symbol;
                    p.item->door_overlay = style.overlay;
                    p.item->entrance_icon = style.icon;
                    p.item->exit_icon = style.exit_icon;
                }
            }
        }
        if (const auto paint = panel->take_paint(); paint && looks.fence)
        {
            const std::vector<usize> slots = ui::screens::info::scenery_paint_slots(paint_facts);
            save::model::RideColours colours = ride.fence_colours;
            if (paint->pot < slots.size())
            {
                colours.at(slots[paint->pot]) = static_cast<u8>(paint->colour);
                simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetRideFence { .ride = ride.base.id, .symbol = ride.fence_symbol, .overlay = ride.fence_overlay, .colours = colours });
            }
        }
        // Of the levelling tabs, at most one is lit; pressing the lit one puts it out.
        if (const auto pressed = panel->take_action())
        {
            const std::vector<ui::screens::info::InfoTab> tabs = looks_tabs();
            const i32 slot = *pressed < tabs.size() ? tabs[*pressed].slot : kBackSlot;
            if (slot == kBackSlot)
                scene.info_requested = rct3::park::AttractionRef::of(ride_index);
            else
            {
                const rct3::park::ride::Flatten mode = slot == kSmoothSlot ? rct3::park::ride::Flatten::Smooth : rct3::park::ride::Flatten::Sharp;
                p.flatten = p.flatten == mode ? rct3::park::ride::Flatten::Off : mode;
            }
        }

        // Set up again when the look or the levelling changes; a new colour only draws the view again, so the
        // palette stays open.
        const std::string key = std::format("{} {} {}/{} {}", looks.fence ? "fence" : exits ? "exit" : "entrance", ride_index.value, alone.overlay, alone.symbol, std::to_underlying(p.flatten));
        const bool new_look = looks.shown != key;
        if (new_look)
        {
            std::vector<ui::screens::info::LookTile> tiles;
            std::optional<usize> picked;
            if (looks.fence)
            {
                for (const rct3::park::BuildItem& fence : fences)
                {
                    if (strings::equals_ignoring_case(fence.symbol, ride.fence_symbol))
                        picked = tiles.size();
                    // An item the strings do not name goes by its symbol.
                    const std::u16string_view name = assets.strings->get(fence.name_text);
                    tiles.push_back({ .icon = fence.icon, .name = name.empty() ? strings::to_utf16(fence.symbol) : std::u16string(name) });
                }
            }
            else
            {
                const std::vector<rct3::park::ride::DoorStyle> doors = rct3::park::ride::door_styles(items);
                picked = rct3::park::ride::style_of(doors, alone.symbol, alone.overlay, exits ? rct3::park::ride::DoorEnd::Exit : rct3::park::ride::DoorEnd::Entrance);
                for (const rct3::park::ride::DoorStyle& style : doors)
                    tiles.push_back({ .icon = exits ? style.exit_icon : style.icon, .name = strings::to_utf16(style.title.empty() ? (exits ? style.exit_symbol : style.symbol) : style.title) });
            }
            const std::vector<ui::screens::info::InfoTab> tabs = looks_tabs();
            panel->show(tabs, tabs.size());
            panel->show_page(ui::screens::info::looks_page(picked ? tiles[*picked].name : std::u16string(), tiles, picked));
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
                p.preview_mesh = rct3::park::object::object_mesh(one, scene.models, scene.grid);
                ghost_textures(device, scene, p.preview_mesh);
            }
        }
        if (modelled)
            p.preview_camera = rct3::park::framed(rct3::park::object::object_corners(alone, scene.models, scene.grid, scene.fitted), kPreviewTurn * scene.clock, kPreviewPitch, kPreviewClosest);
    }

} // namespace rct3::scene
