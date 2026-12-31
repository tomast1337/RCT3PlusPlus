// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/widgets/stack.hpp"

#include "core/types.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace rct3::ui::widgets
{

    namespace
    {
        constexpr f32 kSmallestShare = 0.4f; ///< A run shrinks no further, though it runs off the stack
    } // namespace

    Stack::Stack(std::string name)
        : Widget(std::move(name))
    {
    }

    void Stack::add_slot(std::unique_ptr<Widget> child)
    {
        slots_.push_back({ child->placement.offsets.width(), child->placement.offsets.height() });
        adopt(std::move(child));
    }

    void Stack::take(Stack* other)
    {
        direction = other->direction;
        gap = other->gap;
        horizontal = other->horizontal;
        vertical = other->vertical;
        offset = other->offset;
        margin = other->margin;
        scale_ = other->scale_;
        while (!other->children().empty())
            adopt(other->remove(other->children().front().get()));
        slots_ = std::move(other->slots_);
        other->slots_.clear();
        arranged_for_.reset();
    }

    void Stack::set_scale(f32 scale)
    {
        scale_ = scale;
        for (const auto& child : children())
        {
            if (auto* stack = dynamic_cast<Stack*>(child.get()))
                stack->set_scale(scale);
        }
    }

    Point Stack::lay(Point room, std::optional<Point> place_in) const
    {
        const bool column = direction == StackDirection::Column;
        const auto along = [column](Point p) { return column ? p.y : p.x; };
        const auto across = [column](Point p) { return column ? p.x : p.y; };
        const auto point = [column](f32 a, f32 c) { return column ? Point { c, a } : Point { a, c }; };
        const usize count = std::min(slots_.size(), children().size());
        const f32 space = std::round(gap * scale_);
        const auto wanted = [&](usize i) {
            if (!children()[i]->visible)
                return Point { };
            const Point slot { std::round(slots_[i].x * scale_), std::round(slots_[i].y * scale_) };
            f32 wide = across(slot);
            if (const f32 limit = across(room); limit > 0)
            {
                if (wide > 0)
                    wide = std::min(wide, limit);
                else
                    wide = limit;
            }
            return children()[i]->fitted(point(along(slot), wide));
        };

        f32 total = 0;
        f32 widest = 0;
        usize shown = 0;
        for (usize i = 0; i < count; ++i)
        {
            const Point want = wanted(i);
            if (along(want) <= 0)
                continue;
            total += along(want);
            widest = std::max(widest, across(want));
            ++shown;
        }
        if (shown > 1)
            total += space * static_cast<f32>(shown - 1);
        f32 shrink = 1;
        if (along(room) > 0 && total > along(room))
            shrink = std::max(along(room) / total, kSmallestShare);
        const Point run = point(total * shrink, widest * shrink);
        if (!place_in)
            return run;

        const auto start = [](Align align, f32 length, f32 taken, f32 in) {
            switch (align)
            {
                case Align::Start:
                    return in;
                case Align::Centre:
                    // Floored, not rounded: on an odd width the tool row keeps the place it always had.
                    return std::floor((length - taken) / 2) + in;
                case Align::End:
                    return length - taken - in;
            }
            return in;
        };
        const Point corner { start(horizontal, place_in->x, run.x, offset.x), start(vertical, place_in->y, run.y, offset.y) };
        f32 at = along(corner);
        for (usize i = 0; i < count; ++i)
        {
            Widget& child = *children()[i];
            const Point want = wanted(i);
            if (along(want) <= 0)
            {
                child.placement = top_left(0, 0, 0, 0);
                continue;
            }
            const Point size { want.x * shrink, want.y * shrink };
            const Point spot = point(at, across(corner) + std::round((across(run) - across(size)) / 2));
            child.placement = top_left(spot.x, spot.y, size.x, size.y);
            if (auto* stack = dynamic_cast<Stack*>(&child))
                stack->arrange(size);
            at += along(size) + space * shrink;
        }
        return run;
    }

    Point Stack::fitted(Point room) const
    {
        return lay(room, std::nullopt);
    }

    void Stack::arrange(Point size)
    {
        const f32 clear = 2 * margin * scale_;
        // At least a unit of room: none at all would read as no limit.
        (void)lay({ std::max(1.0f, size.x - clear), std::max(1.0f, size.y - clear) }, size);
        arranged_for_ = size;
    }

    void Stack::update(const UpdateContext&)
    {
        const Point size { rect().width(), rect().height() };
        if (!arranged_for_ || arranged_for_->x != size.x || arranged_for_->y != size.y)
            arrange(size);
    }

} // namespace rct3::ui::widgets
