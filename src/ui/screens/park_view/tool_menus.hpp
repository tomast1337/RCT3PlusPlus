// SPDX-License-Identifier: GPL-3.0-or-later
//
// What each button of the tool row offers when pressed: a row of smaller buttons that opens above it. Which
// items a tool has, in what order and with what icons is data: the "menu" of the tool's button in the layout
// file's tool row (ui/layout.hpp). Built in, the paths, map and leave buttons have no menu; they act at once.
// Items are listed left to right. Each shows its icon and, as help, the string named after the icon with "Help"
// added, unless it names its own.
//
// The view controls are switches: each has a second icon for while what it controls is shown.
#pragma once

#include "core/types.hpp"
#include "ui/layout.hpp"
#include "ui/screens/park_view/park_tool.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::ui::screens::park_view
{

    enum class ToolItem : u8
    {
        // Delete
        DeleteOne,
        DeleteArea,
        // Land
        Waterfalls,
        Water,
        PaintGround,
        ShapeGround,
        // Scenery
        Fireworks,
        SavedStructures,
        StructureGrab, ///< Under SavedStructures
        StructureList, ///< Under SavedStructures
        Billboards,
        GroundSurfaces,
        RideEvents,
        SceneryItems,
        PathExtras,
        Buildings,
        Fences,
        Plants,
        // Shops
        Facilities,
        Stalls,
        DrinkShops,
        FoodShops,
        // Rides
        Enclosures,
        Animals,
        Pools,
        ImportedTracks,
        OtherRides,
        PoolRides,
        TransportRides,
        GentleRides,
        WaterRides,
        ThrillRides,
        JuniorRides,
        Coasters,
        // Park management
        Challenges,
        Guests,
        Attractions,
        Research,
        Objectives,
        Staff,
        Finances,
        ParkOperations,
        // Files
        Save,
        Load,
        Options,
        About,
        // View
        AnimalTiles,
        SeeThroughGround,
        Scenery,
        Supports,
        People,
        PathHeights,
        RideHeights,
        Contours,
        Grid,
        Money,         ///< Amounts floating up where money is spent or paid back
        GuestPayments, ///< Amounts floating up where guests pay
    };

    /// What each item is called in a layout file, in the order of ToolItem.
    inline constexpr std::array<std::string_view, 57> kToolItemNames = {
        "DeleteOne",   "DeleteArea", "Waterfalls",  "Water",       "PaintGround", "ShapeGround", "Fireworks", "SavedStructures", "StructureGrab", "StructureList", "Billboards", "GroundSurfaces", "RideEvents",     "SceneryItems", "PathExtras", "Buildings", "Fences", "Plants",      "Facilities",       "Stalls",  "DrinkShops", "FoodShops", "Enclosures",  "Animals",     "Pools",    "ImportedTracks", "OtherRides", "PoolRides",     "TransportRides",
        "GentleRides", "WaterRides", "ThrillRides", "JuniorRides", "Coasters",    "Challenges",  "Guests",    "Attractions",     "Research",      "Objectives",    "Staff",      "Finances",       "ParkOperations", "Save",         "Load",       "Options",   "About",  "AnimalTiles", "SeeThroughGround", "Scenery", "Supports",   "People",    "PathHeights", "RideHeights", "Contours", "Grid",           "Money",      "GuestPayments",
    };

    struct ToolMenuItem
    {
        ToolItem item = ToolItem::DeleteOne;
        std::string icon;
        std::string shown_icon;             ///< Switches only: the icon while what it controls is shown; the same icon shows it pressed in
        std::string help;                   ///< String key, when not the icon's name and "Help"
        bool shown = false;                 ///< Switches only: whether what it controls starts shown
        std::vector<ToolMenuItem> menu { }; ///< The smaller menu it opens above itself instead of being picked; none for most items
    };

    /// Each tool's menu, left to right; none for a tool that acts at once.
    struct ToolMenus
    {
        std::array<std::vector<ToolMenuItem>, kParkToolCount> of_tool { };
    };

    /// The menus the tool row part of `layout` gives its tools: a tool's "menu" lists its items, each an "item"
    /// (one of kToolItemNames) with its "icon" and, for a switch, "shown_icon", "help" and "shown"; an item's own
    /// "menu" lists the smaller menu it opens. An error when an item is unknown, has no icon, or is not there
    /// exactly once: the code finds every item by name.
    [[nodiscard]] std::expected<ToolMenus, std::string> read_tool_menus(const InterfaceLayout* layout);

    /// Whether `item` is a switch of the view controls.
    [[nodiscard]] bool is_switch(ToolItem item);

} // namespace rct3::ui::screens::park_view
