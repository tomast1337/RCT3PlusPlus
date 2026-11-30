// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sound items: an 80-byte descriptor holding the PCM format and a pointer to the samples.
#pragma once

#include "core/types.hpp"
#include "ovl/overlay.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace rct3::ovl
{

    /// Size of a sound descriptor in the file.
    inline constexpr usize kSoundDescriptorSize = 80;

    /// The descriptor, in a data block behind a pointer symbol, read into the fields below:
    ///
    ///   offset  type  field
    ///   0       u16   format_tag
    ///   2       u16   channels
    ///   4       u32   sample_rate
    ///   8       u32   bytes_per_second
    ///   12      u16   block_align
    ///   14      u16   bits_per_sample
    ///   16      u32   not used by any reader we found, 0 in every file
    ///   20      u32   fade_in_curve
    ///   24      f32   fade_in_seconds
    ///   28      f32   rise_seconds
    ///   32      f32   peak_level
    ///   36      u32   decay_curve
    ///   40      f32   hold_seconds
    ///   44      u32   tail_curve
    ///   48      f32   fade_out_seconds
    ///   52      f32   near_distance
    ///   56      f32   far_distance
    ///   60      u32   loops, non-zero to loop
    ///   64      u32   data_address
    ///   68      u32   data_size
    ///
    /// All 587 sounds of a full install carry the same envelope and distances: fade in and fade out 0.05 s, rise
    /// 0.00004 s, peak level 1, hold 1.5 million s, near distance 2 and far distance 30. Only `loops` differs (129
    /// of 587 are set: engines, ambience, crowds). So only the fade times, the loop flag and the two distances
    /// were checked against data variation; the roles of the rise time, the peak level and the three curve words
    /// follow from how the engine's envelope steps through its phases, and the curve shapes are unconfirmed.
    struct SoundInfo
    {
        // Wave format. `format_tag` is 1 for uncompressed PCM.
        u16 format_tag = 0;
        u16 channels = 0;
        u32 sample_rate = 0;
        u32 bytes_per_second = 0;
        u16 block_align = 0;
        u16 bits_per_sample = 0;

        /// Volume envelope and distance fade. Times are in seconds, levels are fractions of full volume.
        /// The two curve fields choose how a ramp is shaped: 0 is the usual value in every file seen.
        u32 fade_in_curve = 0;    ///< 0 when the fade in is a plain ramp, anything else selects a curve
        f32 fade_in_seconds = 0;  ///< Time over which a started sound ramps up from silence
        f32 rise_seconds = 0;     ///< Time of the second ramp, up to `peak_level`
        f32 peak_level = 0;       ///< Volume the second ramp reaches, 1 in every file seen
        u32 decay_curve = 0;      ///< Curve of the ramp after the peak
        f32 hold_seconds = 0;     ///< Time spent at the peak before the tail ramp. Huge (1.5 million) in every file seen, i.e. until stopped
        u32 tail_curve = 0;       ///< Curve of the fade out
        f32 fade_out_seconds = 0; ///< Time over which a stopped sound ramps down to silence
        /// A positioned sound is at full volume within `near_distance` of the listener, fades out linearly
        /// to silence at `far_distance`. World units (metres). The result scales the item's own volume.
        f32 near_distance = 0;
        f32 far_distance = 0;
        bool loops = false; ///< Starts playback looping: the samples repeat until the sound is stopped. Else it plays once

        u32 data_address = 0; ///< Address of the samples in the shared address space
        u32 data_size = 0;    ///< Size of the samples in bytes
        /// The samples, or nothing when the data pointer does not resolve to `data_size` bytes of one block.
        std::optional<std::span<const std::byte>> samples;
    };

    struct SoundItem
    {
        std::string_view name;         ///< Symbol name without the tag
        std::optional<SoundInfo> info; ///< Nothing when the descriptor itself is unreadable
    };

    /// Sound items of one part of an overlay: pointer symbols tagged "snd".
    [[nodiscard]] std::vector<SoundItem> read_sounds(const Overlay& overlay, const Part& part);

} // namespace rct3::ovl
