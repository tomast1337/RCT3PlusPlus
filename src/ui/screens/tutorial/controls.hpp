// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where the controls a tutorial park names are in our interface. A park names each control by the game's
// own path for it, a long string that is only a key here: the table turns it into the path of our widget
// (as Widget::find reads it, from the desktop down), the park view itself, or both for a tool that works in
// the view while its panel shows. A control our interface does not have yet is not in the table.
#pragma once

#include <optional>
#include <string_view>

namespace rct3::ui::screens::tutorial
{

    struct ControlPlace
    {
        std::string_view key;   ///< Of a widget; empty for the park view alone
        bool park_view = false; ///< Pressing the park itself is part of it
    };

    /// Our place for the control the park names `game_path`, if we have one.
    [[nodiscard]] std::optional<ControlPlace> control_place(std::string_view game_path);

} // namespace rct3::ui::screens::tutorial
