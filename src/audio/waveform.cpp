// SPDX-License-Identifier: GPL-3.0-or-later
#include "audio/waveform.hpp"

#include "audio/wma/stream.hpp"

#include <algorithm>
#include <cmath>

namespace rct3::audio
{

    void add_to_waveform(Waveform* wave, std::span<const f32> samples, u16 channels, u32 rate)
    {
        if (channels == 0 || rate == 0)
            return;
        const usize per_peak = std::max<usize>(1, static_cast<usize>(std::lround(wave->step.value * static_cast<f32>(rate))));
        for (usize frame = 0; (frame + 1) * channels <= samples.size(); ++frame, ++wave->frames)
        {
            const usize peak = wave->frames / per_peak;
            if (peak >= wave->peaks.size())
                wave->peaks.resize(peak + 1, 0.0f);
            for (usize c = 0; c < channels; ++c)
                wave->peaks[peak] = std::max(wave->peaks[peak], std::min(std::abs(samples[frame * channels + c]), 1.0f));
        }
    }

    std::expected<Waveform, std::string> read_waveform(const std::filesystem::path* file, units::Seconds step)
    {
        auto stream = wma::WmaStream::open(file);
        if (!stream)
            return std::unexpected(stream.error());
        Waveform wave { .step = step };
        constexpr usize kChunkFrames = 16384;
        std::vector<f32> chunk(kChunkFrames * stream->channels());
        while (true)
        {
            const auto read = stream->read(chunk);
            if (!read)
                return std::unexpected(read.error());
            if (*read == 0)
                break;
            add_to_waveform(&wave, std::span(chunk).first(*read * stream->channels()), stream->channels(), stream->sample_rate());
        }
        return wave;
    }

} // namespace rct3::audio
