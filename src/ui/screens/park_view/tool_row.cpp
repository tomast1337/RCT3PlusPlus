// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/park_view/tool_row.hpp"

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

        constexpr f32 kSmallestStep = 16;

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

    f32 tool_row_step(f32 room, f32 steps)
    {
        return std::clamp((room - 2 * tool_row::kMargin) / steps, kSmallestStep, tool_row::kButtonSize);
    }

    ToolRow::ToolRow(std::string name, ToolRowStyle style, const ToolRowLayout* layout, const StringTable* strings)
        : Widget(std::move(name))
        , style_(std::move(style))
        , layout_(*layout)
        , strings_(*strings)
    {
        // The row itself is only a frame for its buttons: it covers the screen and lets the pointer through.
        placement = fill();
        // Each tool holds its button and its menu's items, named by their icons, so a widget path such as
        // "tools/View/Land_People" leads to the tool and to the item's line in its menu table.
        for (usize i = 0; i < buttons_.size(); ++i)
        {
            // Covers the row and lets the pointer through, as the row does.
            Widget& group = add<Widget>(std::string(kParkToolNames[i]));
            group.placement = fill();
            widgets::Button& b = group.add<widgets::Button>(style_.icons[i], std::string { }, style_.icons[i]);
            b.swell = style_.swell;
            b.tooltip = help(&strings_, style_.icons[i]);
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
        const bool along_bottom = layout_.edge == ToolRowEdge::Bottom;
        const Rect& under = button(tool).placement.offsets;
        const f32 step = under.x1 - under.x0;
        f32 middle = (under.y0 + under.y1) / 2;
        f32 length = rect().height();
        f32 item_length = tool_row::kItemHeight;
        if (along_bottom)
        {
            middle = (under.x0 + under.x1) / 2;
            length = rect().width();
            item_length = tool_row::kItemWidth;
        }
        const f32 first = tool_row::kMargin + step + tool_row::kItemGap;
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
        if (layout_.edge == ToolRowEdge::Bottom)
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
        if (layout_.edge == ToolRowEdge::Bottom)
            item->button->placement = bottom_left(item->along, item->across, tool_row::kItemWidth, tool_row::kItemHeight);
        else
            item->button->placement = top_left(item->across, item->along, tool_row::kItemWidth, tool_row::kItemHeight);
        item->button->visible = true;
    }

    void ToolRow::set_career(bool career)
    {
        widgets::Button& leave = button(ParkTool::Leave);
        leave.icon = career ? style_.career_leave_icon : style_.icons[static_cast<usize>(ParkTool::Leave)];
        leave.tooltip = strings_.get(career ? kCareerHelp : kQuitHelp);
    }

    void ToolRow::place()
    {
        const bool along_bottom = layout_.edge == ToolRowEdge::Bottom;
        f32 steps = static_cast<f32>(kParkToolCount);
        for (const f32 gap : layout_.gap_before)
            steps += gap;
        f32 room = rect().height();
        if (along_bottom)
            room = rect().width();
        const f32 step = tool_row_step(room, steps);
        f32 along = tool_row::kMargin;
        if (along_bottom)
            along = std::floor((room - step * steps) / 2);
        for (usize i = 0; i < layout_.order.size(); ++i)
        {
            along += layout_.gap_before[i] * step;
            widgets::Button& b = button(layout_.order[i]);
            if (along_bottom)
                b.placement = bottom_left(along, tool_row::kMargin, step, step);
            else
                b.placement = top_left(tool_row::kMargin, along, step, step);
            b.icon_scale = step / tool_row::kButtonSize;
            along += step;
        }
        placed_for_ = rect();
    }

    void ToolRow::update(const UpdateContext&)
    {
        if (rect() != placed_for_)
        {
            place();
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
            if (tool_menu(tool).empty())
            {
                pressed_ = tool;
                continue;
            }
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
