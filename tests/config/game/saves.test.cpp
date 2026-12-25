// SPDX-License-Identifier: GPL-3.0-or-later
#include "config/game/saves.hpp"

#include <doctest/doctest.h>
#include <filesystem>
#include <fstream>
#include <system_error>

using namespace rct3::config;
using namespace rct3::config::game;
namespace fs = std::filesystem;

namespace
{

    /// A made-up Steam library with the game in it and Proton prefixes beside it.
    struct Library
    {
        fs::path root = fs::temp_directory_path() / "rct3pp_fake_library";
        fs::path install = root / "steamapps" / "common" / "Some Game";

        Library()
        {
            std::error_code error;
            fs::remove_all(root, error);
            fs::create_directories(install);
            // A prefix of another game, without the folder.
            fs::create_directories(root / "steamapps" / "compatdata" / "111" / "pfx" / "drive_c" / "users" / "steamuser" / "Documents");
        }
        ~Library()
        {
            std::error_code error;
            fs::remove_all(root, error);
        }
        Library(const Library&) = delete;
        Library& operator=(const Library&) = delete;
        Library(Library&&) = delete;
        Library& operator=(Library&&) = delete;

        fs::path add_saves(std::string_view id, std::string_view documents = "Documents") const
        {
            const fs::path saves = root / "steamapps" / "compatdata" / id / "pfx" / "drive_c" / "users" / "steamuser" / documents / "RCT3";
            fs::create_directories(saves);
            return saves;
        }
    };

} // namespace

TEST_CASE("the game's saves come from the variable first")
{
    const Library library;
    library.add_saves("222");
    const auto env = Environment::from_values({ { EnvVar::GameSaves, "/somewhere/RCT3" } });
    CHECK(find_game_saves(&env, &library.install) == fs::path("/somewhere/RCT3"));
}

TEST_CASE("the game's saves are found in a Proton prefix of the install's Steam library")
{
    const Library library;
    const Environment environment;
    CHECK_FALSE(find_game_saves(&environment, &library.install).has_value());
    const fs::path saves = library.add_saves("222");
    CHECK(find_game_saves(&environment, &library.install) == saves);
    const auto path = library.install / "";
    CHECK(find_game_saves(&environment, &path) == saves); // A trailing separator
}

TEST_CASE("the game's saves are found in an older Proton or Wine prefix, whose Documents is named My Documents")
{
    const Environment environment;
    SUBCASE("Proton")
    {
        const Library library;
        const fs::path saves = library.add_saves("222", "My Documents");
        CHECK(find_game_saves(&environment, &library.install) == saves);
    }
    SUBCASE("Wine")
    {
        const fs::path prefix = fs::temp_directory_path() / "rct3pp_fake_old_wine";
        std::error_code error;
        fs::remove_all(prefix, error);
        const fs::path install = prefix / "drive_c" / "Games" / "Some Game";
        fs::create_directories(install);
        const fs::path saves = prefix / "drive_c" / "users" / "someone" / "My Documents" / "RCT3";
        fs::create_directories(saves);
        CHECK(find_game_saves(&environment, &install) == saves);
        fs::remove_all(prefix, error);
    }
}

TEST_CASE("an install outside a Steam library has no game saves next to it")
{
    const Library library;
    library.add_saves("222");
    const Environment environment;
    const auto path = library.root / "elsewhere";
    CHECK_FALSE(find_game_saves(&environment, &path).has_value());
}

TEST_CASE("the game's saves are found in the Wine prefix the game is installed in")
{
    const fs::path prefix = fs::temp_directory_path() / "rct3pp_fake_wine";
    std::error_code error;
    fs::remove_all(prefix, error);
    const fs::path install = prefix / "drive_c" / "GOG Games" / "Some Game";
    fs::create_directories(install);
    fs::create_directories(prefix / "drive_c" / "users" / "Public" / "Documents");
    const Environment environment;
    CHECK_FALSE(find_game_saves(&environment, &install).has_value());
    const fs::path saves = prefix / "drive_c" / "users" / "someone" / "Documents" / "RCT3";
    fs::create_directories(saves);
    CHECK(find_game_saves(&environment, &install) == saves);
    fs::remove_all(prefix, error);
}

TEST_CASE("our folders of games match the game's")
{
    CHECK(game_saves_folder(UserFolder::Parks) == "Parks");
    CHECK(game_saves_folder(UserFolder::Scenarios) == "Scenarios");
    CHECK(game_saves_folder(UserFolder::NewScenarios) == "Start New Scenarios");
    CHECK(game_saves_folder(UserFolder::Guests) == "Peeps");
    CHECK_FALSE(game_saves_folder(UserFolder::Photos).has_value());
    CHECK_FALSE(game_saves_folder(UserFolder::Config).has_value());
    CHECK_FALSE(game_saves_folder(UserFolder::Careers).has_value());
}

TEST_CASE("the player's music folder is RCT3 in the music folder the user's folders name")
{
#ifndef _WIN32
    const fs::path config = fs::temp_directory_path() / "rct3pp_fake_config";
    std::error_code error;
    fs::remove_all(config, error);
    const auto env = Environment::from_values({ { EnvVar::Home, "/users/someone" }, { EnvVar::ConfigHome, config.string() } });
    // Without the file, ~/Music.
    CHECK(find_my_music(&env) == fs::path("/users/someone/Music/RCT3"));
    fs::create_directories(config);
    std::ofstream(config / "user-dirs.dirs") << "# a comment\nXDG_DESKTOP_DIR=\"$HOME/Desk\"\nXDG_MUSIC_DIR=\"$HOME/Sound/Songs\"\n";
    CHECK(find_my_music(&env) == fs::path("/users/someone/Sound/Songs/RCT3"));
    std::ofstream(config / "user-dirs.dirs") << "XDG_MUSIC_DIR=\"/mnt/tunes\"\n";
    CHECK(find_my_music(&env) == fs::path("/mnt/tunes/RCT3"));
    fs::remove_all(config, error);
    const Environment nobody;
    CHECK_FALSE(find_my_music(&nobody).has_value());
#else
    const auto env = Environment::from_values({ { EnvVar::AppData, "C:\\Users\\someone\\AppData\\Roaming" } });
    CHECK(find_my_music(&env) == fs::path("C:\\Users\\someone\\Music\\RCT3"));
#endif
}
