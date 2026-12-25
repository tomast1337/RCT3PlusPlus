// SPDX-License-Identifier: GPL-3.0-or-later
//
// The original game keeps the player's games in a folder of its own, "RCT3" in the user's Documents, with a
// folder in it for each kind: sandbox parks, custom scenarios and the scenarios to start one from. The load
// window shows those games beside ours. They are only ever read: nothing here writes, renames or deletes
// a file of the game's.
//
// The folder is RCT3PP_GAME_SAVES when set. Otherwise it is looked for where the game would have made it:
// for a game installed with Steam and played through Proton, in a Proton prefix of the same Steam library
// (steamapps/compatdata/<id>/pfx/drive_c/users/steamuser/Documents/RCT3); for a game installed in a Wine
// prefix, in the Documents of a user of that prefix (drive_c/users/<user>/Documents/RCT3); on Windows, in the
// user's Documents as the system names it.
//
// The player's own music for the park is in a folder "RCT3" in their music folder. On Linux and other free
// systems the music folder is the one the XDG user folders name (XDG_MUSIC_DIR in user-dirs.dirs of the user's
// configuration folder), ~/Music without one; on Windows, Music beside APPDATA's AppData.
#pragma once

#include "config/environment.hpp"
#include "config/user_data.hpp"

#include <filesystem>
#include <optional>
#include <string_view>

namespace rct3::config::game
{

    /// The game's folder of the player's games, if it is there. `install` is the game's root folder.
    [[nodiscard]] std::optional<std::filesystem::path> find_game_saves(const Environment* env, const std::filesystem::path* install);

    /// The player's own music folder; nothing without a home folder to find it from. It need not be there.
    [[nodiscard]] std::optional<std::filesystem::path> find_my_music(const Environment* env);

    /// The folder in the game's that holds what our `folder` holds; nothing for folders it has no match for.
    [[nodiscard]] std::optional<std::string_view> game_saves_folder(UserFolder folder);

} // namespace rct3::config::game
