// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/park_view/tool_menus.hpp"

#include <algorithm>
#include <format>

namespace rct3::ui::screens::park_view
{

    namespace
    {
        enum class MenuDepth : u8
        {
            Top,
            Sub,
        };

        // `list`'s items into `menu`, each ticked off in `seen`; the first thing wrong, or nothing.
        std::string read_menu(const config::Json* list, std::string_view path, MenuDepth depth, std::vector<ToolMenuItem>* menu, std::array<bool, kToolItemNames.size()>* seen)
        {
            if (!list->is_array())
                return std::format("{}: menu is not a list", path);
            for (const config::Json& entry : *list)
            {
                if (!entry.is_object())
                    return std::format("{}: a menu item is not a group of settings", path);
                ToolMenuItem item;
                std::string name;
                for (const auto& [setting, value] : entry.items())
                {
                    std::string* text = nullptr;
                    if (setting == "item")
                        text = &name;
                    else if (setting == "icon")
                        text = &item.icon;
                    else if (setting == "shown_icon")
                        text = &item.shown_icon;
                    else if (setting == "help")
                        text = &item.help;
                    if (text)
                    {
                        if (!value.is_string())
                            return std::format("{}: a menu item's {} is not text", path, setting);
                        *text = value.get<std::string>();
                    }
                    else if (setting == "shown")
                    {
                        if (!value.is_boolean())
                            return std::format("{}: a menu item's shown is not true or false", path);
                        item.shown = value.get<bool>();
                    }
                    else if (setting != "menu" && setting != "about")
                        return std::format("{}: a menu item has no setting named {}", path, setting);
                }
                const auto known = std::ranges::find(kToolItemNames, name);
                if (known == kToolItemNames.end())
                    return std::format("{}: no menu item named \"{}\"", path, name);
                const auto index = static_cast<usize>(known - kToolItemNames.begin());
                if ((*seen)[index])
                    return std::format("{}: the menu item {} is there twice", path, name);
                (*seen)[index] = true;
                item.item = static_cast<ToolItem>(index);
                if (item.icon.empty())
                    return std::format("{}: the menu item {} has no icon", path, name);
                if (is_switch(item.item) && item.shown_icon.empty())
                    item.shown_icon = item.icon;
                if (const auto below = entry.find("menu"); below != entry.end())
                {
                    // The tool row shows one level of menus below its own; a deeper item could never be found.
                    if (depth == MenuDepth::Sub)
                        return std::format("{}: the menu item {} is in a menu's menu, which holds no menu", path, name);
                    if (std::string problem = read_menu(&*below, std::format("{}/{}", path, name), MenuDepth::Sub, &item.menu, seen); !problem.empty())
                        return problem;
                }
                menu->push_back(std::move(item));
            }
            return { };
        }
    } // namespace

    std::expected<ToolMenus, std::string> read_tool_menus(const InterfaceLayout* layout)
    {
        ToolMenus menus;
        std::array<bool, kToolItemNames.size()> seen { };
        const auto row = layout->parts.find(std::string(kToolRowPart));
        if (!layout->parts.is_object() || row == layout->parts.end() || !row->is_object())
            return std::unexpected(std::format("no part named {}", kToolRowPart));
        const auto templates = layout->parts.find("templates");
        if (const auto children = row->find("children"); children != row->end() && children->is_array())
        {
            for (const config::Json& child : *children)
            {
                if (!child.is_object())
                    continue;
                const auto name = child.find("name");
                if (name == child.end() || !name->is_string())
                    continue;
                const auto tool = std::ranges::find(kParkToolNames, name->get_ref<const std::string&>());
                if (tool == kParkToolNames.end())
                    continue;
                // The node's own menu, or its template's.
                const config::Json* menu = nullptr;
                if (const auto own = child.find("menu"); own != child.end())
                    menu = &*own;
                else if (const auto use = child.find("use"); use != child.end() && use->is_string() && templates != layout->parts.end() && templates->is_object())
                {
                    if (const auto held = templates->find(use->get_ref<const std::string&>()); held != templates->end() && held->is_object() && held->contains("menu"))
                        menu = &(*held)["menu"];
                }
                if (menu == nullptr)
                    continue;
                if (std::string problem = read_menu(menu, std::format("{}/{}", kToolRowPart, *tool), MenuDepth::Top, &menus.of_tool[static_cast<usize>(tool - kParkToolNames.begin())], &seen); !problem.empty())
                    return std::unexpected(problem);
            }
        }
        if (const auto missing = std::ranges::find(seen, false); missing != seen.end())
            return std::unexpected(std::format("{} leaves out the menu item {}", kToolRowPart, kToolItemNames[static_cast<usize>(missing - seen.begin())]));
        return menus;
    }

    bool is_switch(ToolItem item)
    {
        return item >= ToolItem::AnimalTiles;
    }

} // namespace rct3::ui::screens::park_view
