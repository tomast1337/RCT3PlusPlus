// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pool tools (park/pools/pools.hpp), picked in the pool panel the rides menu's pools button opens, as it remembers
// them; scripts may still pick them from the build items. With water or tiles picked, pressing the ground and dragging marks a
// rectangle of squares; letting go lays them, joining any pool they touch, and lays over the squares already
// there. The pool's surface is the ground's height where the drag began, or the surface of the pool begun
// there, or the height the panel sets when it does not snap to the ground; the ground under every square is
// dug down to the pool's floor. A spa pool or a high diving board goes on the one square pressed; dragging up or
// down from it sets the board's height, and the turn keys turn it to face the water, or it is refused. With the delete tool, letting go takes
// the squares up and refunds them, leaving the ground flat at their surface. An area with land the park does
// not own outright, or that the park cannot pay for, shows its marks red and is refused. With an extra or a
// changing room picked, it follows the pointer as a see-through ghost on the square under it, red where it does
// not fit (park/pools/pools.hpp) or cannot be paid for, and shows alone, turning, in the panel's disc; the turn keys
// turn it a quarter. A click puts an extra in there. A changing room must open on a paved square of a pool; a
// click builds it there once: the tool and the panel go, and the room's window opens. With any of the tools out,
// a right click takes up the square pointed at as the delete tool does, or deletes what else is there as the
// delete menu's tool does; the tool stays out. Picking another tool puts it away.
#pragma once

#include "core/types.hpp"
#include "park/build_catalogue.hpp"
#include "park/pools/pools.hpp"
#include "park/terrain_mesh.hpp"
#include "render/device.hpp"
#include "scene/tool_input.hpp"
#include "ui/interface_assets.hpp"
#include "ui/key_map.hpp"
#include "ui/money_text.hpp"
#include "ui/screens/build/pools.hpp"
#include "ui/widget.hpp"

#include <optional>
#include <span>

namespace rct3::scene
{

    namespace park
    {
        struct ParkScene;
    }

    /// Takes out the pool tool for `item` when it is one; false otherwise.
    bool start_pooling(park::ParkScene& scene, const rct3::park::BuildItem& item);

    /// Puts the pool tool away, and the pool panel.
    void stop_pooling(park::ParkScene& scene);
    [[nodiscard]] bool pool_panel_open(const park::ParkScene& scene);

    /// Opens the pool panel (ui/screens/build/pools.hpp) with the editor's tool out, or closes it; with `page`, opens it
    /// on that page whether it shows or not.
    void toggle_pool_panel(render::Device& device, park::ParkScene& scene, ui::InterfaceAssets& assets, const ui::Currency& currency, std::optional<ui::screens::build::PoolPage> page = std::nullopt);

    /// Marks the squares under a drag at `at`, in a view of `size`, while `input.down`; lays them when it ends.
    void update_pooling(render::Device& device, park::ParkScene& scene, const ui::InterfaceAssets& assets, ui::Point at, ui::Point size, ToolInput input, std::span<const ui::PlayCommand> commands);

    /// A right click at `at`, in a view of `size`, with a pool tool out: takes up the top pool square pointed at,
    /// with what stands on it, refunded as the delete tool refunds it. False when no square is there.
    bool delete_pool_square(park::ParkScene& scene, ui::Point at, ui::Point size);

    /// Draws the work under the drag, or the extra or changing room picked, see-through where it would go.
    void draw_pool_ghost(render::Device& device, const park::ParkScene& scene, const glm::mat4& transform, const render::SceneLight& light);

    /// Builds the pools' pieces and water again after they changed, on the tiles of `touched` or anywhere.
    /// shortcut: the old pieces stay hidden among the objects; drop them when objects can be taken out.
    /// Where the rides' pieces and slide stations join the pools: railings are left open there and paths join them.
    [[nodiscard]] std::vector<rct3::park::pools::PoolOpening> pool_openings(const park::ParkScene& scene);

    void pools_changed(render::Device& device, park::ParkScene& scene, const ui::InterfaceAssets& assets, std::optional<rct3::park::TileRect> touched = std::nullopt);

    /// Reads the pool rides' track and platform pieces when pool work waits to apply, for its actions to build
    /// their platforms the sides the paving meets.
    void read_pool_ride_platforms(park::ParkScene& scene, const ui::InterfaceAssets& assets);

    /// Lays the pools' pieces again after actions changed them, pays out the money shown, and keeps the paths
    /// page's trail going from what it laid.
    void show_changed_pools(render::Device& device, park::ParkScene& scene, const ui::InterfaceAssets& assets);

} // namespace rct3::scene
