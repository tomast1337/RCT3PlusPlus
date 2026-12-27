// SPDX-License-Identifier: GPL-3.0-or-later
//
// Firework displays: a show set to music. A display file is the save container (save/save_file.hpp) holding
// one display object, which keeps
//  - its name, the music it plays to, the months it runs in and the time of day it starts;
//  - its own launchers: scenery items set out on tiles relative to the display, each by the item's name;
//  - its shots: which firework effect, from which launcher and which of the launcher's tubes, when, and on which
//    lane of the show's timeline.
// A park keeps its scheduled displays the same way, but each shot names the launcher placed in the park it fires
// from, rather than one of the display's own. A show ride's timeline is saved as a display as well; it is the
// ride's, not one the park schedules.
//
// A shot is a firework, a laser or a water jet, and a display mostly of water jets is a fountain show. In a park, a
// laser or water jet shot carries its whole description (particles/show_effect.hpp), so the park does not need the
// file the shot names. A park keeps its displays as FireworkDisplay objects. The shipped display files hold
// fireworks only.
//
// A display starts on a day of a month it runs in, as the time of day reaches its start, and runs its shots at
// their times from then on.
//
// In a park a launcher may be aimed: its tubes tilted off the way they stand, and turned round. Each placed launcher
// keeps an aim of its own, and a display may move its launchers over the show through keys, each a time and the aims
// of some of its launchers then.
#pragma once

#include "core/types.hpp"
#include "math/glm.hpp"
#include "particles/effect.hpp"
#include "particles/show_effect.hpp"
#include "units/units.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::save
{
    struct SaveFile;
} // namespace rct3::save

namespace rct3::particles
{

    /// Which way a launcher fires, turned off the way its tubes stand. A placed launcher (a SceneryItem) keeps it in
    /// FireworkSlotTransform, a struct of two float32 angles in radians, Elevation and Angle. The tilt goes toward
    /// the tube's front: the way it leans away from straight up, and +z for a tube standing straight up. The turn
    /// is right-handed round the tube as it stood, so for a standing tube a positive angle takes +z toward +x: the
    /// angle is a compass direction in the park, not one relative to the way the launcher is turned. An item never
    /// aimed keeps 0 and 0 and fires the way its tubes stand; a show of cannons, say, may keep each cannon tilted
    /// most of the way down to level and turned toward its target. Shells, laser beams and water jets all leave
    /// along the aimed tube, and a laser's elevation and turn are measured from the aimed tube as from a standing one.
    struct Aim
    {
        units::Radians elevation { }; ///< Tilted this far off the tube, 0 to a quarter turn (level, for a tube standing up)
        units::Radians angle { };     ///< Then turned this far round the tube
    };

    /// A launcher's aim at a time of its display. A display keeps its keys in SlotKeyFrames, a reference to a
    /// timeline (a Blender, particles/show_effect.hpp) whose point times are seconds from the start of the show, not
    /// shares of it, and whose values are FireworkSlotKeyFrame objects:
    ///   NumCachedItems  int32  how many of the slots are in use, counting from the first
    ///   SlotInfo        array  slots, each a launcher (SceneryItem, a reference to the placed item), its Elevation
    ///                          and Angle, and a StorageIndex (not read)
    /// The slots past the count hold leftovers from earlier keys, which may name launchers too. A display with no keys
    /// has a timeline with no points. Only the launchers a display's shots fire from are moved by its keys.
    struct AimKey
    {
        f32 seconds = 0; ///< From the start of the show
        Aim aim { };
    };

    struct Launcher
    {
        std::string item { }; ///< The scenery item's name
        i32 col = 0;
        i32 row = 0;
        i32 corner = 0;                ///< Which quarter of the tile, for items smaller than a tile
        i32 direction = 0;             ///< Quarter turns
        std::optional<u64> placed { }; ///< In a park: the placed item it is, by object id; the rest is left 0
        Aim aim { };                   ///< In a park: the aim the placed item keeps
        std::vector<AimKey> keys { };  ///< In a park: its aim over the show, earliest first
    };

    /// What a shot puts up, by the number a park's display keeps for it.
    enum class ShotKind : u8
    {
        Firework = 0,
        Laser = 1,
        WaterJet = 2,
    };

    struct Shot
    {
        ShotKind kind = ShotKind::Firework;
        std::string effect { }; ///< The effect's name, without folder or extension
        usize launcher = 0;     ///< In Display::launchers
        i32 tube = 0;           ///< Which of the launcher's firing points
        f32 seconds = 0;        ///< From the start of the show
        i32 lane = 0;           ///< The timeline row it sits on in the editor
        /// A laser or water jet shot in a park names the file it came from (a path, which may point outside the
        /// install or name a file that no longer exists) and refers, through ParticleSourceRef, to a source object:
        /// LaserSource with a reference LaserBaseDesc, or WaterJetSource with a reference WaterJetBaseDesc. That
        /// leads to a full description with the same fields as the loose file, read into these.
        std::optional<JetPattern> jet { }; ///< Of a water jet shot in a park
        std::optional<Laser> laser { };    ///< Of a laser shot in a park
    };

    /// Where a park's display stands in its day: PlayedToday, PostedMessage, and Started with DisplayTime, the seconds
    /// it has run.
    /// A park saved during a show holds it started; several displays may run at once, each on its own clock.
    struct DisplayState
    {
        bool played_today = false;         ///< Started today, so it does not start again before tomorrow
        bool posted_message = false;       ///< Told the player it is about to begin, and not started since
        std::optional<f32> playing_at { }; ///< Seconds into the show, while it runs
    };

    struct Display
    {
        std::string name { };
        std::string music_file { };
        u32 months = 0;        ///< One bit a month the display runs in, the first month lowest
        i32 start_minutes = 0; ///< Time of day it starts, minutes after midnight
        std::vector<Launcher> launchers { };
        std::vector<Shot> shots { }; ///< Earliest first
        DisplayState state { };      ///< In a park: as it was saved
        u64 object = 0;              ///< In a park: its object's id in the save, which its watchers name
        u64 show = 0;                ///< A show ride's own: its show controller's id in the save; 0 for the park's
    };

    enum class DisplayError : u8
    {
        Container,   ///< Not a readable save container
        NoDisplay,   ///< It holds no display object
        BadObject,   ///< An object could not be decoded
        BadLauncher, ///< A shot names a launcher the display does not have
    };

    [[nodiscard]] const char* to_string(DisplayError e) noexcept;

    /// The display in a firework display file.
    [[nodiscard]] std::expected<Display, DisplayError> read_display(std::span<const std::byte> data);

    /// The displays `file`, a park, schedules, leaving out show rides' own; their launchers are the placed items their
    /// shots name.
    [[nodiscard]] std::expected<std::vector<Display>, DisplayError> read_park_displays(const save::SaveFile* file);

    /// The displays of `file`, a park, that its show rides put on, each with `show` set; an empty one, not in the file
    /// (`object` 0), for each show that has none.
    [[nodiscard]] std::expected<std::vector<Display>, DisplayError> read_show_displays(const save::SaveFile* file);

    /// What most of `display`'s shots are; fireworks when it has none.
    [[nodiscard]] ShotKind main_kind(const Display* display);

    /// Seconds from a display's start to its last shot's end: a water jet or a laser runs on past its shot.
    [[nodiscard]] f32 display_seconds(const Display* display);

    /// Game minutes after its start time during which a display due that day still starts, so a clock run fast or
    /// skipped on does not pass it by.
    inline constexpr f32 kStartWindowMinutes = 30;

    /// Whether `display` is due to start in `month` (0-based, as the calendar counts them) at `minutes` after
    /// midnight: a month it runs in, and within the window after its start time.
    [[nodiscard]] bool display_due(const Display* display, i32 month, f32 minutes);

    /// Whether `display` starts now, in `month` at `minutes` after midnight: due, and not played today. `played_today`
    /// is cleared while the clock is before its start time, as a new day has come by then.
    [[nodiscard]] bool display_starts(const Display* display, bool* played_today, i32 month, f32 minutes);

    /// Game minutes before its start time in which a display due that day tells the player it is about to begin: a
    /// hundredth of a day, as in the game.
    inline constexpr f32 kNoticeMinutes = 14.4f;

    /// Whether `display` tells the player now, in `month` at `minutes` after midnight, that it is about to begin:
    /// within kNoticeMinutes before its start time and not told yet. `posted` is set when it does, and cleared while
    /// it is `playing`, so its next start is told of again.
    [[nodiscard]] bool display_announces(const Display* display, bool* posted, bool playing, i32 month, f32 minutes);

    /// The aim of `launcher` `seconds` into its display. Between two of its keys it runs straight from the one to the
    /// other; before its first key and after its last it holds that key; without keys it keeps its own aim.
    [[nodiscard]] Aim aim_at(const Launcher* launcher, f32 seconds);

    /// The frame of a tube pointing along unit vector `tube`, turned by `aim`: its columns across the tube, along it
    /// and in front of it. The tube tilts by the elevation toward its front, which is the way it leans away from
    /// straight up (+z for a tube standing straight up), then turns by the angle round the way it stood, a positive
    /// angle taking +z toward +x. So the angle is a compass direction, whichever way the launcher is turned.
    [[nodiscard]] glm::mat3 aimed(glm::vec3 tube, Aim aim);

    /// How far a display being played has got.
    struct DisplayRun
    {
        f32 seconds = 0;     ///< Since it started
        usize next_shot = 0; ///< In Display::shots, the first not gone off yet
    };

    /// Moves `run` on by `seconds`; the shots due by then that had not gone off, earliest first.
    [[nodiscard]] std::span<const Shot> advance_display(DisplayRun* run, const Display* display, f32 seconds);

    // Editing a display, as the MixMaster does: its shots stay earliest first, so a display being edited plays as one
    // read from a file does.

    /// Puts `shot` among `display`'s shots in time order, after those going off at the same moment; its place.
    usize add_shot(Display* display, Shot shot);

    /// Moves shot `index` of `display` to `seconds`, not before the start, on `lane`, not above the first; its new
    /// place, as the shots stay in time order.
    usize move_shot(Display* display, usize index, f32 seconds, i32 lane);

    /// The launcher of `display` that is the item placed in the park as object `placed`, added when it has none
    /// yet; its place in the display's launchers.
    usize launcher_for(Display* display, u64 placed, std::string_view item);

} // namespace rct3::particles
