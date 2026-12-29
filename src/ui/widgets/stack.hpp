// SPDX-License-Identifier: GPL-3.0-or-later
//
// Children one after another, in a row or a column. Each child has a size (its slot) and is asked what it takes
// of it (Widget::fitted), so a child with nothing to show is left out and the rest close up; a stack inside a
// stack is as large as what it holds. Across the run each child stands in the middle.
//
// The stack itself covers its parent and lets the pointer through. Where the run lies in it is an anchor (a
// corner, the middle of an edge, or the centre) and an offset in from there. A run too long for the stack, less
// its margin at both ends, shrinks: every slot by the same share in both directions, so buttons stay square,
// down to two fifths. A scale multiplies every measure, each rounded to whole units, for a screen whose parts
// grow with the window while its text does not.
#pragma once

#include "core/types.hpp"
#include "ui/text_layout.hpp"
#include "ui/widget.hpp"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace rct3::ui::widgets
{

    enum class StackDirection : u8
    {
        Row,
        Column,
    };

    class Stack : public Widget
    {
    public:
        explicit Stack(std::string name);

        StackDirection direction = StackDirection::Row;
        f32 gap = 0;                     ///< Between two children
        Align horizontal = Align::Start; ///< Where the run lies in the stack
        Align vertical = Align::Start;
        Point offset;   ///< In from the anchored edges; from the middle where centred
        f32 margin = 0; ///< Kept clear at both ends and both sides before the run shrinks

        /// Appends a child whose slot is as large as its placement's offsets say (0: as the child takes).
        void add_slot(std::unique_ptr<Widget> child);
        /// Becomes `other`: takes its settings and its children.
        void take(Stack* other);
        /// For this stack and the stacks in it.
        void set_scale(f32 scale);
        [[nodiscard]] f32 scale() const
        {
            return scale_;
        }

        /// The run's size when it has `room` (0: no limit) along and across.
        [[nodiscard]] Point fitted(Point room) const override;
        /// Places the children for a stack of `size`, and those of the stacks in it. update() does it when the
        /// stack's size changes; call it after changing what the children hold.
        void arrange(Point size);
        void update(const UpdateContext& context) override;

    private:
        [[nodiscard]] Point lay(Point room, std::optional<Point> place_in) const;

        std::vector<Point> slots_; ///< Each child's size, in the order of children()
        f32 scale_ = 1;
        std::optional<Point> arranged_for_ { };
    };

} // namespace rct3::ui::widgets
