// SPDX-License-Identifier: GPL-3.0-or-later
#include "audio/music_player.hpp"

#include "core/types.hpp"
#include "sine_wma.hpp"

#include <cmath>
#include <cstdint>
#include <doctest/doctest.h>
#include <filesystem>
#include <vector>

using namespace rct3::audio;
namespace fs = std::filesystem;

TEST_CASE("music plays round and round from its file")
{
    const rct3::test::SineWmaFile file("rct3pp_music.wma");
    const fs::path& path = file.path;

    auto engine = AudioEngine::create({ .backend = Backend::Offline, .sample_rate = 48000, .channels = 2 });
    REQUIRE(engine);
    auto music = MusicPlayer::start(&*engine, &path, 1.0f);
    REQUIRE(music);

    // Four times the file's length, a frame at a time.
    std::vector<f32> frame(2 * 800);
    f32 late_peak = 0;
    for (i32 i = 0; i < 60; ++i)
    {
        REQUIRE(music->update(&*engine));
        CHECK(engine->render(frame) == 800);
        if (i >= 50)
        {
            for (const f32 v : frame)
                late_peak = std::max(late_peak, std::abs(v));
        }
    }
    CHECK(music->playing(&*engine));
    CHECK(late_peak > 0.05f);

    CHECK(music->set_volume(&*engine, 0.5f));
    music->stop(&*engine);
    CHECK_FALSE(music->playing(&*engine));
    const auto missing = fs::temp_directory_path() / "rct3pp_no_music.wma";
    CHECK_FALSE(MusicPlayer::start(&*engine, &missing, 1.0f));

    // Once, as a movie's sound: over by four times the file's length.
    auto once = MusicPlayer::start(&*engine, &path, 1.0f, false);
    REQUIRE(once);
    for (i32 i = 0; i < 60; ++i)
    {
        REQUIRE(once->update(&*engine));
        (void)engine->render(frame);
    }
    CHECK_FALSE(once->playing(&*engine));
}
