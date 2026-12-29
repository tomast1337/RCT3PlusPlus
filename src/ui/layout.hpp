// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where the interface's parts lie, as data: assets/ui/layout.json holds the built-in arrangement, and a file of
// the same shape in the user's config folder changes the parts it names. What a part does stays in code; the
// file names widgets by the keys their paths use (ToolRow's "Delete", "Land", ...).
//
// shortcut: only the park view's tool row and the loading screen are laid out from the file; move the next
// screen over when its arrangement is wanted as data, one section of the file per screen.
#pragma once

#include "ui/screens/loading_screen.hpp"
#include "ui/screens/park_view/tool_row.hpp"

#include <expected>
#include <string>
#include <string_view>

namespace rct3::ui
{

    struct InterfaceLayout
    {
        screens::park_view::ToolRowLayout tool_row { };
        screens::loading_screen::Measures loading { };
    };

    /// What `json` names over `base`; an error when it is not a JSON object, names a part or a setting the layout
    /// lacks, or gives one a value it cannot take. The tool row's "edge" is "bottom" or "left"; its "buttons"
    /// lists every tool once by name, with "gap" for half a step of room before the next. The loading screen's
    /// measures are numbers, none below 0.
    [[nodiscard]] std::expected<InterfaceLayout, std::string> parse_layout(std::string_view json, InterfaceLayout base);

    /// The built-in arrangement (assets/ui/layout.json), read once.
    [[nodiscard]] const InterfaceLayout& builtin_layout();

} // namespace rct3::ui
