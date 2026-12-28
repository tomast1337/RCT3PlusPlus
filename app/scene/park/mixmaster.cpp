// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/park/mixmaster.hpp"

#include "audio/ride_sounds.hpp"
#include "audio/waveform.hpp"
#include "logging/log.hpp"
#include "particles/display.hpp"
#include "particles/show_effect.hpp"
#include "scene/park/fireworks.hpp"
#include "scene/park/scene.hpp"
#include "strings/ascii.hpp"
#include "strings/unicode.hpp"
#include "ui/game_style.hpp"
#include "ui/interface_assets.hpp"
#include "ui/screens/mixmaster/sequencer.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string_view>
#include <utility>

namespace rct3::scene::park
{

    namespace
    {

        constexpr std::string_view kDisplaysName = "mixmaster_displays";
        constexpr std::string_view kSequencerName = "mixmaster_sequencer";
        constexpr std::string_view kPaletteName = "mixmaster_palette";
        /// Where a new display's effects come from in the install, and their files' extension, by particles::ShotKind.
        /// shortcut: the install's effects only; read the player's own folders too once they can be made.
        constexpr std::array<std::pair<std::string_view, std::string_view>, 3> kEffectFolders { { { "Fireworks", ".frw" }, { "Lasers", ".las" }, { "WaterJets", ".wjt" } } };
        constexpr u32 kAllMonths = 0xfff;
        constexpr i32 kNewStartMinutes = 21 * 60; ///< Chosen by eye: a new display starts at nine in the evening

        ui::screens::mixmaster::SequencerStyle sequencer_style(const ui::Palette* palette)
        {
            ui::screens::mixmaster::SequencerStyle s;
            s.window = ui::game_skins::window_style(palette);
            s.button = std::string(ui::game_skins::kTextButton);
            s.tabs = ui::game_skins::tabs_style(palette);
            s.list = ui::game_skins::list_box_style(palette);
            s.list_bar = ui::game_skins::scroll_bar_style(palette, ui::widgets::Orientation::Vertical);
            s.back = palette->sequencer_back;
            s.stripe = palette->sequencer_stripe;
            s.rule = palette->sequencer_rule;
            s.rule_text = palette->sequencer_rule_text;
            s.wave = palette->sequencer_wave;
            s.marker = palette->sequencer_marker;
            s.picked = palette->sequencer_picked;
            s.label = palette->text;
            return s;
        }

        std::u16string text(const ui::InterfaceAssets* assets, std::string_view key)
        {
            return std::u16string(assets->strings->get(key));
        }

        /// The shots of `display` as the timeline shows them.
        std::vector<ui::screens::mixmaster::TimelineShot> timeline_shots(ParkScene* scene, const particles::Display* display)
        {
            std::vector<ui::screens::mixmaster::TimelineShot> shots;
            for (const particles::Shot& shot : display->shots)
            {
                f32 length = 0;
                if (shot.kind == particles::ShotKind::Laser && shot.laser)
                    length = shot.laser->seconds;
                else if (shot.kind == particles::ShotKind::WaterJet && shot.jet)
                    length = shot.jet->seconds;
                else if (scene->particles.library)
                    if (const particles::Effect* effect = scene->particles.library->effect(shot.effect))
                        length = effect->lifetime;
                const bool tied = shot.launcher < display->launchers.size() && display->launchers[shot.launcher].placed && std::ranges::contains(scene->objects, *display->launchers[shot.launcher].placed, &save::model::PlacedObject::id);
                shots.push_back({ .seconds = shot.seconds, .length = length, .lane = shot.lane, .kind = shot.kind, .label = strings::to_utf16(shot.effect), .tied = tied });
            }
            return shots;
        }

        /// A shot of the effect in file `path`, of kind `kind`; none when a laser or water jet file cannot be read.
        std::optional<particles::Shot> shot_of(particles::ShotKind kind, const std::filesystem::path* path)
        {
            particles::Shot shot { .kind = kind, .effect = path->stem().string() };
            if (kind == particles::ShotKind::Firework)
                return shot;
            std::ifstream in(*path, std::ios::binary);
            const std::vector<char> chars { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
            const auto bytes = std::as_bytes(std::span(chars));
            if (kind == particles::ShotKind::Laser)
            {
                auto laser = particles::read_laser(bytes);
                if (!laser)
                    return std::nullopt;
                shot.laser = std::move(*laser);
            }
            else
            {
                auto jet = particles::read_water_jet(bytes);
                if (!jet)
                    return std::nullopt;
                shot.jet = std::move(*jet);
            }
            return shot;
        }

    } // namespace

    void open_mixmaster(ParkScene* scene, const ui::InterfaceAssets* assets)
    {
        ui::Desktop& desktop = *scene->desktop;
        if (desktop.root().find(kDisplaysName))
            return;
        const auto style = sequencer_style(&assets->palette);
        std::vector<std::u16string> tunes = scene->tune_labels;
        auto& window = desktop.root().add<ui::screens::mixmaster::DisplaysWindow>(std::string(kDisplaysName), &style, text(assets, "FireworkMaster_Displays_TT"), std::array { text(assets, "TT_FireworkDisplaysWindow_AddDisplay"), text(assets, "TT_FireworkDisplaysWindow_RemoveDisplay"), text(assets, "TT_FireworkDisplaysWindow_EditDisplay") }, text(assets, "FireworkMaster_SelectMusic_TT"), std::move(tunes));
        window.icon = "ParkInfoDialogIcon_Fireworks";
    }

    void update_mixmaster(ParkScene* scene, const ui::InterfaceAssets* assets)
    {
        ui::Desktop& desktop = *scene->desktop;
        ParkMixMaster& mix = scene->mixmaster;
        ParkFireworks& fireworks = scene->fireworks;
        const auto style = sequencer_style(&assets->palette);
        auto sequencer = desktop.root().find_as<ui::screens::mixmaster::SequencerWindow>(kSequencerName);
        if (mix.editing && (!sequencer || sequencer->closing() || *mix.editing >= fireworks.displays.size()))
        {
            mix.editing.reset();
            if (sequencer)
                sequencer->close();
            if (auto palette = desktop.root().find(kPaletteName))
                palette->close();
            sequencer = std::nullopt;
        }

        // 1. The Displays window: adding, removing, the music, and opening one in the sequencer.
        if (auto displays = desktop.root().find_as<ui::screens::mixmaster::DisplaysWindow>(kDisplaysName); displays && !displays->closing())
        {
            const auto picked = displays->picked();
            if (const auto command = displays->take_command())
            {
                using enum ui::screens::mixmaster::DisplaysWindow::Command;
                if (*command == Add)
                {
                    fireworks.displays.push_back({ .name = strings::to_utf8(text(assets, "FireworkDisplayDefaultName")), .months = kAllMonths, .start_minutes = kNewStartMinutes });
                    fireworks.played_today.push_back(0);
                    fireworks.posted_message.push_back(0);
                }
                else if (*command == Remove && picked && *picked < fireworks.displays.size())
                {
                    // The displays after it move up, so none may be playing by its old place.
                    stop_park_display(scene);
                    fireworks.displays.erase(fireworks.displays.begin() + static_cast<std::ptrdiff_t>(*picked));
                    fireworks.played_today.erase(fireworks.played_today.begin() + static_cast<std::ptrdiff_t>(*picked));
                    fireworks.posted_message.erase(fireworks.posted_message.begin() + static_cast<std::ptrdiff_t>(*picked));
                    if (sequencer)
                        sequencer->close();
                    mix.editing.reset();
                    sequencer = std::nullopt;
                }
                else if (*command == Edit && picked && *picked < fireworks.displays.size())
                {
                    if (sequencer)
                        sequencer->close();
                    mix.editing = *picked;
                    sequencer = desktop.root().add<ui::screens::mixmaster::SequencerWindow>(
                        std::string(kSequencerName), &style, strings::to_utf16(fireworks.displays[*picked].name), std::array { text(assets, "TT_GUI2_FireworkDisplayDialog_Play"), text(assets, "TT_GUI2_FireworkDisplayDialog_Pause"), text(assets, "TT_GUI2_FireworkDisplayDialog_Stop"), text(assets, "TT_GUI2_FireworkDisplayDialog_IncreaseTimeScale"), text(assets, "TT_GUI2_FireworkDisplayDialog_DecreaseTimeScale"), text(assets, "FireworkMaster_Wave_TT") });
                    sequencer->icon = "ParkInfoDialogIcon_Fireworks";
                }
            }
            if (const auto tune = displays->take_music(); tune && picked && *picked < fireworks.displays.size())
                fireworks.displays[*picked].music_file = audio::tune_file(*tune + 1, scene->tunes);
            std::vector<std::u16string> names;
            for (const particles::Display& d : fireworks.displays)
                names.push_back(strings::to_utf16(d.name));
            displays->set_displays(std::move(names));
            if (const auto now = displays->picked(); now && *now < fireworks.displays.size())
            {
                const usize tune = audio::tune_of(fireworks.displays[*now].music_file, scene->tunes);
                displays->set_music(tune == 0 ? std::nullopt : std::optional(tune - 1));
            }
        }

        if (!sequencer || !mix.editing)
            return;
        // 2. The sequencer: the player's edits, then the show as it stands.
        const usize which = *mix.editing;
        particles::Display& display = fireworks.displays[which];
        ui::screens::mixmaster::Timeline& timeline = sequencer->timeline();
        // An edit changes the shots under a show playing, so the show stops for it.
        const auto edited = [&] {
            if (std::ranges::contains(fireworks.playing, which, &ParkFireworks::Playing::display))
                stop_park_display(scene);
        };
        if (const auto add = timeline.take_add())
        {
            mix.adding_at = add->seconds;
            mix.adding_lane = add->lane;
            if (!mix.effects_read)
            {
                mix.effects_read = true;
                for (usize k = 0; k < kEffectFolders.size(); ++k)
                {
                    std::error_code missing;
                    for (const auto& file : std::filesystem::directory_iterator(assets->install->root() / kEffectFolders[k].first, missing))
                        if (strings::equals_ignoring_case(file.path().extension().string(), kEffectFolders[k].second))
                            mix.effects[k].push_back(file.path());
                    std::ranges::sort(mix.effects[k]);
                }
            }
            if (!desktop.root().find(kPaletteName))
            {
                std::array<std::vector<std::u16string>, 3> names;
                for (usize k = 0; k < names.size(); ++k)
                    for (const std::filesystem::path& path : mix.effects[k])
                        names[k].push_back(path.stem().u16string());
                auto& palette = desktop.root().add<ui::screens::mixmaster::EffectPalette>(std::string(kPaletteName), &style, text(assets, "FireworkMaster_MixMaster_TT"), std::array { text(assets, "Mixmaster_EffectType0"), text(assets, "Mixmaster_EffectType1"), text(assets, "Mixmaster_EffectType2") }, std::move(names), text(assets, "SMB_Label_OK"));
                palette.icon = "ParkInfoDialogIcon_Fireworks";
            }
        }
        if (auto palette = desktop.root().find_as<ui::screens::mixmaster::EffectPalette>(kPaletteName))
        {
            if (const auto pick = palette->take_pick(); pick && mix.adding_at)
            {
                const auto kind = std::to_underlying(pick->kind);
                if (auto shot = pick->effect < mix.effects[kind].size() ? shot_of(pick->kind, &mix.effects[kind][pick->effect]) : std::nullopt)
                {
                    edited();
                    // A new shot fires from the display's launcher that stands nowhere until it is tied to one.
                    auto unplaced = std::ranges::find(display.launchers, std::optional<u64> { }, &particles::Launcher::placed);
                    if (unplaced == display.launchers.end())
                        unplaced = display.launchers.insert(display.launchers.end(), particles::Launcher { });
                    shot->launcher = static_cast<usize>(unplaced - display.launchers.begin());
                    shot->seconds = *mix.adding_at;
                    shot->lane = mix.adding_lane;
                    timeline.picked = particles::add_shot(&display, std::move(*shot));
                }
                else
                    logging::logger("fireworks").warning("cannot read effect {}", mix.effects[kind].at(pick->effect).string());
                mix.adding_at.reset();
                palette->close();
            }
            if (palette->closing())
                mix.adding_at.reset();
        }
        if (const auto move = timeline.take_move(); move && move->shot < display.shots.size())
        {
            edited();
            timeline.picked = particles::move_shot(&display, move->shot, move->seconds, move->lane);
        }
        if (timeline.take_remove() && timeline.picked && *timeline.picked < display.shots.size())
        {
            edited();
            display.shots.erase(display.shots.begin() + static_cast<std::ptrdiff_t>(*timeline.picked));
            timeline.picked.reset();
        }
        const bool was_playing = std::ranges::contains(fireworks.playing, which, &ParkFireworks::Playing::display);
        if (const auto seek = timeline.take_seek())
        {
            timeline.marker = *seek;
            if (was_playing)
                (void)start_park_display(scene, which, units::Seconds { *seek });
        }
        if (const auto command = sequencer->take_command())
        {
            using enum ui::screens::mixmaster::SequencerWindow::Command;
            if (*command == Play)
                (void)start_park_display(scene, which, units::Seconds { timeline.marker });
            else
                stop_park_display(scene);
            if (*command == Stop)
                timeline.marker = 0;
        }
        // The marker follows the show while it plays.
        const auto now = std::ranges::find(fireworks.playing, which, &ParkFireworks::Playing::display);
        if (now != fireworks.playing.end())
            timeline.marker = now->run.seconds;
        sequencer->set_playing(now != fireworks.playing.end());
        timeline.shots = timeline_shots(scene, &display);
        // The music's waveform, read again when the display's music changes.
        // shortcut: the whole track is read at once, a short pause; read it a piece a frame if it shows.
        if (display.music_file != mix.wave_of)
        {
            mix.wave_of = display.music_file;
            mix.wave = { };
            if (!display.music_file.empty())
            {
                const auto path = assets->install->root() / "Music" / display.music_file;
                if (auto wave = audio::read_waveform(&path, mix.wave.step))
                    mix.wave = std::move(*wave);
                else
                    logging::logger("fireworks").warning("no waveform for {}: {}", display.music_file, wave.error());
            }
            timeline.wave = mix.wave.peaks;
            timeline.wave_step = mix.wave.step.value;
        }
    }

    bool launcher_to_tie(const ParkScene* scene, usize object)
    {
        const ParkMixMaster& mix = scene->mixmaster;
        const auto sequencer = scene->desktop->root().find_as<ui::screens::mixmaster::SequencerWindow>(kSequencerName);
        if (!sequencer || !mix.editing || *mix.editing >= scene->fireworks.displays.size())
            return false;
        const auto picked = sequencer->timeline().picked;
        const bool shot_picked = picked && *picked < scene->fireworks.displays[*mix.editing].shots.size();
        return shot_picked && object < scene->places.models.size() && scene->places.models[object] != nullptr && !scene->places.models[object]->tubes.empty();
    }

    bool tie_to_launcher(ParkScene* scene, usize object)
    {
        if (!launcher_to_tie(scene, object))
            return false;
        particles::Display& display = scene->fireworks.displays[*scene->mixmaster.editing];
        const usize picked = *scene->desktop->root().find_as<ui::screens::mixmaster::SequencerWindow>(kSequencerName)->timeline().picked;
        stop_park_display(scene);
        display.shots[picked].launcher = particles::launcher_for(&display, scene->objects[object].id, scene->objects[object].symbol);
        return true;
    }

} // namespace rct3::scene::park
