// SPDX-License-Identifier: GPL-3.0-or-later
//
// The row of large buttons of the park view. Which buttons it has, in what order and where it lies are data:
// the "park.tool_row" part of the layout file (ui/layout.hpp), a stack that holds one image button named after
// each tool. Built in it lies in the middle of the bottom edge, from the left: delete, land, paths, scenery,
// shops, rides and park management, then after half a button's gap the button to leave, files and options, the
// view controls and the maps. A stack that is a column, as down the left edge from the top, works as well. Each
// button shows, as help, the string named after its icon with "Help" added.
//
// The row packs its buttons closer on small screens, so all of them always fit (see widgets/stack.hpp). Most
// buttons open a menu (see tool_menus.hpp): in a row above a row's button, in a column to the right of a
// column's. One menu is open at a time, pressing its button again closes it, and pressing another button opens
// that one's instead. Picking an item leaves the menu open. An item with a smaller menu of its own (tool_submenu)
// opens it a step further out, the same way round, instead of being picked, and closes it when pressed again.
// The owner hears of an item picked through take_item(), and decides what it does; a button without a menu runs
// the action the layout file gives it.
//
// shortcut: menus open upwards from a row and to the right of a column, whatever edge the stack is anchored to;
// turn them the other way round when a row along the top or a column down the right edge is wanted.
#pragma once

#include "core/types.hpp"
#include "ui/string_table.hpp"
#include "ui/widgets/button.hpp"
#include "ui/widgets/stack.hpp"
#include "units/units.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rct3::ui::screens::park_view
{

    enum class ToolItem : u8;

    enum class ParkTool : u8
    {
        Delete,
        Land,
        Paths,
        Scenery,
        Shops,
        Rides,
        Management,
        Leave, ///< Quit to the main menu, or back to the career screen in a career
        Files,
        View,
        Map,
    };
    inline constexpr usize kParkToolCount = 11;
    /// What each tool is called in a layout file and in widget paths, in the order of ParkTool.
    inline constexpr std::array<std::string_view, kParkToolCount> kParkToolNames = { "Delete", "Land", "Paths", "Scenery", "Shops", "Rides", "Management", "Leave", "Files", "View", "Map" };

    /// The screen edge the row lies along, for what must keep clear of it and its menus.
    enum class ToolRowEdge : u8
    {
        Bottom, ///< A row; menus open above
        Left,   ///< A column; menus open in columns to the right
    };

    struct ToolRowStyle
    {
        std::string career_leave_icon;  ///< The leave button's icon in a career
        units::Pixels swell { 2 };      ///< A button grows by under the pointer (ours)
        std::string item_face;          ///< Behind each menu item's icon
        units::Pixels item_swell { 6 }; ///< A menu item grows by under the pointer
    };

    namespace tool_row
    {
        inline constexpr f32 kMargin = 8;      ///< From the screen's edge the row lies along, and the least from the others
        inline constexpr f32 kButtonSize = 40; ///< The size a button's icon is drawn whole at
        inline constexpr f32 kItemWidth = 32;  ///< Of a menu item's face
        inline constexpr f32 kItemHeight = 33;
        inline constexpr f32 kItemStep = 40; ///< From one menu item to the next
        inline constexpr f32 kItemGap = 7;   ///< Between the tool button and its menu's nearest item
        inline constexpr f32 kItemIconScale = 0.7f;
    } // namespace tool_row

    class ToolRow : public widgets::Stack
    {
    public:
        /// `row`: the layout file's "park.tool_row" as built, one that check_layout() passes. The row takes its
        /// buttons.
        ToolRow(std::string name, ToolRowStyle style, std::unique_ptr<Widget> row, const StringTable* strings);

        /// In a career the leave button goes back to the career screen instead of the main menu.
        void set_career(bool career);

        [[nodiscard]] widgets::Button& button(ParkTool tool) const
        {
            return *buttons_.at(static_cast<usize>(tool));
        }
        /// The item picked from a menu since the last call.
        [[nodiscard]] std::optional<ToolItem> take_item()
        {
            return std::exchange(picked_, std::nullopt);
        }
        /// The tool whose menu is open, if any.
        [[nodiscard]] std::optional<ParkTool> open_menu() const
        {
            return open_;
        }
        void close_menu();
        [[nodiscard]] ToolRowEdge edge() const
        {
            return direction == widgets::StackDirection::Column ? ToolRowEdge::Left : ToolRowEdge::Bottom;
        }
        [[nodiscard]] widgets::Button& item(ToolItem item) const;
        /// Whether `item` can be picked; one that cannot is shown faded.
        void set_available(ToolItem item, bool available);
        /// Whether what the switch `item` controls is shown. Picking a switch turns it over.
        [[nodiscard]] bool switched_on(ToolItem item) const;
        void set_switch(ToolItem item, bool shown);

        void update(const UpdateContext& context) override;

    private:
        struct MenuItem
        {
            ToolItem item;
            widgets::Button* button = nullptr;
            ParkTool tool;
            bool on = false;                   ///< Switches only
            std::optional<ToolItem> under { }; ///< The item whose smaller menu it is in
            f32 along = 0;                     ///< Where it was last placed: from the screen's left along the bottom, from its top on the left edge
            f32 across = 0;                    ///< And in from the tool row's edge
        };

        void place_menu(ParkTool tool);
        void place_submenu(ToolItem item);
        void show_placed(MenuItem* item);
        void show_switch(MenuItem* item);
        [[nodiscard]] MenuItem& find(ToolItem item);
        [[nodiscard]] const MenuItem& find(ToolItem item) const;

        ToolRowStyle style_;
        std::string leave_icon_; ///< The leave button's outside a career
        const StringTable& strings_;
        std::array<widgets::Button*, kParkToolCount> buttons_ { };
        std::vector<MenuItem> items_;
        std::optional<ParkTool> open_;
        std::optional<ToolItem> sub_open_;
        std::optional<ToolItem> picked_;
        std::optional<Rect> placed_for_ { }; ///< Where the row was when its buttons were last placed; none before the first time
    };

} // namespace rct3::ui::screens::park_view
