// SPDX-License-Identifier: GPL-3.0-or-later
//
// How loud a piece of music is over its length, as the MixMaster draws it behind a display's timeline so the player
// can set shots on its beats: the loudest sample, of any channel, in each short step of time.
#pragma once

#include "core/types.hpp"
#include "units/units.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace rct3::audio
{

    struct Waveform
    {
        units::Seconds step { 0.05f }; ///< Of music to each peak
        std::vector<f32> peaks { };    ///< 0 to 1, from the start
        usize frames = 0;              ///< Taken in so far, to go on from
    };

    /// Takes in `samples`, `channels` interleaved, at `rate` frames a second, after those taken in before.
    void add_to_waveform(Waveform* wave, std::span<const f32> samples, u16 channels, u32 rate);

    /// The waveform of the music file `file`, in steps of `step`.
    [[nodiscard]] std::expected<Waveform, std::string> read_waveform(const std::filesystem::path* file, units::Seconds step);

} // namespace rct3::audio
