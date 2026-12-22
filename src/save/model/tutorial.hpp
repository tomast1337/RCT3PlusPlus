// SPDX-License-Identifier: GPL-3.0-or-later
//
// The script of a tutorial park: one Tutorial object naming the tutorial and listing its steps. Each step
// has a title and text in English, where the window sits and how wide it is, and the triggers that end it;
// a step without triggers waits for the player to continue. The game shows the language's own text where
// it has one, under keys built from the tutorial's name and the step's number.
//
// Controls are named by the game's own interface paths, as the park stores them: a trigger's target, the
// controls a step leaves usable (the rest of the interface is shut while it shows) and the one it makes
// flash. A path names a control by its start, so a short one covers everything named like it. A trigger
// fires when what it names opens, closes or is pressed, when anything is placed, or, checked only as the
// step starts, when what it names is already open. A step may ask for its trigger more than once, keep its
// window above the others, put the camera back to its usual view, or mark the tiles where the first piece
// of track goes.
#pragma once

#include "core/types.hpp"
#include "save/save_file.hpp"
#include "save/value.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace rct3::save::model
{

    /// What makes a trigger fire, by the number the park stores.
    enum class TutorialTriggerKind : u8
    {
        Unknown,      ///< A number with no known meaning; never fires
        Opened,       ///< What it names opens
        Closed,       ///< What it names closes
        Pressed,      ///< What it names is pressed
        Placed,       ///< Anything is placed; the name is not looked at
        AlreadyShown, ///< Checked as the step starts: what it names is already open
    };

    struct TutorialTrigger
    {
        TutorialTriggerKind kind = TutorialTriggerKind::Unknown;
        std::string target; ///< The game's path of the control, matched by its start
    };

    /// A control the step leaves usable.
    struct TutorialAllowed
    {
        std::string target;         ///< The game's path of the control, matched by its start
        bool marked = false;        ///< Stored as highlighted
        bool with_children = false; ///< Stored as covering what the control holds
    };

    /// Tiles, inclusive, where the step lets the first piece of track go.
    struct TutorialTrackTiles
    {
        i32 x0 = 0;
        i32 y0 = 0;
        i32 x1 = 0;
        i32 y1 = 0;

        bool operator==(const TutorialTrackTiles&) const = default;
    };

    struct TutorialStep
    {
        std::string title;
        std::string text;
        std::vector<TutorialTrigger> triggers; ///< What ends the step; none waits for the player
        std::vector<TutorialAllowed> allowed;  ///< Usable while it shows; none shuts the whole interface
        std::string flashing;                  ///< The game's path of a control that flashes, empty for none
        u32 repeats = 0;                       ///< Times a trigger must fire beyond the first
        bool on_top = false;                   ///< Its window stays above the others
        bool normal_camera = false;            ///< Starts by putting the camera back to its usual view
        std::optional<TutorialTrackTiles> track_tiles;
        i32 window_position = 0; ///< Where its window sits, as stored
        i32 window_width = 0;    ///< In interface units, 0 when not stored
    };

    struct TutorialScript
    {
        std::string name; ///< Builds the keys of the steps' text in the language
        std::string title;
        std::vector<TutorialAllowed> allowed; ///< Usable in every step, beside each step's own
        std::vector<TutorialStep> steps;
    };

    /// The tutorial in a decoded Tutorial object.
    [[nodiscard]] TutorialScript tutorial_from(const DecodedObject* object);

    /// The save's tutorial, if it has one: the first Tutorial object.
    [[nodiscard]] std::expected<std::optional<TutorialScript>, Error> load_tutorial(const SaveFile* file);

} // namespace rct3::save::model
