// SPDX-License-Identifier: GPL-3.0-or-later
//
// The window that offers the saved designs of a tracked ride's kind before its track is built, as the game's
// does. On the left the designs as a list sorted by the heading pressed, the row that builds a custom track
// always first; on the right a picture of the picked design's track from above, what it measured (its
// ground, price, ratings and test results), and the train it will be built with, which the arrows beside
// its name step through. Along the bottom "Build this" and "Cancel".
//
// The window knows nothing of the designs. The owner gives the rows (the custom track's row with id 0 and the
// designs' after it); hears with take_picked() which row was picked and answers with show_design(); hears
// with take_train_step() an arrow pressed and answers with show_train(); and hears with take_build() the
// row to build, from the button or a row double-clicked. A locked row cannot be built: the owner gives its
// lines as the reason and switches the button off with show_design().
//
// The window's size and what it holds are the layout file's part "build.designs" (build_design_browser); a
// design's lines are laid out here.
#pragma once

#include "core/types.hpp"
#include "ui/draw_list.hpp"
#include "ui/layout.hpp"
#include "ui/screens/info/panel.hpp"
#include "ui/widgets/button.hpp"
#include "ui/widgets/column_table.hpp"
#include "ui/widgets/label.hpp"
#include "ui/widgets/window.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace rct3::ui::screens::build
{

    struct DesignBrowserStyle
    {
        widgets::WindowStyle window;
        Rect button_inset;  ///< Of the text buttons' text; see Button::text_inset
        std::string border; ///< Around the picture
        Color text_colour { };
        /// Of a design's lines, in units.
        f32 line_height = 14;
        f32 value_column = 0.66f; ///< Of the details' width
    };

    inline constexpr std::string_view kDesignsPart = "build.designs";

    /// The layout's part "build.designs", built: an error when it has no size or lacks a widget the window finds
    /// by name.
    [[nodiscard]] std::expected<std::unique_ptr<Widget>, std::string> build_design_browser(const InterfaceLayout* layout, const Palette* palette);

    class DesignBrowser : public widgets::Window
    {
    public:
        /// `title` on the frame, `icon` in its corner; `columns` over `rows`, sorted by the first column.
        /// `held` is what build_design_browser gave.
        DesignBrowser(std::string name, const DesignBrowserStyle* style, std::unique_ptr<Widget> held, std::u16string title, std::string icon, std::vector<widgets::TableColumn> columns, std::vector<widgets::TableRow> rows, std::u16string build_text, std::u16string cancel_text);

        /// The id of the row picked since the last call.
        [[nodiscard]] std::optional<usize> take_picked()
        {
            return std::exchange(picked_, std::nullopt);
        }
        /// -1 or 1 for each press of the train's arrows since the last call, the last one.
        [[nodiscard]] std::optional<i32> take_train_step()
        {
            return std::exchange(train_step_, std::nullopt);
        }
        /// The id of the row to build, once asked.
        [[nodiscard]] std::optional<usize> take_build()
        {
            return std::exchange(build_, std::nullopt);
        }
        /// Whether Cancel was pressed, once.
        [[nodiscard]] bool take_cancel()
        {
            return std::exchange(cancel_, false);
        }

        /// Shows the picked design: `picture` (0 for none) and `lines`; whether it may be built.
        void show_design(TextureId picture, std::vector<info::InfoLine> lines, bool buildable);
        /// Shows the train's name; the arrows only when there is more than one train to step through.
        void show_train(std::u16string name, bool steps);

        [[nodiscard]] widgets::ColumnTable& table() const
        {
            return *table_;
        }

        void update(const UpdateContext& context) override;
        void draw(DrawContext& context) const override;

    private:
        DesignBrowserStyle style_;
        widgets::ColumnTable* table_ = nullptr;
        Widget* details_ = nullptr; ///< The picture's place, then the lines, made again with each design
        Widget* picture_box_ = nullptr;
        Widget* lines_ = nullptr;
        widgets::Label* train_ = nullptr;
        widgets::Button* previous_ = nullptr;
        widgets::Button* next_ = nullptr;
        widgets::Button* build_button_ = nullptr;
        widgets::Button* cancel_button_ = nullptr;
        TextureId picture_ = 0;
        std::optional<usize> shown_; ///< Id of the row the details are of
        std::optional<usize> picked_;
        std::optional<i32> train_step_;
        std::optional<usize> build_;
        bool cancel_ = false;
    };

} // namespace rct3::ui::screens::build
