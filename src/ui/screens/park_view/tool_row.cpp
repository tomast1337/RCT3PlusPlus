// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/park_view/tool_row.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "ui/screens/park_view/tool_menus.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace rct3::ui::screens::park_view
{

    namespace
    {
        constexpr std::string_view kHelpSuffix = "Help"; ///< After an icon's name: its help string
        constexpr std::string_view kQuitHelp = "File_QuitHelp";
        constexpr std::string_view kCareerHelp = "File_CareerMapHelp";

        std::u16string help(const StringTable* strings, std::string_view icon)
        {
            return std::u16string(strings->get(std::format("{}{}", icon, kHelpSuffix)));
        }

        std::u16string help(const StringTable* strings, const ToolMenuItem* item)
        {
            return item->help.empty() ? help(strings, item->icon) : std::u16string(strings->get(item->help));
        }

        const ToolMenuItem& menu_entry(ParkTool tool, ToolItem item)
        {
            const auto menu = tool_menu(tool);
            return *std::ranges::find(menu, item, &ToolMenuItem::item);
        }
    } // namespace

    ToolRow::ToolRow(std::string name, ToolRowStyle style, std::unique_ptr<Widget> row, const StringTable* strings)
        : Stack(std::move(name))
        , style_(std::move(style))
        , strings_(*strings)
    {
        // The row itself is only a frame for its buttons: it covers the screen and lets the pointer through.
        placement = fill();
        take(static_cast<Stack*>(row.get()));
        // Each tool holds its button and its menu's items, named by their icons, so a widget path such as
        // "tools/View/Land_People" leads to the tool and to the item's line in its menu table. The tool is where
        // its button is; the items lie outside it.
        for (usize i = 0; i < buttons_.size(); ++i)
        {
            Widget& group = *core::as_pointer(Widget::find(kParkToolNames[i]));
            auto& b = static_cast<widgets::Button&>(*group.children().front());
            b.swell = style_.swell;
            b.tooltip = help(&strings_, b.icon);
            buttons_[i] = &b;
            const auto tool = static_cast<ParkTool>(i);
            for (const ToolMenuItem& entry : tool_menu(tool))
            {
                widgets::Button& item = group.add<widgets::Button>(std::string(entry.icon), style_.item_face, std::string(entry.icon));
                item.swell = style_.item_swell;
                item.icon_scale = tool_row::kItemIconScale;
                item.tooltip = help(&strings_, &entry);
                item.visible = false;
                items_.push_back({ entry.item, &item, tool, entry.shown });
                show_switch(&items_.back());
                for (const ToolMenuItem& sub : tool_submenu(entry.item))
                {
                    widgets::Button& below = group.add<widgets::Button>(std::string(sub.icon), style_.item_face, std::string(sub.icon));
                    below.swell = style_.item_swell;
                    below.icon_scale = tool_row::kItemIconScale;
                    below.tooltip = help(&strings_, &sub);
                    below.visible = false;
                    items_.push_back({ .item = sub.item, .button = &below, .tool = tool, .under = entry.item });
                }
            }
        }
        leave_icon_ = button(ParkTool::Leave).icon;
        set_career(false);
    }

    ToolRow::MenuItem& ToolRow::find(ToolItem item)
    {
        return *std::ranges::find(items_, item, &MenuItem::item);
    }

    const ToolRow::MenuItem& ToolRow::find(ToolItem item) const
    {
        return *std::ranges::find(items_, item, &MenuItem::item);
    }

    widgets::Button& ToolRow::item(ToolItem item) const
    {
        return *find(item).button;
    }

    void ToolRow::set_available(ToolItem item, bool available)
    {
        find(item).button->enabled = available;
    }

    bool ToolRow::switched_on(ToolItem item) const
    {
        return find(item).on;
    }

    void ToolRow::set_switch(ToolItem item, bool shown)
    {
        MenuItem& m = find(item);
        m.on = shown;
        show_switch(&m);
    }

    void ToolRow::show_switch(MenuItem* item)
    {
        if (!is_switch(item->item))
            return;
        const ToolMenuItem& entry = menu_entry(item->tool, item->item);
        item->button->icon = std::string(item->on ? entry.shown_icon : entry.icon);
        // A switch with one picture shows its state as a toggle does.
        item->button->toggle = entry.shown_icon == entry.icon;
        item->button->on = item->on;
    }

    void ToolRow::close_menu()
    {
        open_.reset();
        sub_open_.reset();
        for (MenuItem& m : items_)
            m.button->visible = false;
    }

    void ToolRow::place_menu(ParkTool tool)
    {
        // Along the bottom, a row centred over the button and kept on the screen; one too wide for it goes on in
        // another row above. On the left edge the same turned round: a column beside the button, going on in
        // another column to the right.
        // Where the tool is, in the row's own units.
        const Rect& under = button(tool).parent()->placement.offsets;
        f32 middle = (under.y0 + under.y1) / 2;
        f32 length = rect().height();
        f32 item_length = tool_row::kItemHeight;
        f32 first = under.x1 + tool_row::kItemGap;
        if (direction == widgets::StackDirection::Row)
        {
            middle = (under.x0 + under.x1) / 2;
            length = rect().width();
            item_length = tool_row::kItemWidth;
            first = rect().height() - under.y0 + tool_row::kItemGap;
        }
        const auto count = static_cast<usize>(std::ranges::count_if(items_, [&](const MenuItem& m) { return m.tool == tool && !m.under; }));
        const f32 room = length - 2 * tool_row::kMargin - (tool_row::kItemStep - item_length);
        const usize fit = std::max<usize>(1, static_cast<usize>(std::floor(room / tool_row::kItemStep)));
        usize i = 0;
        for (MenuItem& m : items_)
        {
            if (m.tool != tool || m.under)
                continue;
            const usize line = i / fit;
            const usize in_line = std::min(fit, count - line * fit);
            const f32 span = tool_row::kItemStep * static_cast<f32>(in_line - 1) + item_length;
            const f32 start = std::clamp(middle - span / 2, tool_row::kMargin, std::max(tool_row::kMargin, length - tool_row::kMargin - span));
            m.along = std::floor(start + tool_row::kItemStep * static_cast<f32>(i % fit));
            m.across = first + tool_row::kItemStep * static_cast<f32>(line);
            show_placed(&m);
            ++i;
        }
    }

    void ToolRow::place_submenu(ToolItem item)
    {
        // Centred on the item and kept on the screen, a step further from the tool row's edge.
        const MenuItem& over = find(item);
        f32 length = rect().height();
        f32 item_length = tool_row::kItemHeight;
        if (direction == widgets::StackDirection::Row)
        {
            length = rect().width();
            item_length = tool_row::kItemWidth;
        }
        const f32 middle = over.along + item_length / 2;
        const auto count = static_cast<usize>(std::ranges::count(items_, std::optional(item), &MenuItem::under));
        const f32 span = tool_row::kItemStep * static_cast<f32>(count - 1) + item_length;
        const f32 start = std::clamp(middle - span / 2, tool_row::kMargin, std::max(tool_row::kMargin, length - tool_row::kMargin - span));
        usize i = 0;
        for (MenuItem& m : items_)
        {
            if (m.under != item)
                continue;
            m.along = std::floor(start + tool_row::kItemStep * static_cast<f32>(i++));
            m.across = over.across + tool_row::kItemStep;
            show_placed(&m);
        }
    }

    void ToolRow::show_placed(MenuItem* item)
    {
        // An item lies in its tool, which is where the tool's button is.
        const Rect& tool = item->button->parent()->placement.offsets;
        f32 x = item->across;
        f32 y = item->along;
        if (direction == widgets::StackDirection::Row)
        {
            x = item->along;
            y = rect().height() - item->across - tool_row::kItemHeight;
        }
        item->button->placement = top_left(x - tool.x0, y - tool.y0, tool_row::kItemWidth, tool_row::kItemHeight);
        item->button->visible = true;
    }

    void ToolRow::set_career(bool career)
    {
        widgets::Button& leave = button(ParkTool::Leave);
        leave.icon = career ? style_.career_leave_icon : leave_icon_;
        leave.tooltip = strings_.get(career ? kCareerHelp : kQuitHelp);
    }

    void ToolRow::update(const UpdateContext&)
    {
        if (rect() != placed_for_)
        {
            arrange({ rect().width(), rect().height() });
            for (widgets::Button* b : buttons_)
                b->icon_scale = b->parent()->placement.offsets.width() / tool_row::kButtonSize;
            placed_for_ = rect();
            if (open_)
                place_menu(*open_);
            if (sub_open_)
                place_submenu(*sub_open_);
        }
        for (usize i = 0; i < buttons_.size(); ++i)
        {
            if (!buttons_[i]->take_click())
                continue;
            const auto tool = static_cast<ParkTool>(i);
            // A button without a menu runs its action, which its click noted (ui/actions.hpp).
            if (tool_menu(tool).empty())
                continue;
            const bool again = open_ == tool;
            close_menu();
            if (!again)
            {
                open_ = tool;
                place_menu(tool);
            }
        }
        for (MenuItem& m : items_)
        {
            if (!m.button->take_click())
                continue;
            if (!tool_submenu(m.item).empty())
            {
                const bool again = sub_open_ == m.item;
                for (MenuItem& sub : items_)
                    if (sub.under)
                        sub.button->visible = false;
                sub_open_.reset();
                if (!again)
                {
                    sub_open_ = m.item;
                    place_submenu(m.item);
                }
                continue;
            }
            if (is_switch(m.item))
            {
                m.on = !m.on;
                show_switch(&m);
            }
            picked_ = m.item;
        }
    }

} // namespace rct3::ui::screens::park_view
