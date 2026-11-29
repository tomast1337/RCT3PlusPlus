// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/ride/styles.hpp"

#include "park/item_category.hpp"
#include "strings/ascii.hpp"

#include <algorithm>
#include <ranges>
#include <utility>

namespace rct3::park::ride
{

    namespace
    {
        /// Overlays are kept with either kind of slash.
        bool same_overlay(std::string_view a, std::string_view b)
        {
            return std::ranges::equal(a, b, [](char x, char y) { return strings::ascii_lower(x == '\\' ? '/' : x) == strings::ascii_lower(y == '\\' ? '/' : y); });
        }

    } // namespace

    std::vector<DoorStyle> door_styles(std::span<const BuildItem> items)
    {
        std::vector<DoorStyle> doors;
        const auto door = [](const BuildItem& i, ItemCategory end) { return i.list == BuildList::RideDoors && i.type == std::to_underlying(end); };
        for (usize at = 0; at < items.size(); ++at)
        {
            const BuildItem& entrance = items[at];
            if (!door(entrance, ItemCategory::RideEntrance))
                continue;
            // Its place among its overlay's entrances finds its exit among the exits.
            const auto in_overlay = [&](const BuildItem& i) { return same_overlay(i.overlay, entrance.overlay); };
            const auto before = std::ranges::count_if(items.first(at), [&](const BuildItem& i) { return door(i, ItemCategory::RideEntrance) && in_overlay(i); });
            auto exits = items | std::views::filter([&](const BuildItem& i) { return door(i, ItemCategory::RideExit) && in_overlay(i); }) | std::views::drop(before);
            if (exits.empty())
                continue;
            const BuildItem& exit = exits.front();
            doors.push_back({ .title = entrance.style_title, .symbol = entrance.symbol, .exit_symbol = exit.symbol, .icon = entrance.icon, .exit_icon = exit.icon, .name_text = entrance.name_text, .exit_name_text = exit.name_text, .overlay = entrance.overlay });
        }
        return doors;
    }

    std::optional<usize> style_of(std::span<const DoorStyle> styles, std::string_view symbol, std::string_view overlay, DoorEnd end)
    {
        const auto found = std::ranges::find_if(styles, [&](const DoorStyle& s) { return strings::equals_ignoring_case(end == DoorEnd::Exit ? s.exit_symbol : s.symbol, symbol) && same_overlay(s.overlay, overlay); });
        return found == styles.end() ? std::nullopt : std::optional { static_cast<usize>(found - styles.begin()) };
    }

} // namespace rct3::park::ride
