// SPDX-License-Identifier: GPL-3.0-or-later
//
// The first-run screen (ui/screens/find_game.hpp) on the device: the banner and the built-in font uploaded,
// the frames drawn in code, our own strings, and the system's folder window run off the frame loop while the
// player picks in it. Needs none of the game's files.
#pragma once

#include "config/game/install.hpp"
#include "core/types.hpp"
#include "render/device.hpp"
#include "ui/desktop.hpp"
#include "ui/draw_list.hpp"
#include "ui/font/set.hpp"
#include "ui/palette.hpp"
#include "ui/screens/find_game.hpp"
#include "ui/skin/library.hpp"
#include "ui/string_table.hpp"
#include "ui/truetype_font.hpp"
#include "ui/ui_renderer.hpp"
#include "ui/ui_textures.hpp"
#include "units/units.hpp"

#include <expected>
#include <filesystem>
#include <future>
#include <memory>
#include <optional>
#include <string>

namespace rct3::scene
{

    struct FindGameScene
    {
        ui::UiRenderer renderer;
        ui::UiTextures banner;
        ui::UiTextures font_pages;
        ui::TrueTypeFile font_file;
        ui::font::FontSet fonts;
        f32 fonts_scale = 0; ///< Pixels per unit the fonts were rendered at; 0 before the first
        ui::Palette palette;
        ui::skin::SkinLibrary skins;
        std::unique_ptr<ui::StringTable> strings; ///< On the heap: the window keeps its address
        ui::screens::find_game::FindGameStyle style;
        ui::Desktop desktop;
        ui::screens::find_game::FindGameWindow* window = nullptr; ///< In the desktop's tree
        ui::DrawList list;
        std::optional<f32> scale;                                                              ///< Chosen interface scale; nothing picks one from the window height
        std::future<std::expected<std::optional<std::filesystem::path>, std::string>> picking; ///< The system's window while it is open
    };

    /// The screen for `places`, the folder box filled with `folder` (the one the settings name, or empty) and
    /// checked, its text in `language` (our own strings, English where they lack one).
    [[nodiscard]] std::expected<FindGameScene, std::string> create_find_game_scene(render::Device* device, const config::game::InstallPlaces* places, std::optional<config::game::InstallProblem> problem, const std::filesystem::path* folder, std::string_view language, std::optional<f32> scale, const ui::Palette* palette);

    /// The interface scale the screen is drawn at on `device`.
    [[nodiscard]] f32 find_game_scale(const render::Device* device, const FindGameScene* scene);

    /// What the player did this frame.
    struct FindGameChoice
    {
        std::optional<config::game::GameInstall> accepted;
        bool quit = false;
    };

    /// Lays out for the device's size and routes the pointer, given in framebuffer pixels, and the keys.
    [[nodiscard]] FindGameChoice update_find_game_scene(render::Device* device, FindGameScene* scene, const ui::PointerState* pointer_pixels, const ui::KeyboardState* keyboard, units::Seconds elapsed);

    /// Records the screen into the current pass.
    void draw_find_game_scene(render::Device* device, FindGameScene* scene);

    void destroy_find_game_scene(render::Device* device, FindGameScene* scene);

} // namespace rct3::scene
