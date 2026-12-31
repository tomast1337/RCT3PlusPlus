// SPDX-License-Identifier: GPL-3.0-or-later
#include "audio/wma/stream.hpp"

#include "../sine_wma.hpp"
#include "core/types.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <doctest/doctest.h>
#include <filesystem>
#include <fstream>
#include <vector>

using namespace rct3::audio::wma;
namespace fs = std::filesystem;

namespace
{
    std::vector<f32> read_all(WmaStream* s)
    {
        std::vector<f32> all;
        std::vector<f32> chunk(1000 * s->channels());
        for (;;)
        {
            const auto n = s->read(chunk);
            REQUIRE(n);
            if (*n == 0)
                return all;
            all.insert(all.end(), chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(*n * s->channels()));
        }
    }
} // namespace

TEST_CASE("a WMA file decodes to its sound")
{
    const rct3::test::SineWmaFile file("rct3pp_sine.wma");
    const fs::path& path = file.path;
    auto s = WmaStream::open(&path);
    REQUIRE(s);
    CHECK(s->sample_rate() == 22050);
    CHECK(s->channels() == 2);
    const auto all = read_all(&*s);
    const usize frames = all.size() / 2;
    CHECK(frames >= 22050 / 5); // The encoder leaves out the last part frame
    CHECK(frames <= 22050 * 3 / 10);

    // A 1000 Hz sine: two zero crossings a period, in both channels alike, at the encoder's level.
    usize crossings = 0;
    f32 peak = 0;
    const usize from = 1000;
    const usize to = 5000;
    for (usize i = from; i < to; ++i)
    {
        crossings += (all[2 * i] < 0) != (all[2 * i + 2] < 0) ? 1 : 0;
        peak = std::max(peak, std::abs(all[2 * i]));
        CHECK(all[2 * i] == doctest::Approx(all[2 * i + 1]).epsilon(0.05));
    }
    const f64 expected = 2.0 * 1000 * static_cast<f64>(to - from) / 22050;
    CHECK(static_cast<f64>(crossings) == doctest::Approx(expected).epsilon(0.02));
    CHECK(peak > 0.05f);
    CHECK(peak < 0.2f);

    REQUIRE(s->rewind());
    CHECK(read_all(&*s) == all);
}

TEST_CASE("a cut short WMA file plays what it has")
{
    const rct3::test::SineWmaFile file("rct3pp_sine_cut.wma", rct3::test::kSineWma.size() - 600);
    const fs::path& path = file.path;
    auto s = WmaStream::open(&path);
    REQUIRE(s);
    const auto all = read_all(&*s);
    CHECK_FALSE(all.empty());
    CHECK(all.size() / 2 < 22050 / 4);
}

TEST_CASE("files that are not WMA are refused")
{
    const auto missing = fs::temp_directory_path() / "rct3pp_no_such_file.wma";
    CHECK_FALSE(WmaStream::open(&missing));
    const rct3::test::SineWmaFile file("rct3pp_not_wma.wma", 100);
    const fs::path& path = file.path;
    CHECK_FALSE(WmaStream::open(&path));
}

TEST_CASE("a WMA file with a sample rate below any WMA stream's is refused")
{
    // The sine's format (WMA 2, two channels, 22050 Hz) with the rate made 1 Hz and the bit rate as high as it goes.
    auto bytes = rct3::test::kSineWma;
    const std::array<u8, 8> format { 0x61, 0x01, 0x02, 0x00, 0x22, 0x56, 0x00, 0x00 };
    const auto at = std::ranges::search(bytes, format).begin();
    REQUIRE(at != bytes.end());
    std::ranges::copy(std::array<u8, 8> { 0x01, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x7F }, at + 4);
    const auto path = fs::temp_directory_path() / "rct3pp_wma_low_rate.wma";
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    CHECK_FALSE(WmaStream::open(&path));
    fs::remove(path);
}
