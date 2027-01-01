// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where the controls a tutorial park names are in our interface. A park names each control by the game's
// own path for it, a long string that is only a key here: the table turns it into the path of our widget
// (from the desktop down), the park view itself, or both for a tool that works in the view while its panel
// shows. A control our interface does not have yet is not in the table.
//
// Some park paths name a kind of control wherever it is, or one of a row of them, so a key may stand for
// several widgets (each_control).
#pragma once

#include "core/types.hpp"

#include <optional>
#include <string_view>

namespace rct3::ui::screens::tutorial
{

    struct ControlPlace
    {
        std::string_view key;   ///< Of a widget; empty for the park view alone
        bool park_view = false; ///< Pressing the park itself is part of it
        /// The control is part of the window the key names, drawn by it, such as the round view of the info
        /// panel. A window's own frame is never shut, so allowing it leaves what the window holds shut.
        bool frame_only = false;
    };

    /// Whether a widget named `name` fits one segment of a key: the same name, or with a `*` in the segment
    /// standing for any run of letters there.
    [[nodiscard]] bool name_fits(std::string_view segment, std::string_view name);

    /// Calls `f` with each widget below `root` that `key` names. A key is a path of names as Widget::find
    /// follows; a segment may hold one `*` (see name_fits), and a segment `**` stands for any number of levels,
    /// for a control the park names by its kind wherever it is, such as a scroll bar. Keys joined by `|` name
    /// the widgets of each, for a part of the park that stands for different widgets of ours by what it holds.
    template<typename W, typename F> void each_control(W& root, std::string_view key, F&& f)
    {
        if (const usize bar = key.find('|'); bar != std::string_view::npos)
        {
            each_control(root, key.substr(0, bar), f);
            each_control(root, key.substr(bar + 1), f);
            return;
        }
        if (key.empty())
        {
            f(root);
            return;
        }
        const usize slash = key.find('/');
        const std::string_view head = key.substr(0, slash);
        const std::string_view rest = slash == std::string_view::npos ? std::string_view { } : key.substr(slash + 1);
        if (head == "**")
        {
            each_control(root, rest, f);
            for (const auto& c : root.children())
                each_control(static_cast<W&>(*c), key, f);
            return;
        }
        for (const auto& c : root.children())
        {
            if (name_fits(head, c->name()))
                each_control(static_cast<W&>(*c), rest, f);
        }
    }

    /// Our place for the control the park names `game_path`, if we have one.
    [[nodiscard]] std::optional<ControlPlace> control_place(std::string_view game_path);

} // namespace rct3::ui::screens::tutorial
