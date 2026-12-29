// SPDX-License-Identifier: GPL-3.0-or-later
//
// Text in a box, in one of the interface's font roles. Lets the pointer through, unless it is copyable: then
// pressing it selects all its text, shown on a tint, for Control+C to copy. Each update measures the text at
// the box's width, so a scroll area can tell how far wrapped text runs below the box.
#pragma once

#include "core/types.hpp"
#include "ui/font/set.hpp"
#include "ui/text_layout.hpp"
#include "ui/values.hpp"
#include "ui/widget.hpp"

#include <optional>
#include <string>

namespace rct3::ui::widgets
{

    class Label : public Widget
    {
    public:
        Label(std::string name, std::u16string text, font::FontRole font = font::FontRole::Small);

        std::u16string text;
        /// Set: the label shows this table's text at `slot` instead of `text` (see ui/values.hpp).
        const ValueTable* values = nullptr;
        usize slot = 0;
        font::FontRole font;
        TextStyle style;
        bool copyable = false;
        std::optional<Color> selection_colour { }; ///< Behind the text while selected; the palette's text_selection, as in an edit box, when unset

        [[nodiscard]] bool takes_pointer() const override
        {
            return copyable;
        }
        [[nodiscard]] bool takes_focus() const override
        {
            return copyable;
        }
        [[nodiscard]] CursorKind cursor(Point) const override
        {
            return copyable ? CursorKind::Text : CursorKind::Arrow;
        }
        bool on_key(const KeyPress& key) override;
        [[nodiscard]] std::optional<std::u16string> take_copied() override;
        [[nodiscard]] const std::u16string& shown() const
        {
            return values ? values->texts[slot] : text;
        }
        /// A label without text takes no room.
        [[nodiscard]] Point fitted(Point room) const override
        {
            return shown().empty() ? Point { } : room;
        }
        void update(const UpdateContext& context) override;
        [[nodiscard]] Rect extent() const override;
        void draw(DrawContext& context) const override;

    private:
        Point text_size_; // Widest line and all lines' height, as of the last update
        std::optional<std::u16string> copied_;
    };

} // namespace rct3::ui::widgets
