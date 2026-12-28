// SPDX-License-Identifier: GPL-3.0-or-later
//
// The enclosure list's fence tools, and putting down animals. With a fence picked, pressing the ground and
// dragging marks a rectangle of tiles; letting go makes the tiles in it that are in no enclosure yet an
// enclosure fenced with that fence, joined with those of the same fence it touches (park/enclosures.hpp).
// Tiles the park does not own outright, paths, and tiles under rides, shops, park entrances and buildings
// are left out. With the list's delete tool, letting go takes the tiles out of their enclosures, all but
// those under animal houses, animals, rides, shops, park entrances and buildings. While dragging, the tiles
// that would go in or out are marked and what it costs is shown at the pointer: each length of fence put up
// at the fence's price, less the refund of each length taken down. Marks the park cannot pay for show red,
// and letting go of them does nothing. A right click deletes what is under the pointer as the delete menu's tool
// does, and the tool stays out; picking another tool puts it away.
//
// The rides menu's enclosures button opens the enclosure panel (ui/screens/build/enclosures.hpp) with the first fence
// out. Its fences and delete tool take out the fence tool, its toys the tool putting a toy down, and its animal
// houses the placing tool (scene/ride_placing.hpp), which then shows no panel of its own: the enclosure panel's turn
// button turns the house. Its walking tiles' switch is the view menu's.
#pragma once

#include "core/types.hpp"
#include "park/build_catalogue.hpp"
#include "park/ride/placement.hpp"
#include "render/device.hpp"
#include "save/model/world.hpp"
#include "scene/tool_input.hpp"
#include "ui/interface_assets.hpp"
#include "ui/money_text.hpp"
#include "ui/widget.hpp"

#include <vector>

namespace rct3::scene
{

    namespace park
    {
        struct ParkScene;
    }

    /// Takes out the fence tool for `item` when it is an enclosure fence or the delete tool, or the tool putting
    /// down an animal of the animal list; false otherwise.
    bool start_enclosing(park::ParkScene* scene, const rct3::park::BuildItem* item);

    /// Puts the fence tool away, and the enclosure panel.
    void stop_enclosing(park::ParkScene* scene);
    [[nodiscard]] bool enclosure_panel_open(const park::ParkScene* scene);

    /// Opens the enclosure panel with the first fence out, or closes it.
    void toggle_enclosure_panel(park::ParkScene* scene, const ui::InterfaceAssets* assets, const ui::Currency* currency);

    /// Follows the enclosure panel, then marks the tiles under a drag at `at`, in a view of `size`, while `input.down`;
    /// works on them when it ends.
    void update_enclosing(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets, ui::Point at, ui::Point size, ToolInput input);

    /// Shows what the zoo's actions changed (simulation::actions::ZooChanged): animals bought and their money, the
    /// enclosures redrawn, keepers' huts, windows of animals gone closed and the player told, the person or crate
    /// picked up held under the pointer and let go of once set down.
    void show_changed_zoo(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets);

    /// The sides of the enclosures' tiles the safari rides' tracks cross, as rct3::park::mark_crossings marks them.
    [[nodiscard]] std::vector<u8> fence_crossings(const park::ParkScene* scene);

    /// Builds the enclosures' fences again after they changed, or a safari ride's track did.
    /// shortcut: the old panels stay hidden among the objects; drop them when objects can be taken out.
    void enclosures_changed(park::ParkScene* scene, const ui::InterfaceAssets* assets);

    /// Picks up the wear of the enclosures' fences, for their panels to be drawn as worn as they are. Returns whether
    /// any panel looks different now.
    bool fence_wear_changed(park::ParkScene* scene);

} // namespace rct3::scene
