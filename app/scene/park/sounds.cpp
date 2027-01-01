// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/park/sounds.hpp"

#include "audio/park_voices.hpp"
#include "core/types.hpp"
#include "logging/log.hpp"
#include "ovl/overlay.hpp"
#include "park/camera.hpp"
#include "park/item_category.hpp"
#include "park/object/mesh.hpp"
#include "park/waterfall_mesh.hpp"
#include "scene/menu_audio.hpp"
#include "scene/park/scene.hpp"
#include "simulation/coaster.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/item_setup.hpp"
#include "simulation/name_cheats.hpp"
#include "simulation/ride_events.hpp"
#include "simulation/rides.hpp"
#include "simulation/swimming.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <glm/geometric.hpp>
#include <limits>
#include <span>
#include <string_view>

namespace rct3::scene::park
{

    namespace
    {

        constexpr units::Distance kChatterReach { 30 }; ///< About the camera's point, whose people are heard chatting
        constexpr f32 kChatterLevel = 0.5f;             ///< Of full loudness, with a full crowd
        constexpr f32 kGestureLevel = 0.8f;
        constexpr usize kAnimalVoices = 8; ///< Animal calls heard at once
        constexpr f32 kScreamLevel = 0.9f;
        constexpr f32 kRideLevel = 0.7f;
        constexpr f32 kCrashLevel = 1;                            ///< Of the game volume, a wreck blowing up
        constexpr f32 kLandingLevel = 0.4f;                       ///< Of that, one landing
        constexpr f32 kFireLevel = 0.5f;                          ///< Of that, its fire burning
        constexpr units::Distance kCrashNear { 20 };              ///< From a wreck, it is heard full loud
        constexpr f32 kCrashFar = 250;                            ///< And no longer heard
        constexpr units::Seconds kChainFade { 0.5f };             ///< The chain's loop takes this long to come in and to die away
        constexpr f32 kLowestPitch = 0.94f;                       ///< A sound picked from a set plays at a pitch from this
        constexpr f32 kHighestPitch = 1.06f;                      ///< To this, so repeats do not sound alike
        constexpr std::array kSplashLevels { 0.5f, 0.75f, 1.0f }; ///< Chosen by eye: a splash's loudness by its strength
        constexpr units::Seconds kPlume { 2.5f };                 ///< Chosen by eye: how long the plume plays after a splash
        constexpr f32 kWaterfallLevel = 0.6f;                     ///< Of full loudness.
        constexpr units::Distance kWaterfallNear { 10 };          ///< From where it lands, a waterfall is heard full loud
        constexpr f32 kWaterfallFar = 90;                         ///< And no longer heard.
        constexpr f32 kRainLevel = 0.5f;                          ///< Of full loudness, a downpour. Chosen by eye, as the next
        constexpr f32 kThunderLevel = 0.9f;
        constexpr f32 kThumpLevel = 0.6f;               ///< Chosen by eye: clear over the park without drowning it
        constexpr units::Seconds kThumpGap { 0.4f };    ///< Chosen by eye: the wait before another thump, so a burst of pieces is one
        constexpr f32 kEffectLevel = 0.9f;              ///< Chosen by ear: a firework's launch or bang, near it
        constexpr f32 kShowMusicLevel = 0.8f;           ///< Chosen by ear: a firework display's music, over the park's sounds
        constexpr usize kHeardFlatRides = 4;            ///< Chosen by ear: the nearest flat rides heard, to spare voices
        constexpr usize kHeardScenery = 4;              ///< Chosen by ear: and the nearest animated scenery, apart from them
        constexpr units::Distance kFlatRideNear { 10 }; ///< Chosen by ear: a flat ride's machinery is full loud this close
        constexpr units::Distance kFlatRideFar { 120 }; ///< And gone this far
        constexpr units::Distance kScreamNear { 5 };    ///< Chosen by ear: its riders' screams are full loud this close
        constexpr units::Distance kScreamFar { 90 };    ///< And gone this far, before its machinery
        constexpr f32 kScreamLowestPitch = 0.85f;       ///< Chosen by ear: a wide spread of pitches, so voices at once sound
        constexpr f32 kScreamHighestPitch = 1.35f;      ///< like different riders
        constexpr f32 kRideMusicLevel = 0.6f;           ///< Chosen by ear: a ride's music near it, under its machinery and screams
        constexpr f32 kLowestScriptPitch = 0.05f;       ///< A script winding a motor down takes its pitch to 0, which cannot play
        constexpr usize kHeardPoolLoops = 4;            ///< Chosen by ear: the nearest showers, spa pools and whirlpools heard
        constexpr f32 kPoolLoopLevel = 0.5f;            ///< Chosen by ear: under the crowd near a pool
        constexpr units::Distance kPoolLoopNear { 8 };  ///< Chosen by ear: full loud this close
        constexpr units::Distance kPoolLoopFar { 60 };  ///< And gone this far

        /// Stops and forgets the trains not heard in this update, all of them outside one.
        void silence_trains(audio::AudioEngine* engine, ParkSounds* sounds)
        {
            std::erase_if(sounds->train_sounds, [&](auto& entry) {
                TrainSounds& train = entry.second;
                if (std::exchange(train.heard_now, false))
                    return false;
                for (const audio::VoiceHandle voice : train.running)
                    engine->stop(voice);
                engine->stop(train.chain);
                engine->stop(train.plume);
                return true;
            });
        }

        /// Stops the flat rides' voices, keeping how far their scripts have run.
        void silence_flat_rides(audio::AudioEngine* engine, ParkSounds* sounds)
        {
            for (auto& [_, ride] : sounds->flat_rides)
            {
                for (FlatRideSounds::Entry& entry : ride.entries)
                    engine->stop(std::exchange(entry.voice, { }));
                for (audio::VoiceHandle& voice : ride.screams)
                    engine->stop(std::exchange(voice, { }));
            }
        }

        void stop_ride_music(audio::AudioEngine* engine, ParkSounds* sounds)
        {
            for (auto& [_, music] : sounds->ride_music)
                music.player.stop(engine);
            sounds->ride_music.clear();
        }

        /// The sound of the packs named `name`, made the first time; nothing when no pack has it ("blank" is silence).
        const PackSound* pack_sound(ParkSounds* sounds, std::string_view name)
        {
            auto [made, fresh] = sounds->pack_sounds_made.try_emplace(std::string(name));
            for (const std::vector<ovl::SoundItem>& items : sounds->pack_sounds)
            {
                if (!fresh)
                    break;
                const auto item = std::ranges::find_if(items, [&](const ovl::SoundItem& i) { return i.info && strings::equals_ignoring_case(i.name, name); });
                if (item == items.end())
                    continue;
                if (auto buffer = audio::from_ovl_sound(&*item->info))
                    made->second = PackSound { .buffer = std::move(*buffer), .loops = item->info->loops };
                break;
            }
            return made->second ? &*made->second : nullptr;
        }

        std::vector<audio::SoundBuffer> load_named(const config::game::GameInstall* install, std::string_view file, std::span<const std::string_view> names)
        {
            const auto path = install->find(file);
            if (!path)
                return { };
            const auto overlay = ovl::Overlay::load(&*path);
            if (!overlay)
            {
                logging::logger("audio").warning("no park sounds from {}: {}", file, ovl::to_string(overlay.error()));
                return { };
            }
            const std::vector<ovl::SoundItem> items = ovl::read_sounds(&*overlay, &overlay->common());
            return sounds_named(&items, names);
        }

        audio::VoiceHandle play_any(audio::AudioEngine* engine, std::span<const audio::SoundBuffer> sounds, std::minstd_rand* random, audio::PlayParams params)
        {
            if (sounds.empty() || params.volume <= 0)
                return { };
            std::uniform_int_distribution<usize> pick(0, sounds.size() - 1);
            std::uniform_real_distribution<f32> pitch(kLowestPitch, kHighestPitch);
            params.pitch *= pitch(*random);
            const auto played = engine->play(&sounds[pick(*random)], params);
            return played ? *played : audio::VoiceHandle { };
        }

    } // namespace

    ParkSounds load_park_sounds(const config::game::GameInstall* install, u32 seed)
    {
        ParkSounds s;
        s.random.seed(seed);
        if (const auto folder = install->find("Music"))
            s.music_folder = *folder;
        // The sounds particle effects name, all in the particles' overlay.
        if (const auto path = install->find("Particles/Particles.common.ovl"))
            if (const auto overlay = ovl::Overlay::load(&*path))
                for (const ovl::SoundItem& item : ovl::read_sounds(&*overlay, &overlay->common()))
                    if (item.info)
                        if (auto buffer = audio::from_ovl_sound(&*item.info))
                            s.effect_sounds.emplace(item.name, std::move(*buffer));
        // Each of the main overlay's sounds by its name there.
        const auto main = [&](std::span<const std::string_view> names) { return load_named(install, "Main.common.ovl", names); };
        constexpr std::array<std::string_view, 3> kChatter { "CrowdMurmur1", "CrowdMurmur2", "CrowdMurmur3" };
        s.chatter = main(kChatter);
        constexpr std::array<std::string_view, 2> kWhoops { "CrashPeepsYeeHaa1x", "CrashPeepsYeeHaa2x" };
        s.whoops = main(kWhoops);
        constexpr std::array<std::string_view, 2> kCheers { "CrashPeepsYeaaah1x", "CrashPeepsWeee1x" };
        s.cheers = main(kCheers);
        constexpr std::array<std::string_view, 1> kLaughs { "CrashPeepsLaugh1x" };
        s.laughs = main(kLaughs);
        constexpr std::array<std::array<std::string_view, 2>, 3> kRetches { { { "KidVomit1", "KidVomit2" }, { "FemaleVomit1", "FemaleVomit2" }, { "MaleVomit1", "MaleVomit2" } } };
        for (usize i = 0; i < kRetches.size(); ++i)
            s.retches[i] = main(kRetches[i]);
        constexpr std::array<std::array<std::string_view, 3>, 4> kScreams { { { "ScreamBoy1", "ScreamBoy2" }, { "ScreamGirl1", "ScreamGirl2" }, { "ScreamBoys1", "ScreamBoys2", "ScreamBoys3" }, { "ScreamGirls1", "ScreamGirls2", "ScreamGirls3" } } };
        // The packs flat rides' items name their sounds from; the first holds the riders' screams and the divers' splashes.
        constexpr std::array<std::string_view, 2> kPacks { "Sounds/Sounds.common.ovl", "Sounds/CTNewFX/CTNewFX.common.ovl" };
        s.sound_packs.reserve(kPacks.size()); // The sounds read point into them
        for (const std::string_view pack : kPacks)
            if (const auto path = install->find(pack))
                if (auto overlay = ovl::Overlay::load(&*path))
                {
                    s.sound_packs.push_back(std::move(*overlay));
                    s.pack_sounds.push_back(ovl::read_sounds(&s.sound_packs.back(), &s.sound_packs.back().common()));
                }
        if (!s.pack_sounds.empty())
        {
            const auto& items = s.pack_sounds.front();
            for (usize i = 0; i < kScreams.size(); ++i)
                s.screams[i] = sounds_named(&items, kScreams[i]);
            // Chosen by eye: a small splash off a small board, a bigger one off a high board.
            constexpr std::array<std::array<std::string_view, 1>, 2> kDives { { { "Splash2Sml" }, { "SplashMedium1" } } };
            for (usize i = 0; i < kDives.size(); ++i)
                s.dives[i] = sounds_named(&items, kDives[i]);
            constexpr std::array<std::array<std::string_view, 3>, 4> kSurprises { { { "SurpriseBoy1", "SurpriseBoy2", "SurpriseBoy3" }, { "SurpriseGirl1", "SurpriseGirl2", "SurpriseGirl3" }, { "SurpriseFemale1", "SurpriseFemale2", "SurpriseFemale3" }, { "SurpriseMale1", "SurpriseMale2" } } };
            for (usize i = 0; i < kSurprises.size(); ++i)
                s.surprises[i] = sounds_named(&items, kSurprises[i]);
            constexpr std::array<std::string_view, 4> kBenchBreaks { "BenchCollapse01", "BenchCollapse02", "BenchCollapse03", "BenchCollapse04" };
            s.bench_breaks = sounds_named(&items, kBenchBreaks);
            constexpr std::array<std::string_view, 2> kMalfunctions { "Malfunction01", "Malfunction02" };
            s.malfunctions = sounds_named(&items, kMalfunctions);
            constexpr std::array<std::string_view, 4> kSlides { "Slide1", "Slide2", "Slide3", "Slide4" };
            s.slides = sounds_named(&items, kSlides);
            constexpr std::array<std::string_view, 1> kSlideSplashes { "SplashBig1" };
            s.slide_splashes = sounds_named(&items, kSlideSplashes);
            constexpr std::array<std::array<std::string_view, 1>, 3> kPoolLoops { { { "ShowerRun1" }, { "Jacuzzi1" }, { "Whirlpool1" } } };
            for (usize i = 0; i < kPoolLoops.size(); ++i)
                s.pool_loops[i] = sounds_named(&items, kPoolLoops[i]);
        }
        constexpr std::array<std::string_view, 4> kExplosions { "CoasterExplosion01", "CoasterExplosion02", "CoasterExplosion03", "CoasterExplosion04" };
        s.explosions = main(kExplosions);
        constexpr std::array<std::string_view, 2> kBurning { "CoasterBurn01", "CoasterBurn02" };
        s.burning = main(kBurning);
        constexpr std::array<std::string_view, 2> kTills { "CashTill01", "CashTill02" };
        s.tills = main(kTills);
        constexpr std::array<std::string_view, 3> kRain { "Rain1", "Rain4", "Rain5" };
        for (usize i = 0; i < kRain.size(); ++i)
            if (auto found = main(std::span(&kRain[i], 1)); !found.empty())
                s.rain[i] = std::move(found.front());
        constexpr std::array<std::string_view, 2> kThunder { "Thunder1", "Thunder2" };
        s.thunder = main(kThunder);
        constexpr std::array<std::string_view, 2> kThumps { "EarthThump1", "EarthThump2" };
        s.thumps = main(kThumps);
        constexpr std::array<std::string_view, 1> kFanfare { "Fanfare1x" };
        if (auto found = main(kFanfare); !found.empty())
            s.fanfare = std::move(found.front());
        constexpr std::array<std::string_view, 3> kRumbles { "EarthMove1", "EarthMove2", "EarthMove3" };
        s.rumbles = main(kRumbles);
        constexpr std::array<std::string_view, 2> kWaterfall { "Waterfall3", "Waterfall4" };
        s.waterfall_loops = load_named(install, "Sounds/Waterfall/Waterfall.common.ovl", kWaterfall);
        for (usize set = 1; set < audio::kTrackSoundSets; ++set)
        {
            const auto path = install->find(std::format("tracks/TrackSounds/{}.common.ovl", audio::file_of(static_cast<audio::TrackSoundSet>(set))));
            if (!path)
                continue;
            const auto overlay = ovl::Overlay::load(&*path);
            if (!overlay)
                continue;
            const auto items = ovl::read_sounds(&*overlay, &overlay->common());
            for (usize sound = 0; sound < audio::kTrackSounds; ++sound)
            {
                const std::string_view name = audio::name_of(static_cast<audio::TrackSound>(sound));
                if (auto found = sounds_named(&items, std::span(&name, 1)); !found.empty())
                    s.track_sounds[set][sound] = std::move(found.front());
            }
        }
        return s;
    }

    void update_park_sounds(audio::AudioEngine* engine, ParkSounds* sounds, const ParkScene* scene, units::Seconds elapsed)
    {
        const f32 seconds = elapsed.value;
        const auto& r = scene->sim.registry;
        const bool quiet = scene->park.speed.paused || !scene->simulate;
        // Heard from where the view is drawn from, the rider's seat while riding along.
        const glm::vec3 eye = rct3::park::eye(&scene->camera, scene->seat);
        const glm::vec3 forward = rct3::park::eye_forward(&scene->camera, scene->seat);
        const glm::vec3 up = rct3::park::eye_up(scene->seat);
        engine->set_listener(eye, forward, up);
        engine->set_muffled(scene->water.eye_in.has_value());
        (void)engine->set_pitch_shift(scene->sim.cheats.high_pitch ? simulation::kHighPitch : 1.0f);

        // A firework display's music from its start, silent while the park is paused, and stopped with the display.
        // shortcut: the music runs on while paused, so a long pause leaves it ahead of the shots; hold the stream
        // once pausing a display matters.
        {
            // shortcut: one track at a time, the earliest started display's that has one; mix them once displays
            // playing together with music of their own matter.
            const auto& playing = scene->fireworks.playing;
            const auto with_music = std::ranges::find_if(playing, [&](const ParkFireworks::Playing& p) { return !scene->fireworks.displays[p.display].music_file.empty(); });
            const std::string& track = with_music != playing.end() ? scene->fireworks.displays[with_music->display].music_file : std::string { };
            if (track != sounds->show_track)
            {
                if (sounds->show_music)
                    sounds->show_music->stop(engine);
                sounds->show_music.reset();
                sounds->show_track = track;
                if (!track.empty() && !sounds->music_folder.empty())
                {
                    const auto track_path = sounds->music_folder / track;
                    if (auto music = audio::MusicPlayer::start(engine, &track_path, kShowMusicLevel, false))
                        sounds->show_music = std::move(*music);
                    else
                        logging::logger("audio").warning("no display music: {}", music.error());
                }
            }
            if (sounds->show_music)
            {
                sounds->show_music->set_volume(engine, quiet ? 0.0f : kShowMusicLevel);
                (void)sounds->show_music->update(engine);
            }
        }
        // Particle effects' sounds, from where each began.
        for (const ParkParticles::Sound& heard : scene->particles.heard)
            if (const auto sound = sounds->effect_sounds.find(heard.name); sound != sounds->effect_sounds.end() && !quiet)
                (void)engine->play(&sound->second, { .volume = kEffectLevel, .at = heard.position, .near = heard.near, .far = heard.far });
        // Building, heard paused too, as the player builds then: a thump for what was put down.
        sounds->since_thump += elapsed;
        if (scene->built != std::exchange(sounds->built_heard, scene->built) && sounds->since_thump >= kThumpGap)
        {
            play_any(engine, sounds->thumps, &sounds->random, { .volume = kThumpLevel });
            sounds->since_thump = { };
        }
        // A level won, heard paused too.
        if (scene->levels_won != std::exchange(sounds->levels_heard, scene->levels_won) && sounds->fanfare)
        {
            (void)engine->play(&*sounds->fanfare, { });
            logging::logger("audio").info("fanfare for a level won");
        }
        // The DartCam's helicopter, heard while it is on, and its darts, fired and striking an animal.
        if (const bool dartcam = scene->riding_animal && scene->animal_eye == AnimalEye::DartCam && !quiet; dartcam != sounds->helicopter_on)
        {
            sounds->helicopter_on = dartcam;
            engine->stop(sounds->helicopter);
            sounds->helicopter = { };
            if (const PackSound* rotor = dartcam ? pack_sound(sounds, "Helicopter") : nullptr)
                if (const auto played = engine->play(&rotor->buffer, { .volume = kEffectLevel, .loop = true }))
                    sounds->helicopter = *played;
        }
        if (scene->darts_fired != std::exchange(sounds->darts_fired_heard, scene->darts_fired) && !quiet)
            if (const PackSound* fired = pack_sound(sounds, "DartFire"))
                (void)engine->play(&fired->buffer, { .volume = kEffectLevel });
        if (scene->darts_hit != std::exchange(sounds->darts_hit_heard, scene->darts_hit) && !quiet)
            if (const PackSound* hit = pack_sound(sounds, "DartHitAnimal"))
                (void)engine->play(&hit->buffer, { .volume = kEffectLevel });
        if (!scene->land.rumble)
        {
            engine->stop(sounds->rumble);
            sounds->rumbling = false;
        }
        else if (!std::exchange(sounds->rumbling, true))
            sounds->rumble = play_any(engine, sounds->rumbles, &sounds->random, { .volume = *scene->land.rumble });
        else
            engine->set_voice_volume(sounds->rumble, *scene->land.rumble);

        // The chatter: two clips overlapping, each started again with another when it ends, heard from where the
        // people about the camera's point stand, however far the eye.
        usize near = 0;
        glm::vec3 crowd { 0.0f };
        if (!quiet)
            for (const auto [e, pose, errand] : r.view<const simulation::Pose, const simulation::Errand>(entt::exclude<simulation::Left>).each())
                if (errand.kind != simulation::ErrandKind::Riding && glm::distance(glm::vec2(pose.position.x, pose.position.z), glm::vec2(scene->camera.target.x, scene->camera.target.z)) <= kChatterReach.value)
                {
                    ++near;
                    crowd += pose.position;
                }
        crowd = near > 0 ? crowd / static_cast<f32>(near) : scene->camera.target;
        const f32 chatter = quiet ? 0.0f : kChatterLevel * audio::chatter_level(near);
        for (audio::VoiceHandle& voice : sounds->chatter_voices)
        {
            if (!engine->is_playing(voice))
                voice = play_any(engine, sounds->chatter, &sounds->random, { .volume = chatter, .at = crowd, .near = audio::kFarVoice.value, .far = 2 * audio::kFarVoice.value });
            else
            {
                engine->set_voice_volume(voice, chatter);
                engine->set_voice_place(voice, crowd);
            }
        }
        // The rain's loop for the weather, as loud as the rain shows hard; a stroke's thunder when it comes.
        {
            using save::model::WeatherType;
            const WeatherType w = scene->park.weather;
            const usize loop = w == WeatherType::LightRain ? 0 : w == WeatherType::HeavyRain ? 1 : w == WeatherType::Thunderstorm ? 2 : sounds->rain.size();
            const f32 level = quiet || scene->water.eye_in ? 0.0f : kRainLevel * scene->weather_look.rain;
            for (usize i = 0; i < sounds->rain.size(); ++i)
            {
                audio::VoiceHandle& voice = sounds->rain_voices[i];
                if (i != loop || level <= 0 || !sounds->rain[i])
                    engine->stop(voice);
                else if (engine->is_playing(voice))
                    engine->set_voice_volume(voice, level);
                else if (const auto played = engine->play(&(*sounds->rain[i]), { .volume = level, .loop = true }))
                    voice = *played;
            }
            if (scene->thunder && !quiet)
                play_any(engine, sounds->thunder, &sounds->random, { .volume = kThunderLevel });
        }

        // Each waterfall's roar, a loop heard from where its water lands; the falls take the clips in turn.
        const auto& falls = scene->footpaths.waterfalls;
        for (usize i = falls.size(); i < sounds->waterfall_voices.size(); ++i)
            engine->stop(sounds->waterfall_voices[i]);
        sounds->waterfall_voices.resize(falls.size());
        for (usize i = 0; i < falls.size(); ++i)
        {
            audio::VoiceHandle& voice = sounds->waterfall_voices[i];
            if (quiet || sounds->waterfall_loops.empty())
            {
                engine->stop(voice);
                voice = { };
                continue;
            }
            const glm::vec3 at = rct3::park::waterfall_point(&falls[i], 1.0f);
            if (!engine->is_playing(voice))
            {
                const auto played = engine->play(&sounds->waterfall_loops[i % sounds->waterfall_loops.size()], { .volume = kWaterfallLevel, .at = at, .near = kWaterfallNear.value, .far = kWaterfallFar, .loop = true });
                voice = played ? *played : audio::VoiceHandle { };
            }
            else
            {
                engine->set_voice_volume(voice, kWaterfallLevel);
                engine->set_voice_place(voice, at);
            }
        }
        if (quiet)
        {
            silence_trains(engine, sounds);
            silence_flat_rides(engine, sounds);
            stop_ride_music(engine, sounds);
            for (const auto& [_, voice] : std::exchange(sounds->pool_voices, { }))
                engine->stop(voice);
            for (const auto& [_, voice] : sounds->fires)
                engine->stop(voice);
            sounds->fires.clear(); // Lit again once the park runs
            return;
        }

        // Rides' and loudspeakers' music: each open ride's track from its entrance, one stream a track however many rides play it, as
        // loud as the nearest of them, and only the loudest few tracks.
        {
            struct Track
            {
                std::string_view file { };
                f32 level = 0;
                f32 pan = 0;
            };
            std::vector<Track> tracks;
            const glm::vec3 right = glm::normalize(glm::cross(forward, up));
            const auto hear = [&](std::string_view file, glm::vec3 away, f32 level) {
                if (level <= 0)
                    return;
                const f32 pan = glm::length(away) > 0 ? glm::dot(glm::normalize(away), right) : 0.0f;
                const auto same = std::ranges::find_if(tracks, [&](const Track& t) { return strings::equals_ignoring_case(t.file, file); });
                if (same == tracks.end())
                    tracks.push_back({ file, level, pan });
                else if (level > same->level)
                    *same = { file, level, pan };
            };
            for (usize i = 0; i < scene->rides.rides.size() && i < scene->ride_entities.size() && !sounds->music_folder.empty(); ++i)
            {
                const std::string& file = scene->rides.rides[i].music;
                const auto* attraction = file.empty() || sounds->broken_tracks.contains(file) ? nullptr : r.try_get<simulation::Attraction>(scene->ride_entities[i]);
                if (attraction == nullptr || !attraction->open || attraction->testing || !attraction->entrance)
                    continue;
                const glm::vec3 away = scene->sim.paths.centre(*attraction->entrance) - eye;
                hear(file, away, audio::ride_music_level(units::Distance { glm::length(away) }));
            }
            // Loudspeakers switched on play their tunes as rides do, heard from their path.
            // shortcut: only the music folder's tunes play, not the player's own files; upgrade with custom music.
            for (const auto [e, item, setup] : r.view<const simulation::PathItem, const simulation::ItemSetup>().each())
            {
                if (item.kind != simulation::PathItemKind::Speaker || !setup.playing || setup.music.empty() || sounds->music_folder.empty() || sounds->broken_tracks.contains(setup.music))
                    continue;
                const glm::vec3 away = scene->sim.paths.centre(item.node) - eye;
                hear(setup.music, away, audio::speaker_music_level(units::Distance { glm::length(away) }, static_cast<f32>(setup.volume) / simulation::kLoudestSpeaker));
            }
            std::ranges::sort(tracks, std::ranges::greater { }, &Track::level);
            tracks.resize(std::min(tracks.size(), audio::kHeardTracks));
            std::erase_if(sounds->ride_music, [&](auto& playing) {
                if (std::ranges::any_of(tracks, [&](const Track& t) { return strings::equals_ignoring_case(t.file, playing.first); }))
                    return false;
                playing.second.player.stop(engine);
                return true;
            });
            for (const Track& track : tracks)
            {
                auto music = sounds->ride_music.find(track.file);
                if (music == sounds->ride_music.end())
                {
                    const auto track_path = sounds->music_folder / track.file;
                    auto started = audio::MusicPlayer::start(engine, &track_path, 0);
                    if (!started)
                    {
                        logging::logger("audio").warning("no ride music {}: {}", track.file, started.error());
                        sounds->broken_tracks.emplace(track.file);
                        continue;
                    }
                    music = sounds->ride_music.emplace(std::string(track.file), RideMusic { .player = std::move(*started) }).first;
                }
                music->second.volume = kRideMusicLevel * track.level;
                music->second.player.set_volume(engine, music->second.volume);
                music->second.player.set_pan(engine, track.pan);
                if (const auto read = music->second.player.update(engine); !read)
                {
                    logging::logger("audio").warning("ride music {} stopped: {}", track.file, read.error());
                    sounds->broken_tracks.emplace(track.file);
                }
            }
        }

        // Guests showing how they feel, heard as they start.
        std::vector<entt::entity>& heard = sounds->people_now;
        heard.clear();
        for (const auto [e, gesture, pose, visitor] : r.view<const simulation::Gesture, const simulation::Pose, const simulation::Visitor>().each())
        {
            heard.push_back(e);
            if (std::ranges::binary_search(sounds->heard, e))
                continue;
            const bool man = !visitor.female && visitor.age != simulation::AgeGroup::Child;
            const audio::PlayParams params = audio::heard(pose.position, kGestureLevel);
            using enum simulation::GestureKind;
            if (gesture.kind == Cheer)
                play_any(engine, man ? sounds->whoops : sounds->cheers, &sounds->random, params);
            else if (gesture.kind == Laugh)
                play_any(engine, sounds->laughs, &sounds->random, params);
            else if (gesture.kind == Retch)
                play_any(engine, sounds->retches[visitor.age == simulation::AgeGroup::Child ? 0 : visitor.female ? 1 : 2], &sounds->random, params);
        }
        std::ranges::sort(heard);
        std::swap(sounds->heard, heard);

        // The animals' calls of the last posing, the nearest first, while few enough of the last are still heard.
        std::erase_if(sounds->animal_voices, [&](audio::VoiceHandle v) { return !engine->is_playing(v); });
        std::vector<DrawnAnimals::Call> calls = scene->drawn_animals.calls;
        std::ranges::sort(calls, { }, [&](const DrawnAnimals::Call& c) { return glm::distance(c.at, eye); });
        for (const DrawnAnimals::Call& call : calls)
            if (const PackSound* sound = quiet || sounds->animal_voices.size() >= kAnimalVoices ? nullptr : pack_sound(sounds, call.sound->sound))
                if (const auto played = engine->play(&sound->buffer, { .volume = call.volume, .pitch = std::clamp(call.pitch, 0.1f, audio::kMaxPitch), .at = call.at, .near = call.sound->near, .far = call.sound->far }))
                    sounds->animal_voices.push_back(*played);

        // Divers going under, heard as they come back up.
        std::vector<entt::entity>& under = sounds->people_now;
        under.clear();
        for (const auto [e, swimmer, pose, errand] : r.view<const simulation::Swimmer, const simulation::Pose, const simulation::Errand>().each())
        {
            if (swimmer.dive != simulation::DiveStep::Surface)
                continue;
            under.push_back(e);
            if (std::ranges::binary_search(sounds->under, e))
                continue;
            const auto* door = r.valid(errand.target) ? r.try_get<simulation::PoolDoor>(errand.target) : nullptr;
            const auto* pool = door != nullptr && r.valid(door->pool) ? r.try_get<simulation::SwimPool>(door->pool) : nullptr;
            const bool high = pool != nullptr && swimmer.board && static_cast<usize>(*swimmer.board) < pool->boards.size() && pool->boards[static_cast<usize>(*swimmer.board)].high;
            play_any(engine, sounds->dives[high ? 1 : 0], &sounds->random, audio::heard(pose.position, kGestureLevel));
        }
        std::ranges::sort(under);
        std::swap(sounds->under, under);

        // The park's everyday happenings, heard where they happen; showers, spa pools and whirlpools drawn on the
        // water, the nearest few, for as long as they go on.
        {
            simulation::hear_everyday(&scene->sim, &sounds->everyday_watch, &sounds->everyday);
            for (const simulation::EverydayHeardShot& shot : sounds->everyday.shots)
            {
                using enum simulation::EverydayShot;
                constexpr std::array<std::string_view, 6> kKinds { "surprise", "bench", "breakdown", "slide", "splash", "till" };
                ++sounds->everyday_played[std::string(kKinds[static_cast<usize>(shot.shot)])];
                const std::vector<audio::SoundBuffer>& set = shot.shot == Surprise ? sounds->surprises[static_cast<usize>(shot.crier)] : shot.shot == BenchBreaks ? sounds->bench_breaks : shot.shot == Breakdown ? sounds->malfunctions : shot.shot == SlideDown ? sounds->slides : shot.shot == SlideSplash ? sounds->slide_splashes : sounds->tills;
                const audio::PlayParams params = shot.shot == Breakdown ? audio::PlayParams { .volume = kRideLevel, .at = shot.at, .near = kFlatRideNear.value, .far = kFlatRideFar.value } : audio::heard(shot.at, kGestureLevel);
                play_any(engine, set, &sounds->random, params);
            }
            struct Going
            {
                u64 place = 0;
                usize loop = 0; ///< Of ParkSounds::pool_loops
                glm::vec3 at { 0.0f };
            };
            std::vector<Going> going;
            for (const simulation::PoolLoopAt& loop : sounds->everyday.loops)
                going.push_back({ loop.place, static_cast<usize>(loop.loop), loop.at });
            // A whirlpool's place: past every pool loop's, by its place in the list; its height, the nearest pool water's.
            constexpr u64 kWhirlpools = u64 { 1 } << 63;
            const auto& waves = scene->water.pool_waves;
            for (usize i = 0; i < waves.size(); ++i)
                if (waves[i].kind == rct3::park::pools::PoolWaveKind::Whirlpool)
                {
                    f32 level = eye.y;
                    f32 nearest = std::numeric_limits<f32>::max();
                    for (const auto [e, pool] : r.view<const simulation::SwimPool>().each())
                        for (const glm::vec3& w : pool.water)
                            if (const f32 d = glm::distance(glm::vec2(w.x, w.z), waves[i].from); d < nearest)
                            {
                                nearest = d;
                                level = w.y;
                            }
                    going.push_back({ kWhirlpools | i, 2, { waves[i].from.x, level, waves[i].from.y } });
                }
            std::ranges::sort(going, { }, [&](const Going& g) { return glm::distance(g.at, eye); });
            going.resize(std::min(going.size(), kHeardPoolLoops));
            std::map<u64, audio::VoiceHandle> kept;
            for (const Going& g : going)
            {
                auto voice = sounds->pool_voices.extract(g.place);
                if (voice && engine->is_playing(voice.mapped()))
                    kept.emplace(g.place, voice.mapped());
                else
                {
                    constexpr std::array<std::string_view, 3> kLoops { "shower", "spa", "whirlpool" };
                    ++sounds->everyday_played[std::string(kLoops[g.loop])];
                    if (const auto played = play_any(engine, sounds->pool_loops[g.loop], &sounds->random, { .volume = kPoolLoopLevel, .at = g.at, .near = kPoolLoopNear.value, .far = kPoolLoopFar.value, .loop = true }); played.valid())
                        kept.emplace(g.place, played);
                }
            }
            for (const auto& [_, voice] : sounds->pool_voices)
                engine->stop(voice); // No longer going, or farther than the nearest few
            sounds->pool_voices = std::move(kept);
        }

        // Crashed trains' wrecks: heard landing, softer, and blowing up, and their fires burning where they lie.
        std::map<std::tuple<entt::entity, usize, usize>, std::pair<i32, simulation::WreckState>> wrecks_heard;
        std::map<entt::entity, audio::VoiceHandle> fires;
        const auto crash_heard = [&](glm::vec3 at, f32 level) { return audio::PlayParams { .volume = kCrashLevel * level, .at = at, .near = kCrashNear.value, .far = kCrashFar }; };
        // By ride, or none for the construction panel's test train, the wrecks of each train.
        std::vector<std::pair<entt::entity, std::span<const std::vector<simulation::Wreck>>>> crashed;
        for (const auto [e, wrecks] : r.view<const simulation::Wrecks>().each())
            crashed.emplace_back(e, wrecks.trains);
        if (scene->building.test)
            crashed.emplace_back(entt::null, std::span(&scene->building.test->wrecks, 1));
        for (const auto& [e, trains] : crashed)
        {
            std::optional<glm::vec3> fire;
            for (usize t = 0; t < trains.size(); ++t)
                for (usize k = 0; k < trains[t].size(); ++k)
                {
                    const simulation::Wreck& wreck = trains[t][k];
                    const auto key = std::tuple { e, t, k };
                    const auto was = sounds->wrecks_heard.find(key);
                    const auto [landings, state] = was != sounds->wrecks_heard.end() ? was->second : std::pair { 0, simulation::WreckState::Flying };
                    if (wreck.state == simulation::WreckState::Burning && state == simulation::WreckState::Flying)
                        play_any(engine, sounds->explosions, &sounds->random, crash_heard(wreck.at, 1));
                    else if (wreck.state == simulation::WreckState::Flying && wreck.landings > landings)
                        play_any(engine, sounds->explosions, &sounds->random, crash_heard(wreck.at, kLandingLevel));
                    if (wreck.state == simulation::WreckState::Burning)
                        fire = wreck.at;
                    wrecks_heard[key] = { wreck.landings, wreck.state };
                }
            const auto burning = sounds->fires.find(e);
            audio::VoiceHandle voice = burning != sounds->fires.end() ? burning->second : audio::VoiceHandle { };
            if (burning != sounds->fires.end())
                sounds->fires.erase(burning);
            if (!fire)
                continue;
            if (!engine->is_playing(voice))
            {
                audio::PlayParams params = crash_heard(*fire, kFireLevel);
                params.loop = true;
                voice = play_any(engine, sounds->burning, &sounds->random, params);
            }
            fires[e] = voice;
        }
        for (const auto& [_, voice] : sounds->fires)
            engine->stop(voice); // Burnt out
        sounds->fires = std::move(fires);
        sounds->wrecks_heard = std::move(wrecks_heard);

        // Riders screaming, one voice a train at most, from its first car.
        if (sounds->car_were.size() != scene->car_places.size() || seconds <= 0)
        {
            sounds->car_were.clear();
            for (const glm::mat4& place : scene->car_places)
                sounds->car_were.emplace_back(place[3]);
        }
        std::vector<std::pair<entt::entity, usize>>& trains = sounds->trains_now;
        trains.clear();
        // Whether this is the first car found of train `key`.
        const auto first_found = [&](std::pair<entt::entity, usize> key) {
            const auto at = std::ranges::lower_bound(trains, key);
            if (at != trains.end() && *at == key)
                return false;
            trains.insert(at, key);
            return true;
        };
        struct HeardTrain
        {
            std::pair<entt::entity, usize> key;
            save::model::RideIndex ride { };
            usize car = 0; ///< Its first car, in scene.cars
            glm::vec3 at { }, velocity { };
            const simulation::Coaster* train = nullptr;
        };
        std::vector<HeardTrain> heard_trains;
        heard_trains.reserve(scene->car_places.size());
        for (usize i = 0; i < scene->car_places.size() && i < scene->car_spots.size(); ++i)
        {
            const glm::vec3 at { scene->car_places[i][3] };
            const glm::vec3 velocity = seconds > 0 ? (at - sounds->car_were[i]) / seconds : glm::vec3 { 0.0f };
            sounds->car_were[i] = at;
            const rct3::park::ride::CarSpot spot = scene->car_spots[i];
            const entt::entity ride = spot.ride.value < scene->ride_entities.size() ? scene->ride_entities[spot.ride.value] : entt::null;
            const auto* fleet = ride != entt::null ? r.try_get<simulation::Trains>(ride) : nullptr;
            if (fleet == nullptr || spot.train >= fleet->trains.size() || !first_found({ ride, spot.train }))
                continue;
            heard_trains.push_back({ { ride, spot.train }, spot.ride, i, at, velocity, &fleet->trains[spot.train] });
            const std::vector<entt::entity>& riders = fleet->riders[spot.train];
            audio::VoiceHandle& voice = sounds->train_voices[{ ride, spot.train }];
            if (engine->is_playing(voice))
                engine->set_voice_place(voice, at, velocity);
            if (riders.empty() || !fleet->trains[spot.train].running || engine->is_playing(voice))
                continue;
            std::bernoulli_distribution scream(std::min(audio::screams_per_second(fleet->trains[spot.train].speed, -velocity.y) * seconds, 1.0f));
            if (!scream(sounds->random))
                continue;
            // A rider picked at random leads, joined by the rest when there are a few.
            const entt::entity lead = riders[std::uniform_int_distribution<usize>(0, riders.size() - 1)(sounds->random)];
            const auto* visitor = r.try_get<simulation::Visitor>(lead);
            const usize woman = visitor != nullptr && visitor->female ? 1 : 0;
            voice = play_any(engine, sounds->screams[(riders.size() >= 3 ? 2 : 0) + woman], &sounds->random, audio::heard(at, kScreamLevel));
            engine->set_voice_place(voice, at, velocity);
        }

        // The trains themselves, the nearest few: running loops crossing over with speed, the chain while on a
        // lift, and a sound as each sets off and comes in.
        // The train ridden along in comes first: the first car it is placed by can lie farther than other trains.
        std::optional<std::pair<entt::entity, usize>> ridden;
        if (scene->riding && *scene->riding < scene->car_spots.size())
            if (const rct3::park::ride::CarSpot spot = scene->car_spots[*scene->riding]; spot.ride.value < scene->ride_entities.size())
                ridden = std::pair(scene->ride_entities[spot.ride.value], spot.train);
        std::ranges::sort(heard_trains, { }, [&](const HeardTrain& t) { return std::pair(t.key != ridden, glm::distance(t.at, eye)); });
        for (usize i = 0; i < heard_trains.size(); ++i)
        {
            const HeardTrain& t = heard_trains[i];
            const auto [slot, fresh] = sounds->train_sounds.try_emplace(t.key);
            TrainSounds& train = slot->second;
            if (fresh)
                train = { .set = t.ride.value < scene->rides.rides.size() ? audio::track_sound_set(scene->rides.rides[t.ride.value].base.overlay_path) : audio::TrackSoundSet::None, .was_running = t.train->running };
            train.heard_now = true;
            const auto& kit = sounds->track_sounds[static_cast<usize>(train.set)];
            const f32 level = i < audio::kHeardTrains ? kRideLevel : 0.0f;
            const auto params = [&](f32 gain) { return audio::PlayParams { .volume = gain, .at = t.at, .near = audio::kRideNear.value, .far = audio::kRideFar.value }; };
            const auto sound = [&](audio::TrackSound which) -> const std::optional<audio::SoundBuffer>& { return kit[static_cast<usize>(which)]; };

            using enum audio::TrackSound;
            if (t.train->running != train.was_running && level > 0)
                if (const auto& shot = sound(t.train->running ? Start : Stop))
                    (void)engine->play(&*shot, params(level));
            train.was_running = t.train->running;

            // A loop at `gain`, started when it is heard and stopped when it is not.
            const auto keep = [&](audio::VoiceHandle& voice, const std::optional<audio::SoundBuffer>& loop, f32 gain) {
                if (gain <= 0 || !loop)
                {
                    engine->stop(voice);
                    voice = { };
                    return;
                }
                if (!engine->is_playing(voice))
                {
                    audio::PlayParams p = params(gain);
                    p.loop = true;
                    const auto played = engine->play(&*loop, p);
                    voice = played ? *played : audio::VoiceHandle { };
                }
                engine->set_voice_volume(voice, gain);
                engine->set_voice_place(voice, t.at, t.velocity);
            };
            const audio::RunningMix mix = audio::running_mix(t.train->running ? t.train->speed : 0.0f, { .med = sound(Med).has_value(), .fast = sound(Fast).has_value() });
            keep(train.running[0], sound(Slow), level * mix.slow);
            keep(train.running[1], sound(Med), level * mix.med);
            keep(train.running[2], sound(Fast), level * mix.fast);

            // The chain comes in as the train reaches the lift and dies away once all of it is off.
            const bool chained = t.train->running && simulation::on_chain(t.train);
            train.chain_off = chained ? units::Seconds { } : train.chain_off + elapsed;
            const bool was_playing = engine->is_playing(train.chain);
            keep(train.chain, sound(Chain), chained || (was_playing && train.chain_off < kChainFade) ? level : 0.0f);
            if (chained && !was_playing && engine->is_playing(train.chain))
            {
                engine->fade_voice(train.chain, 0, 0);
                engine->fade_voice(train.chain, 1, kChainFade.value);
            }
            else if (!chained)
                engine->fade_voice(train.chain, 0, std::max(kChainFade - train.chain_off, units::Seconds { }).value);

            // Water: a splash as the first car splashes through water, louder the harder, then the plume loop for a
            // few seconds.
            if (t.car < scene->car_waters.size())
            {
                const rct3::park::CarWater& water = scene->car_waters[t.car];
                if (train.splashes && water.splashes != *train.splashes)
                {
                    if (const auto& splash = sound(WaterSplash); splash && level > 0)
                        (void)engine->play(&*splash, params(level * kSplashLevels[std::min<usize>(water.strength, 2)]));
                    train.plume_left = kPlume;
                }
                train.splashes = water.splashes;
            }
            train.plume_left = std::max(units::Seconds { }, train.plume_left - elapsed);
            keep(train.plume, sound(WaterPlume), train.plume_left > units::Seconds { } ? level : 0.0f);
        }
        silence_trains(engine, sounds); // Trains no longer there

        // Flat rides, and animated scenery with a sound table. Each entry of a ride's item's sound table runs the
        // script of the motion playing, from its start each time the motion changes or comes round again; the nearest
        // few rides are heard, and the nearest few scenery items, which loop their first motion. While a ride runs
        // wild enough, a few of its riders scream at a time, a new voice as soon as one ends.
        struct HeardRide
        {
            const ParkScene::BonedRide* boned = nullptr;
            const rct3::park::object::ObjectModel* model = nullptr;
            f32 distance = 0;
        };
        std::vector<HeardRide> flat_rides;
        flat_rides.reserve(scene->boned_rides.size());
        for (const ParkScene::BonedRide& boned : scene->boned_rides)
            if (!boned.gate)
                if (const auto model = scene->models.find(rct3::park::object::model_ref(&scene->objects[boned.object.value])); model != scene->models.end() && (boned.ride != entt::null || !model->second.sounds.empty()))
                    flat_rides.push_back({ &boned, &model->second, glm::distance(glm::vec3(boned.placed[3]), eye) });
        std::ranges::sort(flat_rides, { }, &HeardRide::distance);
        usize rides_ranked = 0;
        usize scenery_ranked = 0;
        constexpr usize kNoMotion = std::numeric_limits<usize>::max();            // Has no script, so nothing sounds
        constexpr units::Seconds kWhole { std::numeric_limits<f32>::infinity() }; // Past every step of a script
        for (usize i = 0; i < flat_rides.size(); ++i)
        {
            const ParkScene::BonedRide& boned = *flat_rides[i].boned;
            const auto& entries = flat_rides[i].model->sounds;
            const glm::vec3 at(boned.placed[3]);
            const bool scenery = boned.ride == entt::null;
            // Scenery's loop is timed here, as it is drawn: its bones are not moved while it is out of view, but it is heard.
            rct3::park::MotionAt playing = boned.playing;
            if (scenery)
                playing = rct3::park::flat_ride_motion(flat_rides[i].model->animation_seconds, 0, 0, false, scene->park_clock + scene->objects[boned.object.value].motion_time.value);
            if (scenery && flat_rides[i].model->category == std::to_underlying(rct3::park::ItemCategory::RideEvent))
            {
                // Silent at rest, and its script begins as a train sets it off.
                const auto into = simulation::event_motion(&r, scene->objects[boned.object.value].id);
                playing = { .motion = kNoMotion };
                if (into)
                    playing = { 0, into->value };
            }
            const std::pair key { boned.ride, scenery ? usize { boned.object.value } : usize { } };
            // A second part of a ride already heard in this update is heard afresh and then forgotten: only the first is kept.
            const auto [slot, added] = sounds->flat_rides.try_emplace(key);
            FlatRideSounds spare;
            const bool fresh = added || slot->second.heard_now;
            FlatRideSounds& ride = added || !slot->second.heard_now ? slot->second : spare;
            if (fresh)
                ride = { .entries = std::vector<FlatRideSounds::Entry>(entries.size()), .playing = playing };
            ride.heard_now = true;
            const bool heard = (scenery ? scenery_ranked++ < kHeardScenery : rides_ranked++ < kHeardFlatRides) && flat_rides[i].distance < kFlatRideFar.value;
            bool aloud = false; // Catching up runs scripts without playing their sounds

            // Runs each entry's script for `motion` up to `until`.
            const auto run = [&](usize motion, units::Seconds until) {
                for (usize k = 0; k < entries.size() && k < ride.entries.size(); ++k)
                {
                    FlatRideSounds::Entry& entry = ride.entries[k];
                    const std::span<const ovl::SoundStep> script = motion < entries[k].scripts.size() ? std::span(entries[k].scripts[motion]) : std::span<const ovl::SoundStep> { };
                    while (const auto cue = audio::next_cue(script, &entry.play, until))
                    {
                        if (*cue == ovl::SoundCue::Stop)
                        {
                            entry.loop.reset();
                            engine->stop(std::exchange(entry.voice, { }));
                            continue;
                        }
                        const auto& names = entries[k].names;
                        if (names.empty())
                            continue;
                        const usize pick = std::uniform_int_distribution<usize>(0, names.size() - 1)(sounds->random);
                        const PackSound* sound = pack_sound(sounds, names[pick]);
                        if (sound == nullptr || (sound->loops && entry.loop))
                            continue; // Silence, or a loop already going: one loop an entry
                        if (sound->loops)
                            entry.loop = pick;
                        if (aloud)
                        {
                            const auto played = engine->play(&sound->buffer, { .volume = 0, .at = at, .near = kFlatRideNear.value, .far = kFlatRideFar.value, .loop = sound->loops });
                            entry.voice = played ? *played : audio::VoiceHandle { };
                            if (played && scenery)
                                ++sounds->scenery_played[names[pick]];
                        }
                    }
                }
            };
            const auto restart = [&] {
                for (FlatRideSounds::Entry& entry : ride.entries)
                    audio::restart_script(&entry.play, kWhole);
            };
            // First heard partway through a ride: what its start set going is still going.
            if (fresh && playing.motion > rct3::park::kRideStarting && playing.motion <= rct3::park::kRideStopping)
                for (usize motion = rct3::park::kRideStarting; motion < playing.motion; ++motion)
                {
                    run(motion, kWhole);
                    restart();
                }
            aloud = heard;
            if (playing.motion != ride.playing.motion || playing.seconds < ride.playing.seconds)
            {
                run(ride.playing.motion, kWhole);
                restart();
            }
            ride.playing = playing;
            const units::Seconds now { ride.playing.seconds };
            run(ride.playing.motion, now);
            for (usize k = 0; k < entries.size() && k < ride.entries.size(); ++k)
            {
                FlatRideSounds::Entry& entry = ride.entries[k];
                if (!heard)
                {
                    engine->stop(std::exchange(entry.voice, { }));
                    continue;
                }
                if (entry.loop && !engine->is_playing(entry.voice))
                    if (const PackSound* sound = pack_sound(sounds, entries[k].names[*entry.loop]))
                    {
                        const auto played = engine->play(&sound->buffer, { .volume = 0, .at = at, .near = kFlatRideNear.value, .far = kFlatRideFar.value, .loop = true });
                        entry.voice = played ? *played : audio::VoiceHandle { };
                    }
                engine->set_voice_volume(entry.voice, kRideLevel * std::max(entry.play.volume.at(now), 0.0f));
                engine->set_voice_pitch(entry.voice, std::clamp(entry.play.pitch.at(now), kLowestScriptPitch, audio::kMaxPitch));
            }

            // Its riders' screams, not a show's audience's.
            const auto* cycle = scenery ? nullptr : r.try_get<simulation::CycleRide>(boned.ride);
            const auto* attraction = cycle != nullptr ? r.try_get<simulation::Attraction>(boned.ride) : nullptr;
            const bool show = attraction != nullptr && std::ranges::find(scene->shows, attraction->saved, &save::model::RideShow::ride) != scene->shows.end();
            const bool screaming = cycle != nullptr && cycle->phase == simulation::RidePhase::Running && cycle->intensity.value >= audio::kScreamingIntensity.value && !cycle->riders.empty() && !show;
            if (!heard)
                for (audio::VoiceHandle& voice : ride.screams)
                    engine->stop(std::exchange(voice, { }));
            else if (screaming)
            {
                audio::ScreamingRiders riders;
                for (const entt::entity rider : cycle->riders)
                {
                    const auto* visitor = r.try_get<simulation::Visitor>(rider);
                    ++(visitor != nullptr && visitor->female ? riders.women : riders.men);
                }
                std::uniform_real_distribution<f32> roll(0.0f, 1.0f);
                std::uniform_real_distribution<f32> pitch(kScreamLowestPitch, kScreamHighestPitch);
                for (audio::VoiceHandle& voice : ride.screams)
                    if (!engine->is_playing(voice))
                    {
                        const audio::Screamers who = audio::pick_screamers(&riders, roll(sounds->random));
                        voice = play_any(engine, sounds->screams[static_cast<usize>(who)], &sounds->random, { .volume = kScreamLevel, .pitch = pitch(sounds->random), .at = at, .near = kScreamNear.value, .far = kScreamFar.value });
                    }
            }
        }
        std::erase_if(sounds->flat_rides, [&](auto& entry) {
            FlatRideSounds& ride = entry.second;
            if (std::exchange(ride.heard_now, false))
                return false;
            for (FlatRideSounds::Entry& e : ride.entries)
                engine->stop(e.voice);
            for (const audio::VoiceHandle voice : ride.screams)
                engine->stop(voice);
            return true; // A ride no longer there
        });
    }

    void stop_park_sounds(audio::AudioEngine* engine, ParkSounds* sounds)
    {
        (void)engine->set_pitch_shift(1.0f);
        if (sounds->show_music)
            sounds->show_music->stop(engine);
        sounds->show_music.reset();
        sounds->show_track.clear();
        for (const audio::VoiceHandle voice : sounds->chatter_voices)
            engine->stop(voice);
        for (const auto& [_, voice] : sounds->train_voices)
            engine->stop(voice);
        for (const audio::VoiceHandle voice : sounds->waterfall_voices)
            engine->stop(voice);
        sounds->waterfall_voices.clear();
        for (const auto& [_, voice] : sounds->fires)
            engine->stop(voice);
        sounds->fires.clear();
        for (const audio::VoiceHandle voice : sounds->rain_voices)
            engine->stop(voice);
        engine->stop(sounds->rumble);
        silence_trains(engine, sounds);
        silence_flat_rides(engine, sounds);
        sounds->flat_rides.clear();
        stop_ride_music(engine, sounds);
        for (const auto& [_, voice] : std::exchange(sounds->pool_voices, { }))
            engine->stop(voice);
        sounds->everyday_watch = { }; // What goes on in the next park opened has not just happened
    }

} // namespace rct3::scene::park
