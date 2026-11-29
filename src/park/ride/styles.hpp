// SPDX-License-Identifier: GPL-3.0-or-later
//
// The looks a ride's doors may take: each theme's overlay holds sets of an entrance and an exit, its rides taking the
// first, and the player may give a ride any of them.
#pragma once

#include "core/types.hpp"
#include "park/build_catalogue.hpp"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::park::ride
{

    /// A theme's entrance and exit: the scenery items, their pictures and the overlay that holds them.
    struct DoorStyle
    {
        std::string title;               ///< The theme's, as shown to the player; empty for one with none
        std::string symbol, exit_symbol; ///< The entrance and the exit
        std::string icon, exit_icon;
        std::string name_text, exit_name_text; ///< String keys
        std::string overlay;
    };

    /// Every set of doors among the build list's entrances and exits, in their order: each overlay's first entrance
    /// with its first exit, its second with its second, and so on. An entrance left without an exit makes none.
    [[nodiscard]] std::vector<DoorStyle> door_styles(std::span<const BuildItem> items);

    enum class DoorEnd : u8
    {
        Entrance, ///< DoorStyle::symbol
        Exit,
    };

    /// The place in `styles` of the one that gives `symbol` in `overlay`, in any case and either kind of slash, as
    /// its `end`; none when no theme gives it.
    [[nodiscard]] std::optional<usize> style_of(std::span<const DoorStyle> styles, std::string_view symbol, std::string_view overlay, DoorEnd end = DoorEnd::Entrance);

} // namespace rct3::park::ride
