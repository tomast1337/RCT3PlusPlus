// SPDX-License-Identifier: GPL-3.0-or-later
//
// The things stalls sell and guests carry, as a stall's menu shows them: each one's name, picture and the
// extras it can take, read from the carried items' overlays.
#pragma once

#include "core/types.hpp"
#include "ovl/overlay.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace rct3::park
{

    /// A carried item or an extra.
    struct CarriedKind
    {
        std::string symbol { };              ///< With its tag, as `Burger:cid` or `Ketchup:ced`
        std::string name_text { };           ///< Key of its name among the game's texts
        std::string icon { };                ///< Skin
        std::vector<std::string> extras { }; ///< Of an item, with their tags, in its own order
        bool paintable = false;              ///< Of an item, whether it takes the player's colours
        /// How much it feeds, quenches and sickens; of an extra, what it adds to an item's at the usual amount.
        std::array<f32, 3> effects { };
        i64 cost = 0;                 ///< In hundredths, to the stall: of an item each one sold, of an extra each one it goes on
        std::array<i64, 3> worth { }; ///< Of an item, most a guest pays for it, mild, cold and hot; in hundredths
        bool empty = false;           ///< Of an item, what is left once eaten or drunk: a wrapper, a cup
        bool map = false;             ///< Of an item, a park map
        bool sun_cream = false;       ///< Of an item, sun cream, whose third effect is its protection factor
        bool balloon = false;         ///< Of an item, a balloon, held on a string and let go of now and then
    };

    struct CarriedKinds
    {
        std::vector<CarriedKind> items { };
        std::vector<CarriedKind> extras { };
    };

    void add_carried_kinds(const ovl::Overlay* overlay, CarriedKinds* kinds);

    /// Every overlay of carried items in `folder`, the common files only.
    [[nodiscard]] std::vector<std::filesystem::path> carried_overlays(const std::filesystem::path* folder);

} // namespace rct3::park
