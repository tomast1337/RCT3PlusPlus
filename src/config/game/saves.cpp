// SPDX-License-Identifier: GPL-3.0-or-later
#include "config/game/saves.hpp"

#include "config/text_file.hpp"

#include <array>
#include <ranges>
#include <string>
#include <system_error>

#ifdef _WIN32
    #define WIN32_LEAN_AND_MEAN
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
    // After windows.h, which it needs.
    #include <shlobj.h>
#endif

namespace rct3::config::game
{

    namespace
    {

        namespace fs = std::filesystem;

        constexpr std::string_view kFolderName = "RCT3";
        /// A Windows user's documents folder as Wine names it; older prefixes keep the name Windows XP gave it.
        constexpr std::array<std::string_view, 2> kDocuments { "Documents", "My Documents" };

        bool is_folder(const fs::path* path)
        {
            std::error_code error;
            return fs::is_directory(*path, error);
        }

        /// Through Proton: the install is <library>/steamapps/common/<game>; each game played through Proton
        /// has a prefix under <library>/steamapps/compatdata, a Windows user's folders inside it.
        std::optional<fs::path> in_proton_prefix(const fs::path* install)
        {
            const fs::path game = install->lexically_normal();
            const fs::path common = (game.has_filename() ? game : game.parent_path()).parent_path();
            if (common.filename() != "common")
                return std::nullopt;
            const fs::path compat = common.parent_path() / "compatdata";
            std::error_code error;
            for (const auto& prefix : fs::directory_iterator(compat, error))
                for (const std::string_view documents : kDocuments)
                {
                    const fs::path saves = prefix.path() / "pfx" / "drive_c" / "users" / "steamuser" / documents / kFolderName;
                    if (is_folder(&saves))
                        return saves;
                }
            return std::nullopt;
        }

        /// Through Wine (a GOG or disc install, or one Heroic runs): the install is inside a prefix's drive_c, whose
        /// users each have a Documents folder.
        std::optional<fs::path> in_wine_prefix(const fs::path* install)
        {
            for (fs::path folder = install->lexically_normal(); folder.has_relative_path(); folder = folder.parent_path())
            {
                if (folder.filename() != "drive_c")
                    continue;
                std::error_code error;
                for (const auto& user : fs::directory_iterator(folder / "users", error))
                    for (const std::string_view documents : kDocuments)
                    {
                        const fs::path saves = user.path() / documents / kFolderName;
                        if (is_folder(&saves))
                            return saves;
                    }
                return std::nullopt;
            }
            return std::nullopt;
        }

    } // namespace

    std::optional<fs::path> find_game_saves(const Environment* env, const fs::path* install)
    {
        if (const auto folder = env->path(EnvVar::GameSaves))
            return *folder;
        if (auto proton = in_proton_prefix(install))
            return proton;
        if (auto wine = in_wine_prefix(install))
            return wine;
#ifdef _WIN32
        // Asked from the system: Documents is not always in the profile (backed up to OneDrive, moved to another drive).
        std::array<wchar_t, MAX_PATH> documents { };
        if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, documents.data())))
        {
            const fs::path saves = fs::path(documents.data()) / kFolderName;
            if (is_folder(&saves))
                return saves;
        }
#endif
        return std::nullopt;
    }

    std::optional<fs::path> find_my_music(const Environment* env)
    {
#ifdef _WIN32
        // shortcut: a Music folder moved elsewhere in Windows' settings is not followed; ask the shell for it
        // once players with one turn up.
        if (const auto app_data = env->path(EnvVar::AppData))
            return app_data->parent_path().parent_path() / "Music" / kFolderName;
        return std::nullopt;
#else
        const auto home = env->path(EnvVar::Home);
        if (!home)
            return std::nullopt;
        fs::path music = *home / "Music";
        // A line `XDG_MUSIC_DIR="$HOME/Music"`: a path from the home folder, or a whole one.
        const auto config = env->path(EnvVar::ConfigHome);
        const fs::path dirs = (config && config->is_absolute() ? *config : *home / ".config") / "user-dirs.dirs";
        if (const auto text = read_text_file(&dirs); text && *text)
            for (const auto part : std::views::split(std::string_view(**text), '\n'))
            {
                std::string_view line(part.begin(), part.end());
                constexpr std::string_view kKey = "XDG_MUSIC_DIR=\"";
                if (!line.starts_with(kKey) || line.find('"', kKey.size()) == std::string_view::npos)
                    continue;
                line = line.substr(kKey.size(), line.find('"', kKey.size()) - kKey.size());
                constexpr std::string_view kHome = "$HOME";
                if (line.starts_with(kHome))
                    music = *home / fs::path(line.substr(kHome.size())).relative_path();
                else if (line.starts_with('/'))
                    music = fs::path(line);
            }
        return music / kFolderName;
#endif
    }

    std::optional<std::string_view> game_saves_folder(UserFolder folder)
    {
        switch (folder)
        {
            case UserFolder::Parks:
                return "Parks";
            case UserFolder::Scenarios:
                return "Scenarios";
            case UserFolder::NewScenarios:
                return "Start New Scenarios";
            case UserFolder::Coasters:
                return "Coasters";
            case UserFolder::Structures:
                return "Structures";
            case UserFolder::Guests:
                return "Peeps";
            case UserFolder::Pools:
                return "Pools";
            case UserFolder::Fireworks:
                return "Fireworks";
            case UserFolder::FireworkEffects:
                return "FireworkEffects";
            case UserFolder::LaserWriting:
                return "LaserWriting";
            case UserFolder::LaserEffects:
                return "LaserEffects";
            case UserFolder::WaterJetEffects:
                return "WaterJetEffects";
            default:
                return std::nullopt;
        }
    }

} // namespace rct3::config::game
