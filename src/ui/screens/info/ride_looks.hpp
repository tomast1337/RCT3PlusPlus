// SPDX-License-Identifier: GPL-3.0-or-later
//
// The strip of the bottom-left round panel that gives a ride's fence, entrance or exit another look, opened from the
// ride window's buttons: the looks offered as round buttons in rows, the one the ride has held down. A press on one
// gives it to the ride at once. The panel's disc shows the look slowly turning; its tabs go back to the ride's
// window, paint the fence and set how the ground is levelled for what is placed next.
#pragma once

#include "core/types.hpp"
#include "ui/screens/info/panel.hpp"

#include <optional>
#include <span>
#include <string>

namespace rct3::ui::screens::info
{

    /// A look offered: its picture and, under the pointer, its name.
    struct LookTile
    {
        std::string icon;
        std::u16string name;
        std::string key; ///< Its button's name; the icon's when empty
    };

    inline constexpr usize kLooksPerRow = 10;
    inline constexpr f32 kLookSize = info_panel::kTabGrown; ///< A look's button: as big as a ring tab under the pointer

    /// The looks as an untitled page, each named only under the pointer: rows of kLooksPerRow buttons filling it,
    /// each control's id its place in `tiles`, the `picked` one held down.
    [[nodiscard]] InfoPage looks_page(std::span<const LookTile> tiles, std::optional<usize> picked);

} // namespace rct3::ui::screens::info
