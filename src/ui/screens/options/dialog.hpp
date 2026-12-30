// SPDX-License-Identifier: GPL-3.0-or-later
//
// The game options window, with five pages picked by picture tabs in its top-right corner: general (units,
// money, sound and language), keys, graphics (the screen, the quality level and its custom settings),
// scenic (trees, terrain, water, sky and background, whatever the quality level) and camera. The name of
// the open page shows on the left of the tabs.
//
// Every control writes the option it shows as soon as it changes; there is no OK or Cancel, and the owner
// saves the options once the window has closed. The detailed graphics settings always show but can be changed
// only at the custom quality level. Rows that only matter for some choices appear with them: the per-kind
// detail sliders only while asked for, the reflection choices only with reflective water, and the camera settings of the
// chosen control mode only.
//
// The language and the screen size are not game options: the window offers them and the owner takes the
// user's choice with take_language() and take_screen_size(). Nor are the keys: the keys page lists the game's
// commands as the game groups them, then the interface's, each on the keys the user picks (see key_map.hpp),
// and the owner takes the new key map with take_keys(). While one of its boxes waits for keys, the owner gives
// the window the keys as pressed.
//
// Options the program does not act on yet are listed in OptionsChoices::inert: their rows show, greyed, so the
// pages read as the game's do. The camera page ends with what the mouse buttons do in the chosen control
// mode, as the game tells it.
//
// The layout is ours, after the game's: a 460 unit wide page, names on the left and controls in a column
// on the right. The window's frame (the caption, the tabs, the pages, the keys page's list and button, the
// graphics page's picture button and scrolling settings) is the layout part "options.dialog"
// (build_options_dialog); the rows of each page are made here.
#pragma once

#include "config/game/options.hpp"
#include "core/maybe.hpp"
#include "core/types.hpp"
#include "ui/key_map.hpp"
#include "ui/layout.hpp"
#include "ui/screens/options/rows.hpp"
#include "ui/string_table.hpp"
#include "ui/widgets/button.hpp"
#include "ui/widgets/panel.hpp"
#include "ui/widgets/scroll_area.hpp"
#include "ui/widgets/window.hpp"

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace rct3::ui::screens::options
{

    struct ScreenSize
    {
        i32 width = 0;
        i32 height = 0;

        friend bool operator==(const ScreenSize&, const ScreenSize&) = default;
    };

    /// What the window offers besides the options.
    struct OptionsChoices
    {
        std::vector<std::string> languages; ///< Installed, by the game's names; the row shows with two or more
        std::string language;               ///< The one in use
        std::vector<ScreenSize> screen_sizes;
        std::optional<usize> screen_size;          ///< The one in use, if it is in the list
        std::vector<i32> anti_aliasing_levels { }; ///< Offered after "none", e.g. 2, 4 and 8 samples
        KeyMap keys { };                           ///< In use; the keys page changes a copy
        /// The music files the park can play when zoomed out; the row shows with any. The choice goes into the
        /// options.
        std::vector<std::string> background_music { };
        std::optional<usize> background_track { };             ///< Shown while the player has not chosen; nothing for no music
        std::bitset<config::game::kGameOptionCount> inert { }; ///< Options nothing acts on yet: shown, not usable
        bool language_locked = false;                          ///< The language shows but cannot change, e.g. in a park
    };

    /// The keys page: one scrolling list, the commands in groups under blue bars.
    struct KeyListStyle
    {
        Color background { };
        f32 top = 10;       ///< Before the first group
        f32 group_gap = 10; ///< Above each group's bar
        f32 bar_height = 24;
        f32 bar_text_inset = 5;
        Color bar_colour { };
        Color bar_text_colour { };
        f32 row_gap = 2; ///< Above each row
        f32 row_height = 18;
        f32 name_x = 5;
        f32 name_width = 280;
        f32 keys_x = 295;
        f32 keys_right = 18; ///< Where the keys end, from the list's right
        f32 bottom = 5;      ///< After the last row
        std::string focused; ///< Skin of a key box waiting for keys
    };

    struct OptionsDialogStyle
    {
        widgets::WindowStyle window;
        OptionRowsStyle rows;
        KeyListStyle keys;
        widgets::ScrollBarStyle scroll;
        Color caption_colour { };
        std::string icon;  ///< In the window's corner
        Rect button_inset; ///< Of the text buttons' text; see Button::text_inset
    };

    enum class OptionsPage : u8
    {
        General,
        Keys,
        Graphics,
        Scenic, ///< Ours, after the game's manual: what the park's surroundings show
        Camera,
        Count_,
    };
    inline constexpr usize kOptionsPageCount = static_cast<usize>(OptionsPage::Count_);

    inline constexpr std::string_view kOptionsPart = "options.dialog";

    /// What the options window holds, built from the layout's "options.dialog" part: a group as large as the
    /// window's inside. An error when the part cannot be built, has no size, or lacks the label caption, a
    /// page's tab or page, the keys page's panel key_back, scroll key_list or button usual_keys, or the graphics
    /// page's button auto_detect or scroll custom.
    [[nodiscard]] std::expected<std::unique_ptr<Widget>, std::string> build_options_dialog(const InterfaceLayout* layout, const StringTable* strings);

    class OptionsDialog : public widgets::Window
    {
    public:
        /// The window writes to `options`, which must outlive it. `held` is what build_options_dialog gave.
        OptionsDialog(std::string name, const OptionsDialogStyle* style, std::unique_ptr<Widget> held, const StringTable* strings, config::game::GameOptions* options, OptionsChoices choices);

        [[nodiscard]] OptionsPage page() const
        {
            return page_;
        }
        void show_page(OptionsPage page);

        /// True once after the user changed any option.
        [[nodiscard]] bool take_change();
        /// The language the user picked, once.
        [[nodiscard]] std::optional<std::string> take_language();
        /// The index into OptionsChoices::screen_sizes the user picked, once.
        [[nodiscard]] std::optional<usize> take_screen_size();
        /// The key map with the keys the user set, once after each change.
        [[nodiscard]] std::optional<KeyMap> take_keys();
        /// True while a key box waits for keys, which should then do nothing else.
        [[nodiscard]] bool waiting_for_keys() const;

        [[nodiscard]] widgets::Button& tab(OptionsPage page) const
        {
            return *tabs_.at(static_cast<usize>(page));
        }
        [[nodiscard]] widgets::ScrollArea& custom_graphics() const
        {
            return *custom_;
        }
        [[nodiscard]] std::optional<widgets::Dropdown&> language_list() const
        {
            return core::maybe(language_);
        }
        [[nodiscard]] widgets::KeyBox& key_box(Command command) const
        {
            return *key_boxes_.at(static_cast<usize>(command));
        }
        /// Nothing for a game command whose keys cannot be changed.
        [[nodiscard]] std::optional<widgets::KeyBox&> play_key_box(PlayCommand command) const
        {
            return core::maybe(play_boxes_.at(static_cast<usize>(command)));
        }
        [[nodiscard]] std::optional<widgets::Dropdown&> background_music_list() const
        {
            return core::maybe(music_);
        }
        /// The lines saying what each mouse button does in the chosen camera mode.
        [[nodiscard]] const widgets::Label& camera_help(usize line) const
        {
            return *camera_help_.at(line);
        }
        [[nodiscard]] widgets::Button& auto_detect() const
        {
            return *auto_detect_;
        }

        void update(const UpdateContext& context) override;

    private:
        /// Makes the window as tall as the open page's shown rows.
        void fit_page();
        void build_general(Widget* page, const StringTable* strings);
        /// Selects the park music the options hold.
        void show_background_music();
        void update_background_music();
        void build_keys(Widget* page, const StringTable* strings);
        void build_graphics(Widget* page, const StringTable* strings);
        void build_scenic(Widget* page, const StringTable* strings);
        void build_camera(Widget* page, const StringTable* strings);
        void update_keys();
        void update_camera_help();

        OptionsDialogStyle style_;
        f32 page_width_ = 0;
        f32 page_height_ = 0;
        f32 tab_bar_height_ = 0; ///< Above the pages
        f32 scroll_height_ = 0;  ///< Of the custom graphics settings, at most
        config::game::GameOptions& options_;
        OptionsChoices choices_;
        KeyMap keys_;
        std::array<Widget*, kOptionsPageCount> pages_ { };
        std::array<widgets::Button*, kOptionsPageCount> tabs_ { };
        std::array<std::u16string, kOptionsPageCount> captions_;
        widgets::Label* caption_ = nullptr;
        std::vector<std::unique_ptr<OptionRows>> rows_;
        OptionRows* graphics_top_ = nullptr;
        widgets::ScrollArea* custom_ = nullptr;
        OptionRows* custom_rows_ = nullptr;
        widgets::Dropdown* language_ = nullptr;
        widgets::Dropdown* resolution_ = nullptr;
        widgets::Dropdown* music_ = nullptr; // The park's: the files, then shuffle, then none
        std::array<widgets::KeyBox*, kCommandCount> key_boxes_ { };
        std::array<widgets::KeyBox*, kPlayCommandCount> play_boxes_ { };
        widgets::Button* usual_keys_ = nullptr;
        widgets::Button* auto_detect_ = nullptr;
        std::array<widgets::Label*, 5> camera_help_ { };
        std::array<std::u16string, 5> camera_buttons_; // The help lines' starts
        std::vector<std::u16string> camera_actions_;   // Each CameraAction's words
        OptionsPage page_ = OptionsPage::General;
        i32 changes_ = 0;
        std::optional<std::string> picked_language_;
        std::optional<usize> picked_screen_size_;
        std::optional<KeyMap> picked_keys_;
    };

} // namespace rct3::ui::screens::options
