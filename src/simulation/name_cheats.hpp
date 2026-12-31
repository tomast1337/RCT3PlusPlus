// SPDX-License-Identifier: GPL-3.0-or-later
//
// Cheats set off by a guest's name: renaming a guest to a name the language files keep under one of
// kNameCheatKeys sets that cheat off, whatever the case of its letters. Some act once on the spot (money, the
// whole park cheering); others stay on in the park from then on, until it is loaded again, as they are not
// saved; a few last a short while. The guest camera, the racer, the flying camera and the money are the scene's to do (they need the
// view, the player's keys and the ledger), as are showing the frame rate and playing the sounds high; the rest act
// on the simulated park here. While the player has cheats
// off, a cheat's name is only a name.
#pragma once

#include "core/function_ref.hpp"
#include "core/types.hpp"
#include "units/units.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace rct3::simulation
{

    struct SimWorld;

    enum class NameCheat : u8
    {
        Money,          ///< Cash for the park, booked as other income
        Cheer,          ///< Every guest jumps for joy
        Laugh,          ///< Every guest laughs
        Retch,          ///< Every guest retches, but no one is really sick
        GuestCamera,    ///< The view goes with the renamed guest, from their eyes
        Unbreakable,    ///< Rides no longer wear or break down
        RideAllFlat,    ///< Guests try any ride off track, however wild or tame for them
        RideAllTracked, ///< And any ride on track
        BigBlasts,      ///< Crashed trains blow up far wider and harder
        AnyHeight,      ///< Track may stand at any height over the ground
        Hurry,          ///< Guests go about at a run for a while
        Nervous,        ///< Guests keep looking round behind them for a while
        Photos,         ///< Guests keep stopping to take photos for a while
        Stare,          ///< Guests on foot stand and stare at the player for a while
        Racer,          ///< A little car drops in for the player to drive about the park
        Breeding,       ///< Animals breed whenever a pair can, however content, rested or crowded
        DinosaurDarts,  ///< Tranquiliser darts fly as a dinosaur
        GhostTown,      ///< No more guests come to the park; those in it may still leave
        FrameRate,      ///< The frame rate shows in a corner of the screen
        LowFriction,    ///< Every train feels as little friction as on a ride with Low friction ticked
        NoFriction,     ///< And no friction at all
        AnySpeed,       ///< A ride's lift and launch speeds go past their usual range
        TrainedStaff,   ///< Every worker, and every one hired after, is fully trained, paid for as the staff window pays
        HighPitch,      ///< The park's sounds and guests' chatter play high
        FlyingCamera,   ///< The flying camera's recorder opens
        Nothing,        ///< A name the game knows that changes nothing there either
        NotYet,         ///< A cheat whose system rct3++ does not have yet: the player is told so
    };

    /// The language key holding the name that sets each cheat off.
    struct NameCheatKey
    {
        std::string_view key;
        NameCheat cheat;
    };
    inline constexpr std::array kNameCheatKeys {
        NameCheatKey { "CheatPeepName_Rockefeller", NameCheat::Money },
        NameCheatKey { "CheatPeepName_Sawyer", NameCheat::Cheer },
        NameCheatKey { "CheatPeepName_Empty", NameCheat::Laugh },
        NameCheatKey { "CheatPeepName_Sick", NameCheat::Retch },
        NameCheatKey { "CheatPeepName_PeepCam", NameCheat::GuestCamera },
        NameCheatKey { "CheatPeepName_Unbreakable", NameCheat::Unbreakable },
        NameCheatKey { "CheatPeepName_RideAllRides", NameCheat::RideAllFlat },
        NameCheatKey { "CheatPeepName_RideAllCoasters", NameCheat::RideAllTracked },
        NameCheatKey { "CheatPeepName_BigExplosion", NameCheat::BigBlasts },
        NameCheatKey { "CheatPeepName_Ati", NameCheat::Hurry },
        NameCheatKey { "CheatPeepName_Hitchcock", NameCheat::Nervous },
        NameCheatKey { "CheatPeepName_Photostory", NameCheat::Photos },
        NameCheatKey { "CheatPeepName_Mouse", NameCheat::Stare },
        NameCheatKey { "CheatPeepName_AllGroupsIndividuals", NameCheat::Nothing },
        NameCheatKey { "CheatPeepName_CoasterHeights", NameCheat::AnyHeight },
        NameCheatKey { "CheatPeepName_Fawkes", NameCheat::NotYet }, ///< Unlocks the firework display designer
        NameCheatKey { "CheatPeepName_Moss", NameCheat::Racer },    ///< A little car the player drives
        NameCheatKey { "CheatPeepName_Lean", NameCheat::FlyingCamera },
        NameCheatKey { "CheatPeepName_FunnyDarts", NameCheat::DinosaurDarts },
        // Names the game keeps in no language file, under keys of rct3++'s, spelled as players type them.
        NameCheatKey { "Rct3pp_CheatPeepName_Breeding", NameCheat::Breeding },
        NameCheatKey { "Rct3pp_CheatPeepName_GhostTown", NameCheat::GhostTown },
        NameCheatKey { "Rct3pp_CheatPeepName_FrameRate", NameCheat::FrameRate },
        NameCheatKey { "Rct3pp_CheatPeepName_LowFriction", NameCheat::LowFriction },
        NameCheatKey { "Rct3pp_CheatPeepName_NoFriction", NameCheat::NoFriction },
        NameCheatKey { "Rct3pp_CheatPeepName_AnySpeed", NameCheat::AnySpeed },
        NameCheatKey { "Rct3pp_CheatPeepName_TrainedStaff", NameCheat::TrainedStaff },
        NameCheatKey { "Rct3pp_CheatPeepName_HighPitch", NameCheat::HighPitch },
    };

    /// Whether the player may use cheats, as their options say.
    enum class Cheats : u8
    {
        Allowed,
        Off,
    };

    /// The cheat a guest renamed `typed` sets off: the one whose name, as `name_of` gives it for its key, matches
    /// whatever the case of its letters. None for any other name, and for every name while cheats are off.
    [[nodiscard]] std::optional<NameCheatKey> named_cheat(std::string_view typed, Cheats cheats, std::function_ref<std::string(std::string_view key)> name_of);

    /// The money the cheat gives: 10,000.00, as the game gives it.
    inline constexpr units::Money kCheatMoney { 1'000'000 };
    inline constexpr f32 kHurryPace = 2;             ///< Chosen by eye: guests in a hurry go about twice as fast
    inline constexpr units::Seconds kHurry { 30 };   ///< Chosen by eye: long enough to watch the crowd rush about
    inline constexpr units::Seconds kSpell { 20 };   ///< As the game: how long guests stay nervous, keep taking photos, or stare
    inline constexpr units::Seconds kSpellGap { 5 }; ///< As the game: a guest's average wait between looks round or photos
    inline constexpr units::Seconds kFidget { 15 };  ///< As the game: a staring guest's average wait before they fidget
    inline constexpr f32 kHighPitch = 1.5f;          ///< Chosen by ear: a fifth up, plainly high and still clear

    /// The cheats on in the park, kept with the simulated park and lost with it (not saved).
    struct NameCheats
    {
        bool unbreakable = false;
        bool ride_all_flat = false;
        bool ride_all_tracked = false;
        bool big_blasts = false;
        bool any_height = false;
        bool constant_breeding = false;
        bool dinosaur_darts = false;
        bool ghost_town = false;
        bool frame_rate = false;
        bool any_speed = false;
        bool trained_staff = false;
        bool high_pitch = false;
        f32 friction = 1;           ///< The most of their rolling and resting friction trains feel
        units::Seconds hurry { };   ///< Left of guests' hurry
        units::Seconds nervous { }; ///< Left of guests looking round behind them
        units::Seconds photos { };  ///< Left of guests taking photos
        units::Seconds staring { }; ///< Left of guests staring at the player
    };

    /// The message telling the player `cheat` is on, for those with nothing to see at once; empty for the rest.
    [[nodiscard]] std::string_view set_off_message(NameCheat cheat) noexcept;

    /// Sets `cheat` off in `world`; Money and GuestCamera are the scene's and do nothing here. Returns how many
    /// guests it acted on for those that act on guests at once.
    usize set_off(SimWorld* world, NameCheat cheat);

} // namespace rct3::simulation
