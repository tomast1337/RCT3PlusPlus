// SPDX-License-Identifier: GPL-3.0-or-later
//
// The folder that holds everything the program keeps for the user: its configuration, the games and designs
// the player saves, the pictures taken in the park and the music the user adds. There is a folder for each
// kind of file the original game keeps in the player's Documents, so each has its place before its tool comes. Every folder and file in it is registered once in the tables in user_data.cpp,
// and code asks for them by id, never by a path of its own.
//
// The folder is RCT3PP_DATA when set, else rct3pp/ in the user's data folder: XDG_DATA_HOME, or
// ~/.local/share without it, and APPDATA on Windows. Folders in it are made when first written to.
#pragma once

#include "config/environment.hpp"
#include "core/types.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace rct3::config
{

    enum class UserFolder : u8
    {
        Config,          ///< config/: settings, game options, keys
        Screenshots,     ///< screenshots/
        Music,           ///< music/: the user's own music for the park
        Parks,           ///< parks/: saved sandbox parks
        Scenarios,       ///< scenarios/: saved custom scenarios
        NewScenarios,    ///< new_scenarios/: scenarios to start a custom scenario from
        Careers,         ///< careers/: the player's careers and their games (career/career_file.hpp)
        Photos,          ///< photos/: what the park's cameras take of guests
        Coasters,        ///< coasters/: saved ride designs
        Structures,      ///< structures/: saved scenery structures
        Guests,          ///< guests/: guests the player made
        Pools,           ///< pools/: saved pool designs
        Fireworks,       ///< fireworks/: firework displays
        FireworkEffects, ///< firework_effects/: the player's own fireworks
        LaserWriting,    ///< laser_writing/: laser show texts
        LaserEffects,    ///< laser_effects/: the player's own laser effects
        WaterJetEffects, ///< water_jet_effects/: the player's own water jet effects
        Logs,            ///< logs/: a log of each run, ending with a crash report when it crashed
        Exports,         ///< exports/: what the player writes out of a park, such as its ledger
        CameraFlights,   ///< camera_flights/: flights of the flying camera (park/camera_flight.hpp)
        Pictures,        ///< pictures/: the user's own pictures for billboards (park/advert_pictures.hpp)

        Count_, ///< Number of folders; not a folder
    };
    inline constexpr usize kUserFolderCount = static_cast<usize>(UserFolder::Count_);

    enum class UserFile : u8
    {
        Settings,       ///< The program's settings (settings.hpp)
        GameOptions,    ///< What the options window sets (config/game/options.hpp)
        Keys,           ///< The keys of the game's and the interface's commands (key_map.hpp)
        RideRatings,    ///< The user's own ride rating model, when they keep one (simulation/ratings.hpp)
        WildLife,       ///< The user's own numbers for the park's wild birds, when they keep them (simulation/bird_rates.hpp)
        CoasterCrashes, ///< The user's own numbers for coaster crashes, when they keep them (simulation/crash.hpp)
        PoolSlides,     ///< The user's own numbers pool slides' cars ride by, when they keep them (simulation/slide_tuning.hpp)
        Palette,        ///< The user's own interface colours, when they keep them (ui/palette.hpp)
        Balloons,       ///< The user's own values for balloons, when they keep them (simulation/balloons.hpp)
        GuestMoods,     ///< The user's own values for guests' happiness and going home, when they keep them (simulation/guest_moods.hpp)
        Layout,         ///< The folder of the user's own arrangement of the interface, when they keep one (ui/layout.hpp)
        Count_,         ///< Number of files; not a file
    };
    inline constexpr usize kUserFileCount = static_cast<usize>(UserFile::Count_);

    struct UserFolderInfo
    {
        UserFolder folder;
        std::string_view name;
        std::string_view description;
    };

    struct UserFileInfo
    {
        UserFile file;
        UserFolder folder;
        std::string_view name;
    };

    [[nodiscard]] std::span<const UserFolderInfo> user_folders_table();
    [[nodiscard]] std::span<const UserFileInfo> user_files_table();

    class UserData
    {
    public:
        explicit UserData(std::filesystem::path root);

        /// Where the environment puts the folder; nothing when it names no folder.
        [[nodiscard]] static std::optional<UserData> locate(const Environment* env);

        [[nodiscard]] const std::filesystem::path& root() const
        {
            return root_;
        }
        [[nodiscard]] std::filesystem::path folder(UserFolder folder) const;
        [[nodiscard]] std::filesystem::path file(UserFile file) const;
        /// Makes the folder if it is not there yet.
        [[nodiscard]] std::expected<std::filesystem::path, std::string> make_folder(UserFolder folder) const;

    private:
        std::filesystem::path root_;
    };

} // namespace rct3::config
