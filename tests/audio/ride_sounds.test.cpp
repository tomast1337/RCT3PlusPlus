// SPDX-License-Identifier: GPL-3.0-or-later
#include "audio/ride_sounds.hpp"

#include <doctest/doctest.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace rct3::audio;

TEST_CASE("a tracked ride's sound set is told by its folder, coasters sounding steel unless known otherwise")
{
    CHECK(track_sound_set("tracks\\coasters\\WoodenRC\\WoodenRC") == TrackSoundSet::Wood);
    CHECK(track_sound_set("tracks/coasters/InvertedRollerCoaster/InvertedRollerCoaster") == TrackSoundSet::Inverted);
    CHECK(track_sound_set("tracks\\coasters\\Giga\\Giga") == TrackSoundSet::Steel);
    CHECK(track_sound_set("tracks\\TrackedRides\\LogFlume\\LogFlume") == TrackSoundSet::Water);
    CHECK(track_sound_set("tracks\\TrackedRides\\Kart\\Kart") == TrackSoundSet::GoKart);
    CHECK(track_sound_set("tracks\\TrackedRides\\SuspendedMono\\SuspendedMono") == TrackSoundSet::None);
    CHECK(track_sound_set("tracks\\TrackedRides\\Ghost\\Ghost") == TrackSoundSet::None);
    CHECK(track_sound_set("") == TrackSoundSet::None);
}

TEST_CASE("a pool slide sounds like running water, with none of a water ride's other sounds")
{
    CHECK(track_sound_set("tracks\\TrackedRides\\BodySlide\\BodySlide") == TrackSoundSet::PoolSlide);
    CHECK(track_sound_set("tracks\\TrackedRides\\RingSlide\\RingSlide") == TrackSoundSet::PoolSlide);
    CHECK(file_of(TrackSoundSet::PoolSlide) == file_of(TrackSoundSet::Water));
    CHECK(plays(TrackSoundSet::PoolSlide, TrackSound::Fast));
    CHECK_FALSE(plays(TrackSoundSet::PoolSlide, TrackSound::Start));
    CHECK_FALSE(plays(TrackSoundSet::PoolSlide, TrackSound::Stop));
    CHECK_FALSE(plays(TrackSoundSet::PoolSlide, TrackSound::WaterSplash));
    CHECK(plays(TrackSoundSet::Water, TrackSound::Start));
}

TEST_CASE("each set and sound has its overlay name")
{
    CHECK(file_of(TrackSoundSet::None).empty());
    CHECK(file_of(TrackSoundSet::ElephantTransport) == "ElephantTransport");
    CHECK(name_of(TrackSound::Slow) == "Slow");
    CHECK(name_of(TrackSound::WaterPlume) == "WaterPlume");
}

TEST_CASE("a train's running loops cross from slow to fast with its speed, silent when it stands")
{
    const RunningMix still = running_mix(0, { .med = true, .fast = true });
    CHECK(still.slow + still.med + still.fast == 0);

    const RunningMix crawl = running_mix(3, { .med = true, .fast = true });
    CHECK(crawl.slow > 0);
    CHECK(crawl.med == 0);
    CHECK(crawl.fast == 0);

    const RunningMix fast = running_mix(40, { .med = true, .fast = true });
    CHECK(fast.slow == 0);
    CHECK(fast.med == 0);
    CHECK(fast.fast == doctest::Approx(1));

    const RunningMix middling = running_mix(14, { .med = true, .fast = true });
    CHECK(middling.slow + middling.med + middling.fast == doctest::Approx(1));
    CHECK(running_mix(-14, { .med = true, .fast = true }).med == doctest::Approx(middling.med)); // Backwards as forwards

    SUBCASE("a set lacking loops plays the next slower in their place")
    {
        const RunningMix no_fast = running_mix(40, { .med = true });
        CHECK(no_fast.fast == 0);
        CHECK(no_fast.med == doctest::Approx(1));
        const RunningMix slow_only = running_mix(40, { });
        CHECK(slow_only.slow == doctest::Approx(1));
    }
}

TEST_CASE("a ride's music is full near its entrance and falls off by the square of the way left")
{
    CHECK(ride_music_level(rct3::units::Distance { 0 }) == 1);
    CHECK(ride_music_level(kMusicNear) == 1);
    const rct3::units::Distance halfway { (kMusicNear.value + kMusicFar.value) / 2 };
    CHECK(ride_music_level(halfway) == doctest::Approx(0.25f));
    CHECK(ride_music_level(kMusicFar) == 0);
    CHECK(ride_music_level(rct3::units::Distance { kMusicFar.value * 2 }) == 0);
}

TEST_CASE("a loudspeaker is heard nearby only, and quieter at a lower volume")
{
    CHECK(speaker_music_level(kSpeakerNear, 1) == 1);
    CHECK(speaker_music_level(kSpeakerNear, 1.0f / 3) == doctest::Approx(1.0f / 3));
    const rct3::units::Distance halfway { (kSpeakerNear.value + kSpeakerFar.value) / 2 };
    CHECK(speaker_music_level(halfway, 1) == doctest::Approx(0.25f));
    CHECK(speaker_music_level(kSpeakerFar, 1) == 0);
    CHECK(speaker_music_level(kSpeakerFar, 1) < ride_music_level(kSpeakerFar));
}

TEST_CASE("a ride's tune is kept as its music file and listed by its place among the tunes")
{
    const std::vector<std::u16string> tunes { u"Calm Lake", u"Tea Party" };
    CHECK(tune_file(2, tunes) == "Tea Party.wma");
    CHECK(tune_file(0, tunes).empty());
    CHECK(tune_file(3, tunes).empty());
    CHECK(tune_of("Tea Party.wma", tunes) == 2);
    CHECK(tune_of("\\calm lake.WMA", tunes) == 1);
    CHECK(tune_of("", tunes) == 0);
    CHECK(tune_of("Marching Band.wma", tunes) == 0);
}

TEST_CASE("the player's tunes are listed by file name from their music folder, after the game's")
{
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "rct3pp_player_tunes";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder / "Old.mp3");
    for (const char* name : { "Zebra.mp3", "anthem.WAV", "Calm Lake.wma", "cover.jpg", "notes.txt" })
        std::ofstream(folder / name) << "x";
    std::vector<std::u16string> tunes { u"Calm Lake", u"Tea Party" };
    const auto mine = player_tunes(&folder);
    CHECK(mine == std::vector<std::u16string> { u"Calm Lake.wma", u"Zebra.mp3", u"anthem.WAV" });
    tunes.insert(tunes.end(), mine.begin(), mine.end());
    // A tune of the player's is kept by its whole file name; the game's of the same name comes first.
    CHECK(tune_file(4, tunes) == "Zebra.mp3");
    CHECK(tune_file(5, tunes) == "anthem.WAV");
    CHECK(tune_of("ANTHEM.wav", tunes) == 5);
    CHECK(tune_of("Calm Lake.wma", tunes) == 1);
    CHECK(tune_of("Gone.mp3", tunes) == 0);
    std::filesystem::remove_all(folder);
    CHECK(player_tunes(&folder).empty());
}

TEST_CASE("the window lists tunes style by style, then by name, those with no style last")
{
    std::vector<std::u16string> tunes { u"Tea Party", u"Marching Band", u"Calm Lake", u"Stomp" };
    const auto shown = order_by_style(&tunes, "# a comment*Rock*y\r\n\\Tea Party.wma*Jazz*y\r\n\\stomp.WMA*Brass*y\r\n\\Calm Lake.wma*Jazz*y\r\n\\Odd.wma**y\r\n");
    CHECK(tunes == std::vector<std::u16string> { u"Stomp", u"Calm Lake", u"Tea Party", u"Marching Band" });
    CHECK(shown == std::vector<std::u16string> { u"Brass - Stomp", u"Jazz - Calm Lake", u"Jazz - Tea Party", u"Marching Band" });
}
