// SPDX-License-Identifier: GPL-3.0-or-later
//
// The window that loads and saves games, laid out as the game's: a list of the saves in one folder, three
// rows in sight, each with a picture of the park, its name, date and time, and guests, and the file's name
// in a box that renames it; under the list a line saying how the reading of the files goes; along the bottom
// the round open (or save), cancel and delete buttons, the name of the one under the pointer on the left.
// To save, a box above the list takes the new file's name.
//
// The window knows nothing of files. The owner lists the folder's saves with set_files(), then reads them,
// one a frame, and gives each one's summary and picture with set_summary(); the line under the list counts
// them as they come. What the user asks for comes back as file names, once asked and confirmed:
// take_open() for the file to load or to save to, which closes the window, take_delete() and
// take_rename(). After deleting or renaming the owner lists the folder again, and calls rename_failed()
// when a rename did not happen.
//
// Clicking a row picks it, and puts its name in the save box; clicking it again soon after opens it. Saving
// checks the name first, as the game does: it may not be empty or start with a dot or a space, and replacing
// a file in the list asks first. Saving writes our own format, so the name gets ".park"; the game's ".dat"
// files show and load but are never written. A window that saves another kind of file, such as a ride's
// design (".trk"), is given its extension. Deleting and renaming ask too.
//
// Files the owner marks as kept (another program's, say) show and open but cannot be deleted, renamed or
// saved over. Saving can be switched off as a whole, when the owner has no way to write the file: the
// window still shows the folder and the name, its save button greyed.
#pragma once

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "save/summary.hpp"
#include "ui/draw_list.hpp"
#include "ui/layout.hpp"
#include "ui/string_table.hpp"
#include "ui/widgets/button.hpp"
#include "ui/widgets/edit_box.hpp"
#include "ui/widgets/label.hpp"
#include "ui/widgets/question_box.hpp"
#include "ui/widgets/scroll_area.hpp"
#include "ui/widgets/window.hpp"

#include <array>
#include <cstddef>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rct3::ui::screens::dialogs
{

    enum class FileDialogMode : u8
    {
        Load,
        Save,
    };

    /// Sizes in units, the content's top-left the origin.
    struct FileDialogStyle
    {
        widgets::WindowStyle window;
        widgets::QuestionBoxStyle question;
        widgets::ScrollBarStyle scroll;
        std::string load_icon; ///< On the window and its open button
        std::string save_icon;
        std::string border; ///< Around the list and each picture
        std::string name_box;
        std::string name_box_focused;
        font::FontRole font = font::FontRole::Small;
        Color text_colour { };
        Color line_colour { }; ///< Of a row's lines and the hovered button's name
        Color selected_colour { };
        Color faded_colour { }; ///< What the end of the reading fades to

        f32 line_height = 18;
        f32 row_width = 385;
        f32 row_height = 78;
        Rect picture { 8, 7, 88, 71 }; ///< In a row, with its border
        f32 picture_inset = 3;
        Rect name_box_rect { 91, 9, 371, 23 }; ///< In a row
        f32 lines_x = 96;
        f32 lines_width = 200;
        f32 lines_top = 23;                   ///< In a row, each line `line_height - 4` below the last
        usize name_length = 39;               ///< In the save box
        usize rename_length = 80;             ///< In a row's box
        units::Seconds double_click { 0.4f }; ///< Between the clicks of a double click (ours)
        units::Seconds complete_time { 3 };   ///< The end of the reading shows this long, the last second fading
    };

    inline constexpr std::string_view kLoadFilePart = "dialogs.load_file";
    inline constexpr std::string_view kSaveFilePart = "dialogs.save_file";

    /// What the layout says a file window of `mode` holds, as widgets, for FileDialog; an error when the part
    /// cannot be built, has no size or lacks a widget the window finds by name. Without `strings` nothing has
    /// a tooltip.
    [[nodiscard]] std::expected<std::unique_ptr<Widget>, std::string> build_file_dialog(const InterfaceLayout* layout, FileDialogMode mode, const StringTable* strings);

    class FileDialog : public widgets::Window
    {
    public:
        /// `held` is what build_file_dialog gave for `mode`.
        FileDialog(std::string name, const FileDialogStyle* style, std::unique_ptr<Widget> held, const StringTable* strings, FileDialogMode mode, bool twelve_hour);

        /// The folder's files, by name with their extension, in the order to show. Starts reading again.
        /// `kept[i]` true marks file i as one the window must not delete, rename or save over; missing
        /// entries count as false.
        void set_files(std::vector<std::u16string> files, std::vector<bool> kept = { });
        /// Puts `name` in the save box, without its extension. Nothing when loading.
        void set_file_name(std::u16string_view name);
        /// The extension saving gives the name, in place of ".park".
        void set_save_extension(std::u16string extension)
        {
            save_extension_ = std::move(extension);
        }
        /// The string of `key` shows under the list in place of saying there are no files, and stays once they are
        /// read, in place of the count fading: what the owner wants the player to know about the folder, such as
        /// another's files not being found. An empty key shows none.
        void set_note(std::string_view key)
        {
            note_key_ = key;
            show_status();
        }
        /// Whether saving can happen; when not, the save button is greyed and nothing is saved.
        void set_can_save(bool can);
        [[nodiscard]] bool can_save() const
        {
            return can_save_;
        }
        [[nodiscard]] bool kept(usize index) const
        {
            return index < kept_.size() && kept_[index];
        }
        /// What file `index` holds, read: nothing when it is not a save; `picture` 0 for none. The texture
        /// stays the owner's, used until the files are set again or the window goes.
        void set_summary(usize index, std::optional<const save::SaveSummary&> summary, TextureId picture);

        [[nodiscard]] FileDialogMode mode() const
        {
            return mode_;
        }
        [[nodiscard]] const std::vector<std::u16string>& files() const
        {
            return files_;
        }
        [[nodiscard]] std::optional<usize> selected() const
        {
            return selected_;
        }
        void select(usize index);

        [[nodiscard]] std::optional<std::u16string> take_open();
        [[nodiscard]] std::optional<std::u16string> take_delete();
        struct Rename
        {
            std::u16string from { };
            std::u16string to { };
        };
        [[nodiscard]] std::optional<Rename> take_rename();
        /// The last rename did not happen: says so and puts the old name back.
        void rename_failed();

        // For tests and owners that drive the window.
        [[nodiscard]] widgets::Button& open_button() const
        {
            return *open_;
        }
        [[nodiscard]] widgets::Button& cancel_button_widget() const
        {
            return *cancel_;
        }
        [[nodiscard]] widgets::Button& delete_button() const
        {
            return *delete_;
        }
        /// Only when saving.
        [[nodiscard]] std::optional<widgets::EditBox&> name_box() const
        {
            return core::maybe(name_box_);
        }
        [[nodiscard]] widgets::EditBox& row_name_box(usize index) const;
        [[nodiscard]] const std::array<std::u16string, 3>& row_lines(usize index) const;
        [[nodiscard]] const widgets::Label& status() const
        {
            return *status_;
        }
        [[nodiscard]] const widgets::Label& hover() const
        {
            return *hover_;
        }
        /// The question or message showing, if any.
        [[nodiscard]] std::optional<widgets::QuestionBox&> question() const
        {
            return core::maybe(question_);
        }
        /// Clicks row `index`, as the pointer does.
        void click_row(usize index);

        void update(const UpdateContext& context) override;

    private:
        class Row;
        enum class Asking : u8
        {
            Nothing,
            Delete,
            Rename,
            Replace,
            Message,
        };
        /// The buttons a question box offers.
        enum class Answers : u8
        {
            Ok,
            YesNo,
        };

        [[nodiscard]] std::u16string text(std::string_view key) const;
        void ask(Asking asking, std::u16string text, Answers answers);
        void open_chosen();
        void answer(usize answer);
        void show_status();

        FileDialogStyle style_;
        const StringTable& strings_;
        FileDialogMode mode_;
        bool twelve_hour_;
        std::vector<std::u16string> files_;
        std::vector<Row*> rows_;
        std::vector<bool> read_;
        std::vector<bool> kept_;
        bool can_save_ = true;
        std::u16string save_extension_;
        std::string note_key_;
        std::optional<usize> selected_;
        widgets::ScrollArea* list_ = nullptr;
        widgets::Label* status_ = nullptr;
        widgets::Label* hover_ = nullptr;
        widgets::Button* open_ = nullptr;
        widgets::Button* cancel_ = nullptr;
        widgets::Button* delete_ = nullptr;
        widgets::EditBox* name_box_ = nullptr;
        widgets::QuestionBox* question_ = nullptr;
        Asking asking_ = Asking::Nothing;
        std::u16string pending_;        // The file a question is about
        std::u16string pending_new_;    // A rename's new name
        std::optional<usize> renaming_; // Row whose name a rename changes
        std::optional<std::u16string> open_out_;
        std::optional<std::u16string> delete_out_;
        std::optional<Rename> rename_out_;
        std::optional<units::Seconds> since_complete_; // Since every file was read; none while reading
        units::Seconds since_click_;
        std::optional<usize> last_clicked_;
    };

    /// The file name without ".park", ".dat" or ".trk", as a row shows it.
    [[nodiscard]] std::u16string shown_file_name(std::u16string_view file);
    /// `name` as saving writes it: without ".dat", with ".park", or with `extension` when given.
    [[nodiscard]] std::u16string with_save_extension(std::u16string_view name, std::u16string_view extension = { });

} // namespace rct3::ui::screens::dialogs
