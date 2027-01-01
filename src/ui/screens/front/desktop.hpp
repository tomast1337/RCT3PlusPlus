// SPDX-License-Identifier: GPL-3.0-or-later
//
// The front end: the front screen and the windows it opens, on one desktop. Options opens the options
// window (once; asking again brings it to the front), and Quit asks first. Loading a sandbox park or a
// custom scenario, or starting a new custom scenario, opens the window that loads games on the folder the
// game keeps those in; the owner fills it with the folder's files and acts on what the user picks there.
// A game's career button opens the window that picks a career of that game, which the owner fills too;
// the owner opens the career map in place of the front screen once a career is loaded, and the map's
// return to the main menu brings the front screen back on the menu of games. A game's tutorial button
// shows that game's tutorials over the screen until another game's is pressed or the menu of games is
// left; the owner says which tutorials' parks are there and starts the one taken. What needs more than the
// interface goes to the owner: quitting, a new language or screen size, the options to save once their
// window has closed, and the menu choices nothing handles yet. The peep designer shows over the screen while
// the Tools menu stays open; the owner fills it with the groups and reads and writes their files.
//
// Update it after the desktop each frame. It never keeps a window it did not see this frame: windows can
// close in the middle of a desktop update, so it finds them by name.
#pragma once

#include "config/game/options.hpp"
#include "config/user_data.hpp"
#include "core/maybe.hpp"
#include "core/types.hpp"
#include "ui/desktop.hpp"
#include "ui/screens/career/map.hpp"
#include "ui/screens/career/picker.hpp"
#include "ui/screens/dialogs/files.hpp"
#include "ui/screens/front/peep_designer.hpp"
#include "ui/screens/front/screen.hpp"
#include "ui/screens/options/dialog.hpp"
#include "ui/screens/options/session.hpp"
#include "ui/screens/tutorial/picker.hpp"
#include "ui/widgets/question_box.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace rct3::ui::screens::front
{

    struct FrontEndStyle
    {
        options::OptionsDialogStyle options;
        widgets::QuestionBoxStyle question;
        dialogs::FileDialogStyle files;
        career::CareerDialogStyle careers;
        career::CareerBoardStyle map;
        tutorial::TutorialPickerStyle tutorials;
        PeepDesignerStyle designer;
        bool round = false; ///< The front screen laid out at one scale, for a backdrop drawn in code; sets the map's and tutorials' too
    };

    struct FrontEndSetup
    {
        std::array<bool, kExpansionCount> expansions { };
        options::OptionsChoices choices;         ///< For the options window; its language is the one in use
        const InterfaceLayout* layout = nullptr; ///< The front screen's menus; the built-in arrangement without. One check_layout() passes
        bool open_options = false;               ///< Start with the options window open, e.g. after a language change
        bool settled = false;                    ///< Start without the front screen's opening animation
        bool twelve_hour = true;                 ///< Times with am and pm, as the game shows them in English
        random::Seed seed;                       ///< Starts the peep designer's random picks
    };

    class FrontEnd
    {
    public:
        /// Adds the front screen to `desktop`. The strings and options must outlive the front end.
        FrontEnd(Desktop* desktop, FrontEndStyle style, const StringTable* strings, config::game::GameOptions* options, FrontEndSetup setup);

        void update();

        [[nodiscard]] FrontScreen& screen() const
        {
            return *screen_;
        }
        [[nodiscard]] std::optional<options::OptionsDialog&> options_window() const;
        /// The options window and what it offers, e.g. for a park to open its own with the same choices.
        [[nodiscard]] options::OptionsSession& options()
        {
            return options_;
        }
        /// The window loading a game, while it is open.
        [[nodiscard]] std::optional<dialogs::FileDialog&> file_dialog() const;
        /// Opens the window loading a game from `folder`, for `action`.
        void open_files(FrontAction action, config::UserFolder folder);
        /// The folder the window loading a game shows.
        [[nodiscard]] config::UserFolder file_folder() const
        {
            return file_folder_;
        }
        /// The menu choice that opened it.
        [[nodiscard]] FrontAction file_action() const
        {
            return file_action_;
        }
        /// The window picking a career, while it is open.
        [[nodiscard]] std::optional<career::CareerDialog&> career_dialog() const;
        /// The game whose careers it shows: 0 the original, then each expansion.
        [[nodiscard]] i32 career_pack() const
        {
            return career_pack_;
        }
        /// Counts the windows picking a career opened, so the owner tells a new one from the last.
        [[nodiscard]] usize career_dialogs_opened() const
        {
            return career_dialogs_opened_;
        }
        /// Shows the career map of `scenarios` in place of the front screen, `picked` first, and closes the
        /// window picking a career.
        career::CareerBoard& open_career_board(std::vector<career::CareerBoardScenario> scenarios, usize picked);
        /// The career map, while it is shown.
        [[nodiscard]] std::optional<career::CareerBoard&> career_board() const;
        /// Counts the career maps opened, so the owner tells a new one from the last.
        [[nodiscard]] usize career_boards_opened() const
        {
            return career_boards_opened_;
        }
        /// The tutorials shown over the screen, while they are.
        [[nodiscard]] std::optional<tutorial::TutorialPicker&> tutorial_picker() const;
        /// The game whose tutorials they are: 0 the original, then each expansion.
        [[nodiscard]] i32 tutorial_pack() const
        {
            return tutorial_pack_;
        }
        /// Counts the tutorial menus opened, so the owner tells a new one from the last.
        [[nodiscard]] usize tutorial_pickers_opened() const
        {
            return tutorial_pickers_opened_;
        }
        /// The peep designer, while it is open.
        [[nodiscard]] std::optional<PeepDesigner&> peep_designer() const;
        /// Counts the peep designers opened, so the owner fills a new one.
        [[nodiscard]] usize peep_designers_opened() const
        {
            return peep_designers_opened_;
        }
        /// Counts the windows loading a game opened, so the owner tells a new one from the last.
        [[nodiscard]] usize file_dialogs_opened() const
        {
            return file_dialogs_opened_;
        }
        [[nodiscard]] std::optional<widgets::QuestionBox&> question() const
        {
            return core::maybe(question_);
        }

        /// True once the user has confirmed quitting.
        [[nodiscard]] bool take_quit();
        /// True once after the options window has closed: time to save the options.
        [[nodiscard]] bool take_options_closed();
        [[nodiscard]] std::optional<std::string> take_language();
        [[nodiscard]] std::optional<usize> take_screen_size();
        [[nodiscard]] std::optional<KeyMap> take_keys();
        /// True while the options window waits for keys, which should then do nothing else.
        [[nodiscard]] bool waiting_for_keys() const;
        /// Menu choices the front end cannot carry out, oldest first.
        [[nodiscard]] std::optional<FrontRequest> take_unhandled();

        static constexpr std::string_view kOptionsName = options::OptionsSession::kName;
        static constexpr std::string_view kQuestionName = "quit";
        static constexpr std::string_view kFilesName = "load_game";
        static constexpr std::string_view kCareersName = "careers";
        static constexpr std::string_view kCareerBoardName = "career_board";
        static constexpr std::string_view kTutorialsName = "tutorials";
        static constexpr std::string_view kPeepDesignerName = "peep_designer";

    private:
        void open_options();
        void open_careers(i32 pack);
        void open_tutorials(i32 pack);
        void open_peep_designer();
        void ask_quit();

        Desktop& desktop_;
        FrontEndStyle style_;
        const StringTable& strings_;
        FrontEndSetup setup_;
        options::OptionsSession options_;
        FrontScreen* screen_ = nullptr;
        widgets::QuestionBox* question_ = nullptr; // Only closes when take_answer() closes it
        config::UserFolder file_folder_ = config::UserFolder::Parks;
        FrontAction file_action_ = FrontAction::LoadSandbox;
        usize file_dialogs_opened_ = 0;
        i32 career_pack_ = 0;
        usize career_dialogs_opened_ = 0;
        usize career_boards_opened_ = 0;
        i32 tutorial_pack_ = 0;
        usize tutorial_pickers_opened_ = 0;
        usize peep_designers_opened_ = 0;
        bool quit_ = false;
        std::vector<FrontRequest> unhandled_;
    };

} // namespace rct3::ui::screens::front
