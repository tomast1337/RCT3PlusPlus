// SPDX-License-Identifier: GPL-3.0-or-later
//
// The window that picks a career, laid out as the game's: under a line saying what to do, a list of the
// game's careers, four and a half rows in sight. Each row counts the scenarios done at each level beside
// the three hats, shows a picture of the career's park, its name in a box that renames it and how far
// along it is. Along the bottom the new, load, cancel and delete buttons, the hovered one's name on the
// left. The rows' backgrounds alternate; the picked row has a stronger frame.
//
// The window knows nothing of files. The owner gives the careers with set_careers(), and changes a row with
// set_career(), e.g. when its picture is read. What the user asks for comes back by row: take_load(),
// take_new(), take_delete() once confirmed, take_rename() when a name was changed and Enter pressed or the
// career loaded. New adds nothing by itself: the owner makes the career and adds it with add_career(), which
// picks it, as the game does. A confirmed delete takes the row out at once and leaves nothing picked.
//
// The line, the list's room, the hovered button's name, the buttons and the rows' parts are the layout part
// "career.picker" (build_career_dialog); a row's hats, picture and frame are drawn here.
#pragma once

#include "career/career.hpp"
#include "core/maybe.hpp"
#include "core/types.hpp"
#include "ui/draw_list.hpp"
#include "ui/layout.hpp"
#include "ui/string_table.hpp"
#include "ui/widgets/button.hpp"
#include "ui/widgets/edit_box.hpp"
#include "ui/widgets/label.hpp"
#include "ui/widgets/question_box.hpp"
#include "ui/widgets/rows.hpp"
#include "ui/widgets/scroll_area.hpp"
#include "ui/widgets/window.hpp"

#include <array>
#include <cstddef>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace rct3::ui::screens::career
{

    /// Sizes in units, the content's top-left the origin.
    struct CareerDialogStyle
    {
        widgets::WindowStyle window;
        widgets::QuestionBoxStyle question;
        std::string icon;                ///< Of the window
        std::array<std::string, 3> hats; ///< Tycoon, entrepreneur, apprentice, top to bottom
        std::string row_frame;           ///< Around a row
        std::string row_frame_selected;
        std::string no_picture; ///< Shown for a career without a picture
        std::string name_box_focused;
        font::FontRole font = font::FontRole::Small;
        Color text_colour { };
        Color hover_colour { };
        std::array<Color, 2> row_colours { };

        f32 cell = 20;                        ///< Hats are cells this size, three down the row's left
        Rect picture { 43, 1, 117, 59 };      ///< In a row
        usize name_length = 40;               ///< Ours; the game sets none
        units::Seconds double_click { 0.4f }; ///< Between the clicks of a double click (ours)
    };

    /// What a row shows of one career.
    struct CareerRow
    {
        std::u16string name;
        rct3::career::CareerScore score;
        TextureId picture = 0; ///< 0 for none; stays the owner's
    };

    inline constexpr std::string_view kCareerPickerPart = "career.picker";
    /// The list the rows of the list's scroll bind, a row a career: tycoon, entrepreneur and completed (the counts
    /// beside the hats) and progress.
    inline constexpr std::string_view kCareerRows = "career.careers";

    /// What the window holds, built from the layout's "career.picker" part: a group as large as the window's
    /// inside. An error when the part cannot be built, has no size, or lacks the labels subtitle and hover, the
    /// buttons new, load, cancel and delete, or the scroll list with rows, each with a text_input named name.
    [[nodiscard]] std::expected<std::unique_ptr<Widget>, std::string> build_career_dialog(const InterfaceLayout* layout, const StringTable* strings);

    class CareerDialog : public widgets::Window
    {
    public:
        /// `held` is what build_career_dialog gave.
        CareerDialog(std::string name, const CareerDialogStyle* style, std::unique_ptr<Widget> held, const StringTable* strings);

        /// Shows these careers, the first picked.
        void set_careers(std::vector<CareerRow> careers);
        void set_career(usize index, CareerRow career);
        /// Adds a career at the bottom and picks it.
        void add_career(CareerRow career);

        [[nodiscard]] usize size() const
        {
            return rows_.size();
        }
        [[nodiscard]] std::optional<usize> selected() const
        {
            return selected_;
        }
        void select(std::optional<usize> index);

        [[nodiscard]] std::optional<usize> take_load();
        [[nodiscard]] bool take_new();
        [[nodiscard]] std::optional<usize> take_delete();
        struct Rename
        {
            usize career { }; ///< By its row
            std::u16string name { };
            friend bool operator==(const Rename&, const Rename&) = default;
        };
        [[nodiscard]] std::optional<Rename> take_rename();

        // For tests and owners that drive the window.
        [[nodiscard]] widgets::Button& new_button() const
        {
            return *new_;
        }
        [[nodiscard]] widgets::Button& load_button() const
        {
            return *load_;
        }
        [[nodiscard]] widgets::Button& delete_button() const
        {
            return *delete_;
        }
        [[nodiscard]] widgets::EditBox& name_box(usize index) const;
        /// The counts beside the tycoon, entrepreneur and apprentice hats, and the progress.
        [[nodiscard]] std::array<std::u16string, 4> row_text(usize index) const;
        [[nodiscard]] const widgets::Label& hover() const
        {
            return *hover_;
        }
        [[nodiscard]] std::optional<widgets::QuestionBox&> question() const
        {
            return core::maybe(question_);
        }
        void click_row(usize index);

        void update(const UpdateContext& context) override;

    private:
        class Row;

        [[nodiscard]] std::u16string text(std::string_view key) const;
        Row& make_row(usize index, CareerRow career);
        void number_rows();
        void load();
        void check_rename(usize index);

        CareerDialogStyle style_;
        const StringTable& strings_;
        std::vector<Row*> rows_;
        std::optional<usize> selected_;
        widgets::ScrollArea* list_ = nullptr;
        widgets::Rows* row_list_ = nullptr; ///< The list's content
        widgets::Label* hover_ = nullptr;
        widgets::Button* new_ = nullptr;
        widgets::Button* load_ = nullptr;
        widgets::Button* cancel_ = nullptr;
        widgets::Button* delete_ = nullptr;
        widgets::QuestionBox* question_ = nullptr;
        std::optional<usize> deleting_;
        std::optional<usize> load_out_;
        bool new_out_ = false;
        std::optional<usize> delete_out_;
        std::optional<Rename> rename_out_;
        usize made_ = 0; // Rows made, so each has its own name
        units::Seconds since_click_;
        std::optional<usize> last_clicked_;
    };

    /// The progress as the game writes it: three significant digits and a percent sign, e.g. "33.3%".
    [[nodiscard]] std::u16string career_percent(f32 percent);

} // namespace rct3::ui::screens::career
