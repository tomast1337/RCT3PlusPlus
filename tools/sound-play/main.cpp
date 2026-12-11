// SPDX-License-Identifier: GPL-3.0-or-later
//
// sound-play: play one sound item of an OVL common/unique pair, for manual checks of the audio path.
//
//   sound-play [--null] [--volume V] [--pan P] [--pitch P] PATH            list the sound items
//   sound-play [--null] [--volume V] [--pan P] [--pitch P] PATH NAME       play NAME
//   sound-play [--null] [--volume V] [--pan P] [--pitch P] --tone HZ       play a 0.5 s sine, no file
//
// PATH names either file of the pair or the stem, as for ovl-dump. --null runs the mixer on miniaudio's
// null backend (no device needed, nothing audible). Without it the default playback device is used, and
// the null backend takes over when there is none. Prints the sound's format, length and the backend used.
#include "audio/audio.hpp"
#include "core/types.hpp"
#include "logging/log.hpp"
#include "ovl/overlay.hpp"
#include "ovl/sound.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace
{
    // Reports go out as plain lines, problems to standard error.
    const rct3::logging::Logger out = rct3::logging::logger("sound-play");
} // namespace

namespace
{

    using rct3::audio::SoundBuffer;

    i32 usage(const char* argv0)
    {
        out.error(
            "usage: {} [--null] [--volume V] [--pan P] [--pitch P] PATH [NAME]\n"
            "       {} [--null] [--volume V] [--pan P] [--pitch P] --tone HZ",
            argv0, argv0);
        return 2;
    }

    const char* backend_name(rct3::audio::Backend b)
    {
        switch (b)
        {
            case rct3::audio::Backend::Default:
                return "default device";
            case rct3::audio::Backend::Null:
                return "null backend";
            case rct3::audio::Backend::Offline:
                return "offline";
        }
        return "?";
    }

    SoundBuffer make_tone(f32 hz)
    {
        constexpr u32 kRate = 22050;
        std::vector<i16> s(kRate / 2);
        for (usize i = 0; i < s.size(); ++i)
        {
            const f64 t = static_cast<f64>(i) / kRate;
            s[i] = static_cast<i16>(12000.0 * std::sin(2.0 * std::numbers::pi * hz * t));
        }
        return rct3::audio::make_pcm16(s, 1, kRate);
    }

} // namespace

// NOLINTNEXTLINE(misc-const-correctness): the standard fixes main's signature
int main(int argc, char** argv)
{
    const rct3::logging::Config config { .memory_capacity = 0, .plain = true };
    rct3::logging::configure(&config);

    // 1. Read the arguments.
    bool use_null = false;
    std::optional<f32> tone_hz;
    rct3::audio::PlayParams params;
    std::vector<const char*> positional;

    for (i32 i = 1; i < argc; ++i)
    {
        const std::string_view a = argv[i];
        if (a == "--null")
            use_null = true;
        else if (a == "--volume" && i + 1 < argc)
            params.volume = std::strtof(argv[++i], nullptr);
        else if (a == "--pan" && i + 1 < argc)
            params.pan = std::strtof(argv[++i], nullptr);
        else if (a == "--pitch" && i + 1 < argc)
            params.pitch = std::strtof(argv[++i], nullptr);
        else if (a == "--tone" && i + 1 < argc)
            tone_hz = std::strtof(argv[++i], nullptr);
        else if (!a.starts_with("--"))
            positional.push_back(argv[i]);
        else
            return usage(argv[0]);
    }
    if (!rct3::audio::is_valid(&params))
    {
        out.error("volume must be 0..{:g}, pan -1..1, pitch above 0 and at most {:g}", static_cast<f64>(rct3::audio::kMaxVolume), static_cast<f64>(rct3::audio::kMaxPitch));
        return 2;
    }

    // 2. The sound: a tone, or a sound item of the pair. With the path alone, list the items instead.
    SoundBuffer buffer;
    if (tone_hz)
    {
        if (!positional.empty() || !(*tone_hz > 20.0f && *tone_hz < 10000.0f))
            return usage(argv[0]);
        buffer = make_tone(*tone_hz);
    }
    else
    {
        if (positional.empty() || positional.size() > 2)
            return usage(argv[0]);
        const std::filesystem::path file = positional[0];
        auto overlay = rct3::ovl::Overlay::load(&file);
        if (!overlay)
        {
            out.error("{}: {}", positional[0], rct3::ovl::to_string(overlay.error()));
            return 1;
        }

        std::vector<rct3::ovl::SoundItem> items = rct3::ovl::read_sounds(&*overlay, &overlay->common());
        if (const auto unique = overlay->unique())
        {
            auto more = rct3::ovl::read_sounds(&*overlay, &*unique);
            items.insert(items.end(), more.begin(), more.end());
        }

        if (positional.size() == 1)
        {
            for (const auto& item : items)
            {
                if (!item.info)
                    out.info("{:<32} <unreadable>", item.name);
                else
                    out.info("{:<32} {:d} ch {:d} Hz {:d} bit {:d} bytes", item.name, item.info->channels, item.info->sample_rate, item.info->bits_per_sample, item.info->data_size);
            }
            return 0;
        }

        const auto found = std::ranges::find(items, std::string_view(positional[1]), &rct3::ovl::SoundItem::name);
        if (found == items.end() || !found->info)
        {
            out.error("no readable sound item named '{}'", positional[1]);
            return 1;
        }
        auto converted = rct3::audio::from_ovl_sound(&*found->info);
        if (!converted)
        {
            out.error("{}: {}", positional[1], rct3::audio::to_string(converted.error()));
            return 1;
        }
        buffer = std::move(*converted);
    }

    // 3. Play it, and wait until it is done.
    auto engine = rct3::audio::AudioEngine::create({ .backend = use_null ? rct3::audio::Backend::Null : rct3::audio::Backend::Default });
    if (!engine)
    {
        out.error("audio: {}", rct3::audio::to_string(engine.error()));
        return 1;
    }

    auto voice = engine->play(&buffer, params);
    if (!voice)
    {
        out.error("play: {}", rct3::audio::to_string(voice.error()));
        return 1;
    }
    const f64 seconds = buffer.duration_seconds() / static_cast<f64>(params.pitch);
    out.info("playing {:d} frames, {:d} ch, {:d} Hz, {:.3f} s on the {} ({:d} Hz mix)", buffer.frame_count(), buffer.channels, buffer.sample_rate, seconds, backend_name(engine->backend()), engine->sample_rate());

    while (engine->is_playing(*voice))
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    // Let the device drain what the mixer already handed over.
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    return 0;
}
