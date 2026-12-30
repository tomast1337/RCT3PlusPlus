// SPDX-License-Identifier: GPL-3.0-or-later
//
// The large buttons of the park view's tool row, by what each is for.
#pragma once

#include "core/types.hpp"

#include <array>
#include <string_view>

namespace rct3::ui::screens::park_view
{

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

} // namespace rct3::ui::screens::park_view
