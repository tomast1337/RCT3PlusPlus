// SPDX-License-Identifier: GPL-3.0-or-later
//
// The first-run screen, shown when the original game is not found: the program's banner over a window in the
// game's frame that says what is needed, lists where the search looked, and takes the game's folder, chosen
// in the system's folder window (which its owner shows) or typed into a box. Each change of the folder is
// checked at once and the result shown under it, with a tick or a cross; Continue, or Enter, accepts a folder
// that holds an install, and Quit or Escape leave.
//
// The game's pictures and fonts are not at hand yet, so the screen draws only with frames drawn in code
// (game_frames.hpp), its own marks, the banner and the built-in font.
#pragma once

#include "config/game/install.hpp"
#include "core/types.hpp"
#include "ui/coded_frame.hpp"
#include "ui/draw_list.hpp"
#include "ui/palette.hpp"
#include "ui/string_table.hpp"
#include "ui/widgets/button.hpp"
#include "ui/widgets/edit_box.hpp"
#include "ui/widgets/label.hpp"
#include "ui/widgets/list_box.hpp"
#include "ui/widgets/window.hpp"

#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::ui::screens::find_game
{

    /// The skin name the window's corner draws, which the screen's owner draws in code with folder_icon().
    inline constexpr std::string_view kFolderIcon = "find-game-folder";

    struct FindGameStyle
    {
        widgets::WindowStyle window;
        widgets::ListBoxStyle places;
        widgets::ScrollBarStyle scroll;
        std::string button;
        Rect button_inset;
        std::string folder_box;
        std::string folder_box_focused;
        font::FontRole font = font::FontRole::Small;
        Color text_colour = hex("#000000");
        Color found_colour = hex("#1e8c3a");   ///< The tick's disc and the text beside it
        Color problem_colour = hex("#c8321e"); ///< The cross's disc and the text beside it
        Color backdrop = hex("#200814");       ///< Behind everything: the banner's own edge colour
        f32 content_width = 600;
        f32 gap = 6; ///< Between the rows
        f32 places_height = 112;
        f32 row_height = 24; ///< Of the folder row and the buttons
        f32 button_width = 130;
        f32 mark_size = 16;    ///< The tick or cross before the check's result
        f32 margin = 16;       ///< Round the banner and the window, from the screen's edges
        f32 banner_aspect = 2; ///< Width over height
        f32 most_banner_height = 260;
        f32 least_banner_height = 80; ///< Below this the banner is left out
    };

    /// Where the banner (empty when left out) and the window go on a screen `view`, for a window `window_width`
    /// by `window_height`: the banner as big as the room above the window allows, both centred across.
    struct ScreenLayout
    {
        Rect banner;
        Rect window;
    };

    [[nodiscard]] ScreenLayout screen_layout(Rect view, f32 window_width, f32 window_height, const FindGameStyle* style);

    /// A folder outline drawn in code, `size` units wide, for the window's corner.
    [[nodiscard]] CodedFrame folder_icon(const Palette* p, f32 size);

    /// A tick on a green disc, or a cross on a red one: what the check found.
    class CheckMark : public Widget
    {
    public:
        CheckMark(std::string name, const FindGameStyle* style);

        bool found = false;

        void draw(DrawContext& context) const override;

    private:
        Color found_colour_;
        Color problem_colour_;
    };

    class FindGameWindow : public widgets::Window
    {
    public:
        /// The window for the folders the search `looked_in` and why it found nothing (none when it was
        /// asked for with the game found), with `folder` in the box, checked.
        FindGameWindow(std::string name, const FindGameStyle* style, const StringTable* strings, std::vector<config::game::InstallCandidate> looked_in, std::optional<config::game::InstallProblem> search_problem, const std::filesystem::path* folder);

        /// Puts `folder` in the box, as chosen in the system's window, and checks it.
        void set_folder(const std::filesystem::path* folder);
        /// While the system's window is open, Choose shows it and does nothing.
        void set_choosing(bool choosing);
        /// Why the system's window could not be shown, under the folder; none to clear it.
        void set_picker_problem(std::optional<std::u16string> problem);

        /// True once for each press of Choose since the last call.
        [[nodiscard]] bool take_choose();
        /// The install the player accepted, once.
        [[nodiscard]] std::optional<config::game::GameInstall> take_accepted();
        /// True once the player asked to leave.
        [[nodiscard]] bool take_quit();

        [[nodiscard]] const std::expected<config::game::GameInstall, config::game::InstallProblem>& checked() const
        {
            return checked_;
        }
        [[nodiscard]] widgets::EditBox& folder_box() const
        {
            return *folder_;
        }
        [[nodiscard]] widgets::Button& continue_button() const
        {
            return *continue_;
        }
        [[nodiscard]] const widgets::Label& result() const
        {
            return *result_;
        }

        void update(const UpdateContext& context) override;

    private:
        /// Checks the box's folder and shows what was found.
        void check();
        /// Puts the rows under each other, each label as tall as it wraps to, and fits the window to them.
        void place_rows();

        FindGameStyle style_;
        const StringTable* strings_;
        widgets::Label* intro_ = nullptr;
        widgets::Label* search_problem_ = nullptr;
        widgets::Label* looked_in_ = nullptr;
        widgets::ListBox* places_ = nullptr;
        widgets::Label* folder_label_ = nullptr;
        widgets::Button* choose_ = nullptr;
        widgets::EditBox* folder_ = nullptr;
        widgets::Label* picker_problem_ = nullptr;
        CheckMark* mark_ = nullptr;
        widgets::Label* result_ = nullptr;
        widgets::Button* quit_ = nullptr;
        widgets::Button* continue_ = nullptr;
        std::expected<config::game::GameInstall, config::game::InstallProblem> checked_ = std::unexpected(config::game::InstallProblem { });
        std::optional<config::game::GameInstall> accepted_;
        bool quit_asked_ = false;
    };

} // namespace rct3::ui::screens::find_game
