// SPDX-License-Identifier: GPL-3.0-or-later
//
// The MixMaster in a played park: the windows the player makes and changes the park's firework displays in
// (ui/screens/mixmaster/sequencer.hpp). The fireworks item of the scenery menu opens the Displays window with the
// launchers' list; there a display is added, removed, given its music, and opened in the sequencer. The sequencer
// edits the display in place, among the park's own (scene/park/fireworks.hpp), and plays it from its marker as the
// park would.
//
// A new shot fires from no base until the player ties it to one: with the shot picked in the sequencer, a click on
// a launcher in the park ties the shot to it.
#pragma once

#include "audio/waveform.hpp"
#include "core/types.hpp"

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace rct3::ui
{
    struct InterfaceAssets;
} // namespace rct3::ui

namespace rct3::scene::park
{

    struct ParkScene;

    struct ParkMixMaster
    {
        std::optional<usize> editing;                              ///< The display open in the sequencer, in the park's displays
        std::array<std::vector<std::filesystem::path>, 3> effects; ///< The effects to pick from, by particles::ShotKind
        bool effects_read = false;                                 ///< Once, as the palette first opens
        std::optional<f32> adding_at;                              ///< Seconds into the show of the lane clicked, while the palette is open
        i32 adding_lane = 0;
        audio::Waveform wave; ///< Of the music the display edited plays to
        std::string wave_of;  ///< That music's file
    };

    /// Opens the Displays window, when it is not open.
    void open_mixmaster(ParkScene* scene, const ui::InterfaceAssets* assets);

    /// Follows the MixMaster's windows: what the player asked of them since the last frame, and what they show.
    void update_mixmaster(ParkScene* scene, const ui::InterfaceAssets* assets);

    /// Whether object `object` is a launcher a click would tie the shot picked in the sequencer to.
    [[nodiscard]] bool launcher_to_tie(const ParkScene* scene, usize object);

    /// Ties the shot picked in the sequencer to the launcher placed as object `object`. False when no shot is
    /// picked or the object is no launcher, so the click goes on to what it would do otherwise.
    [[nodiscard]] bool tie_to_launcher(ParkScene* scene, usize object);

} // namespace rct3::scene::park
