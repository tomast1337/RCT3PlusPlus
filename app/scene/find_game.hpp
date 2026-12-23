// SPDX-License-Identifier: GPL-3.0-or-later
//
// The first-run screen, shown when the original game is not found: it lists where the search looked, lets the
// player choose or type the game's folder, checks it holds an install, and hands it back once accepted.
// Drawn with the developer windows' toolkit, as the game's own interface needs the game's files.
#pragma once

#include "config/game/install.hpp"

#include <array>
#include <expected>
#include <filesystem>
#include <future>
#include <optional>
#include <string>
#include <vector>

namespace rct3::scene
{

    struct FindGameScreen
    {
        std::vector<config::game::InstallCandidate> looked_in;
        std::optional<config::game::InstallProblem> search_problem; ///< Why the search found nothing
        std::array<char, 1024> typed { };                           ///< The folder in the text field, UTF-8
        std::expected<config::game::GameInstall, config::game::InstallProblem> checked = std::unexpected(config::game::InstallProblem { });
        std::optional<std::string> picker_problem;                                             ///< Why the system's dialog could not be shown
        std::future<std::expected<std::optional<std::filesystem::path>, std::string>> picking; ///< The dialog while it is open
    };

    /// The screen for `places`, the folder field filled with `folder` (the one the settings name, or empty)
    /// and checked.
    [[nodiscard]] FindGameScreen create_find_game_screen(const config::game::InstallPlaces* places, std::optional<config::game::InstallProblem> problem, const std::filesystem::path* folder);

    /// Draws the screen into the current ImGui frame: the install the player accepted, once they do.
    [[nodiscard]] std::optional<config::game::GameInstall> draw_find_game_screen(FindGameScreen* screen);

} // namespace rct3::scene
