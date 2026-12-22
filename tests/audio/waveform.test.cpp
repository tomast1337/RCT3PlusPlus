// SPDX-License-Identifier: GPL-3.0-or-later
#include "audio/waveform.hpp"

#include "core/types.hpp"

#include <doctest/doctest.h>
#include <vector>

using namespace rct3;

TEST_CASE("a waveform keeps the loudest sample of any channel in each step, across pieces taken in apart")
{
    audio::Waveform wave { .step = units::Seconds { 0.5f } };
    // Two channels at 4 frames a second: two frames to a step.
    const std::vector<f32> first { 0.1f, -0.2f, 0.3f, 0.0f, -0.9f, 0.4f };
    const std::vector<f32> second { 0.0f, 0.2f, 2.0f, 0.0f };
    audio::add_to_waveform(&wave, first, 2, 4);
    audio::add_to_waveform(&wave, second, 2, 4);
    REQUIRE(wave.peaks.size() == 3);
    CHECK(wave.peaks[0] == doctest::Approx(0.3f));
    CHECK(wave.peaks[1] == doctest::Approx(0.9f));
    CHECK(wave.peaks[2] == doctest::Approx(1.0f)); // Clipped to full
    CHECK(wave.frames == 5);
}

TEST_CASE("a waveform ignores a frame cut short and music with no channels")
{
    audio::Waveform wave { .step = units::Seconds { 1 } };
    audio::add_to_waveform(&wave, std::vector<f32> { 0.5f, 0.5f, 0.7f }, 2, 1);
    CHECK(wave.frames == 1);
    audio::add_to_waveform(&wave, std::vector<f32> { 0.5f }, 0, 1);
    CHECK(wave.frames == 1);
}
