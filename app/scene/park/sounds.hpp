// SPDX-License-Identifier: GPL-3.0-or-later
//
// The park's people heard from the camera, by the rules of audio/park_voices.hpp: the chatter of the crowd
// about the point looked at, a guest's cheer, laugh or retching as they show how they feel, a diver's splash, and screams from
// the riders of a train going fast or dropping, the trains themselves by the rules of audio/ride_sounds.hpp, and
// the roar of each waterfall, and a firework display's music while it plays. Flat rides and animated scenery are heard by
// the rules of audio/sound_scripts.hpp, the nearest few of each, and each open ride's music from its entrance (audio/ride_sounds.hpp). Particle effects are heard by the
// sounds they name (fireworks launching and bursting), from where each began. The park's everyday happenings are
// heard where they happen (simulation/everyday_sounds.hpp): a cry of surprise, a bench breaking, a ride breaking
// down, a pool slide's rider setting off and splashing down, a stall's till as it sells, and the nearest few showers
// and spa pools in use and whirlpools drawn on the water, for as long as they go on.
// Building is heard too, not placed in the world: a thump each time something is put down (a ride, stall, piece of
// track, scenery, structure or pool work), at most one in a short while; paths, fences and taking things away are
// silent. A stroke shaping the ground rumbles once, as loud as land_tools.hpp says, until it ends.
// The sounds come from the game's overlays by name; whatever it
// does not have stays quiet. All follow the game volume and, but for building's, hush while the park is paused, and are heard muffled while the eye is under water.
#pragma once

#include "audio/audio.hpp"
#include "audio/music_player.hpp"
#include "audio/ride_sounds.hpp"
#include "audio/sound_scripts.hpp"
#include "config/game/install.hpp"
#include "core/types.hpp"
#include "ovl/overlay.hpp"
#include "ovl/sound.hpp"
#include "park/bone_poses.hpp"
#include "simulation/crash.hpp"
#include "simulation/entt.hpp"
#include "simulation/everyday_sounds.hpp"
#include "strings/ascii.hpp"
#include "units/units.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <glm/vec3.hpp>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace rct3::scene::park
{

    struct ParkScene;

    /// What one train is heard making.
    struct TrainSounds
    {
        audio::TrackSoundSet set = audio::TrackSoundSet::None;
        std::array<audio::VoiceHandle, 3> running; ///< Slow, medium, fast
        audio::VoiceHandle chain;
        units::Seconds chain_off;        ///< Since the train left the chain, while its loop fades
        bool was_running = false;        ///< Last update, to hear it set off and come in
        audio::VoiceHandle plume;        ///< The water plume loop after a splash
        units::Seconds plume_left;       ///< What it has left
        std::optional<u32> splashes { }; ///< Times its first car had splashed when last heard
        bool heard_now = false;          ///< Heard in this update; a train that is not is let go after it
    };

    /// What one flat ride is heard making.
    struct FlatRideSounds
    {
        /// One entry of its item's sound table.
        struct Entry
        {
            audio::ScriptPlay play { };
            std::optional<usize> loop { }; ///< Of the entry's sounds, a looping one its script started and has not stopped
            audio::VoiceHandle voice { };  ///< The sound started last
        };
        std::vector<Entry> entries { };
        rct3::park::MotionAt playing { }; ///< When last heard
        std::array<audio::VoiceHandle, audio::kScreamVoices> screams { };
        bool heard_now = false; ///< Heard in this update; a ride that is not is let go after it
    };

    /// A sound of the game's sound packs, made when first played.
    struct PackSound
    {
        audio::SoundBuffer buffer { };
        bool loops = false;
    };

    /// A ride tune playing, and how loud it was last set.
    struct RideMusic
    {
        audio::MusicPlayer player;
        f32 volume = 0;
    };

    struct ParkSounds
    {
        std::vector<audio::SoundBuffer> chatter;
        std::vector<audio::SoundBuffer> whoops; ///< Men's cheers
        std::vector<audio::SoundBuffer> cheers; ///< Women's and children's
        std::vector<audio::SoundBuffer> laughs;
        std::array<std::vector<audio::SoundBuffer>, 3> retches;                    ///< A child's, a woman's, a man's
        std::array<std::vector<audio::SoundBuffer>, 4> screams;                    ///< A man alone, a woman alone, men, women
        std::array<audio::VoiceHandle, 2> chatter_voices;                          ///< Overlapping, so the chatter never stops
        std::vector<entt::entity> heard;                                           ///< Guests whose gesture was heard, sorted
        std::vector<audio::VoiceHandle> animal_voices;                             ///< Animal calls still heard
        std::array<std::vector<audio::SoundBuffer>, 2> dives;                      ///< Going under off a small board, and off a high one
        std::vector<entt::entity> under;                                           ///< Divers coming back up, their splash heard, sorted
        std::vector<entt::entity> people_now;                                      ///< Scratch: the guests or divers found in this update
        std::vector<std::pair<entt::entity, usize>> trains_now;                    ///< Scratch: the trains found in this update, by ride and train, sorted
        std::map<std::pair<entt::entity, usize>, audio::VoiceHandle> train_voices; ///< By ride and train
        /// Each set's sounds, by audio::TrackSound; nothing where the set lacks one.
        std::array<std::array<std::optional<audio::SoundBuffer>, audio::kTrackSounds>, audio::kTrackSoundSets> track_sounds;
        std::map<std::pair<entt::entity, usize>, TrainSounds> train_sounds; ///< By ride and train
        std::vector<glm::vec3> car_were;                                    ///< By car, where last heard
        std::vector<audio::SoundBuffer> waterfall_loops;
        std::vector<audio::VoiceHandle> waterfall_voices; ///< By waterfall of the park
        std::vector<audio::SoundBuffer> explosions;       ///< Of crashed trains' wrecks
        std::vector<audio::SoundBuffer> burning;          ///< Loops of their fires
        /// Of each wreck, by ride, train and car: its landings and state when last heard.
        std::map<std::tuple<entt::entity, usize, usize>, std::pair<i32, simulation::WreckState>> wrecks_heard;
        std::map<entt::entity, audio::VoiceHandle> fires;      ///< By ride: the loop of its burning wrecks
        std::array<std::optional<audio::SoundBuffer>, 3> rain; ///< Loops of light rain, heavy rain and a storm
        std::array<audio::VoiceHandle, 3> rain_voices;
        std::vector<audio::SoundBuffer> thunder;
        std::vector<audio::SoundBuffer> thumps;    ///< Of something put down
        u32 built_heard = 0;                       ///< ParkScene::built when last looked at
        std::optional<audio::SoundBuffer> fanfare; ///< Of a level won
        u32 levels_heard = 0;                      ///< ParkScene::levels_won when last looked at
        u32 darts_fired_heard = 0;                 ///< ParkScene::darts_fired when last looked at
        u32 darts_hit_heard = 0;                   ///< ParkScene::darts_hit when last looked at
        audio::VoiceHandle helicopter;             ///< Its loop while the DartCam is on
        bool helicopter_on = false;
        std::vector<audio::SoundBuffer> rumbles; ///< Of the ground being shaped
        audio::VoiceHandle rumble;
        bool rumbling = false; ///< A stroke's rumble was started; one a stroke, though it ends first
        units::Seconds since_thump { 1 };
        std::map<std::string, audio::SoundBuffer, strings::LessIgnoringCase> effect_sounds; ///< By the names effects give
        std::filesystem::path music_folder;                                                 ///< The game's; empty without one
        std::optional<audio::MusicPlayer> show_music;                                       ///< A firework display's
        std::string show_track;                                                             ///< The file it was started from
        std::minstd_rand random;
        /// The game's sound packs flat rides name their sounds from, and their sounds, kept to make one when it is first played.
        std::vector<ovl::Overlay> sound_packs;
        std::vector<std::vector<ovl::SoundItem>> pack_sounds;                                        ///< By pack
        std::map<std::string, std::optional<PackSound>, strings::LessIgnoringCase> pack_sounds_made; ///< Nothing where no pack has it
        /// By ride, and for animated scenery (no ride) by its placed object as well.
        std::map<std::pair<entt::entity, usize>, FlatRideSounds> flat_rides;
        std::map<std::string, u32, strings::LessIgnoringCase> scenery_played;   ///< Sounds animated scenery started, by name, since the park opened
        std::map<std::string, RideMusic, strings::LessIgnoringCase> ride_music; ///< By track, one for all rides playing it
        std::set<std::string, strings::LessIgnoringCase> broken_tracks;         ///< That would not play, not tried again
        // The park's everyday happenings (simulation/everyday_sounds.hpp) and each pool whirlpool drawn on the water.
        simulation::EverydayWatch everyday_watch;
        simulation::EverydayHeard everyday;
        std::array<std::vector<audio::SoundBuffer>, 4> surprises; ///< By simulation::Crier
        std::vector<audio::SoundBuffer> bench_breaks;
        std::vector<audio::SoundBuffer> malfunctions;
        std::vector<audio::SoundBuffer> slides;
        std::vector<audio::SoundBuffer> slide_splashes;
        std::vector<audio::SoundBuffer> tills;                     ///< A stall ringing up a sale
        std::array<std::vector<audio::SoundBuffer>, 3> pool_loops; ///< A shower's, a spa pool's (by simulation::PoolLoop) and a whirlpool's
        std::map<u64, audio::VoiceHandle> pool_voices;             ///< By simulation::PoolLoopAt::place, and the whirlpools after
        std::map<std::string, u32> everyday_played;                ///< Of each kind, since the park opened, heard or not, for scripts
    };

    [[nodiscard]] ParkSounds load_park_sounds(const config::game::GameInstall* install, u32 seed);
    /// Plays what is heard in `scene` now, `elapsed` after the last update.
    void update_park_sounds(audio::AudioEngine* engine, ParkSounds* sounds, const ParkScene* scene, units::Seconds elapsed);
    void stop_park_sounds(audio::AudioEngine* engine, ParkSounds* sounds);

} // namespace rct3::scene::park
