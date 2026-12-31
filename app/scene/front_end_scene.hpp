// SPDX-License-Identifier: GPL-3.0-or-later
//
// The front end over the park: the front screen's menus and the windows they open, with the game's skins,
// strings and fonts. The game options are read from the options file at the start and written back when
// their window closes. What the window itself must do (quit, change size or go full screen) and a change
// of language, which needs the strings and fonts again, are for the owner to take.
#pragma once

#include "config/game/install.hpp"
#include "config/game/options.hpp"
#include "core/types.hpp"
#include "render/device.hpp"
#include "scene/career_browser.hpp"
#include "scene/peep_designer_view.hpp"
#include "scene/save_browser.hpp"
#include "scene/slideshow_view.hpp"
#include "ui/desktop.hpp"
#include "ui/draw_list.hpp"
#include "ui/interface_assets.hpp"
#include "ui/screens/front/desktop.hpp"
#include "units/units.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace rct3::scene
{

    struct FrontEndSceneSetup
    {
        const ui::InterfaceLayout* layout = nullptr; ///< The interface's arrangement; the built-in one without
        std::vector<std::string> languages;          ///< Installed
        std::string language;                        ///< The one to use
        std::filesystem::path fallback_font;
        ui::Palette palette;                               ///< The interface's colours
        std::optional<std::filesystem::path> options_file; ///< Without it the options are not kept
        std::optional<config::UserData> data;              ///< Where the saves and careers are; without it there are none
        std::optional<std::filesystem::path> game_saves;   ///< The original game's folder of the player's games, if found
        std::vector<ui::screens::options::ScreenSize> screen_sizes;
        std::optional<usize> screen_size;
        std::vector<i32> anti_aliasing_levels;              ///< Samples per pixel the device offers above 1
        ui::KeyMap keys;                                    ///< In use, for the options window to change
        std::vector<std::filesystem::path> picture_folders; ///< Of the slideshow behind the front screen, in order
        u32 picture_seed = 0;                               ///< Shuffles the slideshow
        bool reload = false;                                ///< Built again after a language change: no opening animation, options window open
    };

    struct FrontEndScene
    {
        ui::InterfaceAssets assets;
        SlideshowView slideshow;
        std::vector<std::filesystem::path> picture_folders; ///< The slideshow's usual pictures
        u32 picture_seed = 0;
        std::optional<std::string> slideshow_shown; ///< The career map's folder of pictures shown instead
        SaveBrowser saves;
        CareerBrowser careers;
        PeepDesignerView designer;
        std::optional<std::filesystem::path> options_file;
        // On the heap: the front end keeps references to the desktop and the options, and the scene moves.
        struct Live
        {
            config::game::GameOptions options;
            ui::Desktop desktop;
            std::optional<ui::screens::front::FrontEnd> front;
        };
        std::unique_ptr<Live> live = std::make_unique<Live>();
        const ui::font::FontSet* current_fonts = nullptr; ///< The set for the width of the last update
        ui::DrawList list;
        std::optional<f32> scale;                          ///< Chosen interface scale; nothing picks one from the window height
        bool fullscreen = false;                           ///< As last applied
        usize tutorials_seen = 0;                          ///< The front end's count of tutorial menus when last checked
        std::optional<std::filesystem::path> park_to_play; ///< A tutorial's park or a save picked to load, until taken
        ParkGame game_to_play;                             ///< What that park is played as
    };

    /// Things the scene wants done to the window or the program.
    struct FrontEndRequests
    {
        bool quit = false;
        std::optional<bool> fullscreen;
        std::optional<usize> screen_size; ///< Into FrontEndSceneSetup::screen_sizes
        std::optional<std::string> language;
        std::optional<ui::KeyMap> keys;
        std::optional<std::filesystem::path> park; ///< A park to play: a tutorial's, a scenario's, or a save the user loaded
        ParkGame game;                             ///< What that park is played as
    };

    [[nodiscard]] std::expected<FrontEndScene, std::string> create_front_end_scene(render::Device* device, const config::game::GameInstall* install, FrontEndSceneSetup setup);

    /// Lays out for the device's size and routes the pointer, given in framebuffer pixels, and the keys.
    /// Returns whether the interface has the pointer.
    bool update_front_end_scene(render::Device* device, FrontEndScene* scene, const ui::PointerState* pointer_pixels, const ui::KeyboardState* keyboard, units::Seconds elapsed);

    /// The interface's scale on the device.
    [[nodiscard]] f32 front_end_scale(const render::Device* device, const FrontEndScene* scene);

    /// What the user asked for since the last call.
    [[nodiscard]] FrontEndRequests take_front_end_requests(FrontEndScene* scene);

    /// True while the interface waits for a key combination, which should then do nothing else.
    [[nodiscard]] bool front_end_waiting_for_keys(const FrontEndScene* scene);

    /// Writes the options to the options file, if there is one.
    void save_front_end_options(const FrontEndScene* scene);

    void draw_front_end_scene(render::Device* device, FrontEndScene* scene);

    /// Saves the options if their window is still open, and frees the scene.
    void destroy_front_end_scene(render::Device* device, FrontEndScene* scene);

} // namespace rct3::scene
