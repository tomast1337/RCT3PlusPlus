// SPDX-License-Identifier: GPL-3.0-or-later
//
// The row of large buttons of the park view. Where it lies and the order of its buttons are data
// (ToolRowLayout, from ui/layout.hpp): in the middle of the bottom edge, or down the left edge from the top as
// the game stacks them, and it stays there as the window changes size. Built in, from the left: delete, land,
// paths, scenery, shops, rides and park management, then after half a step's gap the button to leave, files
// and options, the view controls and the maps. Each shows its icon and, as help, the string named after the
// icon with "Help" added.
//
// The row keeps a fixed step between buttons and packs them closer on small screens, so all of them always
// fit. Most buttons open a menu in a row above them, or in a column to their right on the left edge (see
// tool_menus.hpp): one menu is open at a time, pressing its button again closes it, and pressing another button
// opens that one's instead. Picking an item leaves the menu open. An item with a smaller menu of its own
// (tool_submenu) opens it in a row above itself, or in a column to its right on the left edge, instead of being
// picked, and closes it when pressed again. The owner hears of a press of a button without a menu through take_pressed(), of an item
// picked through take_item(), and decides what they do.
#pragma once

#include "core/types.hpp"
#include "ui/string_table.hpp"
#include "ui/widgets/button.hpp"
#include "units/units.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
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

    enum class ToolRowEdge : u8
    {
        Bottom, ///< A row in the middle of the bottom edge; menus open above
        Left,   ///< A column down the left edge from the top; menus open in columns to the right
    };

    struct ToolRowLayout
    {
        ToolRowEdge edge = ToolRowEdge::Bottom;
        /// Every tool once, from the left or from the top.
        std::array<ParkTool, kParkToolCount> order = { ParkTool::Delete, ParkTool::Land, ParkTool::Paths, ParkTool::Scenery, ParkTool::Shops, ParkTool::Rides, ParkTool::Management, ParkTool::Leave, ParkTool::Files, ParkTool::View, ParkTool::Map };
        std::array<f32, kParkToolCount> gap_before { }; ///< Room before each button of `order`, in steps
    };

    struct ToolRowStyle
    {
        /// Each button's icon in the order of ParkTool; the leave button's is the one to the main menu.
        std::array<std::string, kParkToolCount> icons;
        std::string career_leave_icon;  ///< The leave button's icon in a career
        units::Pixels swell { 2 };      ///< A button grows by under the pointer (ours)
        std::string item_face;          ///< Behind each menu item's icon
        units::Pixels item_swell { 6 }; ///< A menu item grows by under the pointer
    };

    namespace tool_row
    {
        inline constexpr f32 kMargin = 8;      ///< From the screen's edge the row lies along, and the least from the others
        inline constexpr f32 kButtonSize = 40; ///< And the step between buttons on wide screens
        inline constexpr f32 kItemWidth = 32;  ///< Of a menu item's face
        inline constexpr f32 kItemHeight = 33;
        inline constexpr f32 kItemStep = 40; ///< From one menu item to the next
        inline constexpr f32 kItemGap = 7;   ///< Between the tool button and its menu's nearest item
        inline constexpr f32 kItemIconScale = 0.7f;
    } // namespace tool_row

    /// The step between buttons when the row has `room` units along its edge for `steps` steps, gaps counted.
    [[nodiscard]] f32 tool_row_step(f32 room, f32 steps);

    class ToolRow : public Widget
    {
    public:
        ToolRow(std::string name, ToolRowStyle style, const ToolRowLayout* layout, const StringTable* strings);

        /// In a career the leave button goes back to the career screen instead of the main menu.
        void set_career(bool career);

        [[nodiscard]] widgets::Button& button(ParkTool tool) const
        {
            return *buttons_.at(static_cast<usize>(tool));
        }
        [[nodiscard]] std::optional<ParkTool> take_pressed()
        {
            return std::exchange(pressed_, std::nullopt);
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
            return layout_.edge;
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

        void place();
        void place_menu(ParkTool tool);
        void place_submenu(ToolItem item);
        void show_placed(MenuItem* item);
        void show_switch(MenuItem* item);
        [[nodiscard]] MenuItem& find(ToolItem item);
        [[nodiscard]] const MenuItem& find(ToolItem item) const;

        ToolRowStyle style_;
        ToolRowLayout layout_;
        const StringTable& strings_;
        std::array<widgets::Button*, kParkToolCount> buttons_ { };
        std::vector<MenuItem> items_;
        std::optional<ParkTool> open_;
        std::optional<ToolItem> sub_open_;
        std::optional<ParkTool> pressed_;
        std::optional<ToolItem> picked_;
        std::optional<Rect> placed_for_ { }; ///< Where the row was when its buttons were last placed; none before the first time
    };

} // namespace rct3::ui::screens::park_view
