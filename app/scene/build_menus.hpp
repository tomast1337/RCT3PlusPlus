// SPDX-License-Identifier: GPL-3.0-or-later
//
// The lists the park's build menus open: rides, shops and scenery read from the install, offered as the
// park allows. The install is read once, away from the frame, when the park loads; a list asked for before
// that is done waits for it.
//
// Picking a ride placed whole or scenery in a list starts placing it (ride_placing.hpp); other picks build
// nothing yet.
//
// The saved designs of tracked rides are read the same way, from the install's folder of designs and the
// player's own, once the folders are known; a tracked ride's row tells how many it has.
#pragma once

#include "config/game/install.hpp"
#include "core/types.hpp"
#include "park/build_catalogue.hpp"
#include "save/model/design.hpp"
#include "save/model/park.hpp"
#include "ui/money_text.hpp"
#include "ui/screens/build/rows.hpp"
#include "ui/screens/park_view/tool_menus.hpp"
#include "ui/screens/park_view/tool_row.hpp"
#include "ui/string_table.hpp"
#include "ui/widget.hpp"

#include <chrono>
#include <filesystem>
#include <future>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rct3::scene
{

    /// A saved design's file and what it says of itself, without its picture.
    struct DesignFile
    {
        std::filesystem::path path;
        save::model::DesignSummary summary;
    };

    /// The billboards' list offers this row alone, which opens the custom image browser (scene/picture_browsing.hpp).
    inline constexpr usize kCustomImageItem = SIZE_MAX;

    struct BuildMenus
    {
        std::shared_future<std::vector<rct3::park::BuildItem>> items;
        rct3::park::BuildOffer offer;
        rct3::park::AnimalRules animals { };
        std::optional<ui::Point> size;                       ///< Of the last list resized, for the next one opened
        std::set<std::string, std::less<>> kinds_off;        ///< Object filters turned off; the lists share them
        std::set<std::string, std::less<>> styles_off;       ///< Theme filters turned off
        std::set<u32> packs_only;                            ///< Pack filters turned on
        std::optional<rct3::park::BuildItem> asked;          ///< Picked by a script, taken as a pick from a list
        std::string asked_picture;                           ///< The picture the billboard asked for shows, as parks name it
        bool custom_image = false;                           ///< "Custom Image" was picked from the billboards' list
        bool asked_designs = false;                          ///< The script asks for the saved designs, as a list does
        bool offer_designs = false;                          ///< The last pick offers the ride's saved designs
        std::shared_future<std::vector<DesignFile>> designs; ///< In the order of their folders, then their names
        bool kinds_named = false;                            ///< Whether the strings know each kind's name by its symbol
        std::optional<std::pair<usize, f32>> researching;    ///< The item under research, by its index, and how far it has got
        std::optional<usize> hovered;                        ///< The item the pointer is on in the open list, by its index
    };

    /// Whether the install's items have been read, without waiting for them.
    [[nodiscard]] inline bool items_loaded(const BuildMenus* menus)
    {
        return menus->items.valid() && menus->items.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    }

    /// The install's items once read; none before.
    [[nodiscard]] inline std::span<const rct3::park::BuildItem> loaded_items(const BuildMenus* menus)
    {
        return items_loaded(menus) ? std::span(menus->items.get()) : std::span<const rct3::park::BuildItem> { };
    }

    /// Starts reading the install's items. `content`: what the park records of the items it offers, if
    /// it was read.
    [[nodiscard]] BuildMenus start_build_menus(const config::game::GameInstall* install, const save::model::RequiredContent* content);

    /// Starts reading the saved designs in `folders`, in their order; those that do not read are left out.
    void start_design_scan(BuildMenus* menus, std::vector<std::filesystem::path> folders);

    /// The saved designs for the tracked ride kind `symbol` (as the build lists name it), waiting for them to
    /// be read; none when no reading was started.
    [[nodiscard]] std::vector<DesignFile> designs_for(const BuildMenus* menus, std::string_view symbol);

    /// Opens the list of `item` beside `bar`, the tool bar: above it in the middle of its shown buttons, or to
    /// their right when it lies on the left edge; in place of any list open before, titled with the help of `button`, the menu button that asked for it, with the item
    /// numbered `marked` among the items marked (BuildPicker::show_item); the window is `layout`'s. False for an item that has no list.
    bool open_build_list(const BuildMenus* menus, ui::Widget* root, ui::screens::park_view::ToolItem item, const ui::Widget* button, const ui::screens::park_view::ToolRow* bar, const ui::StringTable* strings, const ui::Palette* palette, const ui::InterfaceLayout* layout, const ui::Currency* currency, std::optional<usize> marked = std::nullopt);

    /// Opens the list the install's item numbered `index` goes in, from the menu item of `bar` that opens it, with the
    /// item marked. False when none opens it.
    bool open_list_of(const BuildMenus* menus, ui::Widget* root, usize index, const ui::screens::park_view::ToolRow* bar, const ui::StringTable* strings, const ui::Palette* palette, const ui::InterfaceLayout* layout, const ui::Currency* currency);

    /// Closes the open list, if one is.
    void close_build_list(ui::Widget* root);

    [[nodiscard]] bool build_list_open(const ui::Widget* root);

    /// Each frame: keeps what the open list changed and which item the pointer is on, and shades its items dearer than
    /// `cash`; returns the item picked in it, if one was.
    [[nodiscard]] std::optional<rct3::park::BuildItem> update_build_menus(BuildMenus* menus, const ui::Widget* root, std::optional<units::Money> cash);

} // namespace rct3::scene
