// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/widgets/rows.hpp"

#include "core/types.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace rct3::ui::widgets
{

    Rows::Rows(std::string name, BuildRow build, std::vector<std::string> fields)
        : Widget(std::move(name))
        , build_(std::move(build))
        , fields_(std::move(fields))
    {
    }

    std::optional<usize> Rows::field(std::string_view name) const
    {
        const auto found = std::ranges::find(fields_, name);
        if (found == fields_.end())
            return std::nullopt;
        return static_cast<usize>(found - fields_.begin());
    }

    Widget& Rows::add_row(std::string name)
    {
        auto values = std::make_unique<ValueTable>();
        for (const std::string& field : fields_)
            (void)values->add(field);
        std::unique_ptr<Widget> built = build_(name, values.get());
        if (!built)
            built = std::make_unique<Widget>(name);
        const Point size { built->placement.offsets.width(), built->placement.offsets.height() };
        std::unique_ptr<Widget> row = std::move(built);
        if (make)
        {
            std::unique_ptr<Widget> own = make(std::move(name));
            own->tooltip = row->tooltip;
            own->clip_children = row->clip_children;
            while (!row->children().empty())
                own->adopt(row->remove(row->children().front().get()));
            row = std::move(own);
        }
        Widget& added = *row;
        adopt(std::move(row));
        rows_.push_back({ .widget = &added, .values = std::move(values), .size = size });
        place();
        return added;
    }

    void Rows::remove_row(usize index)
    {
        if (index >= rows_.size())
            return;
        (void)remove(rows_[index].widget);
        rows_.erase(rows_.begin() + static_cast<std::ptrdiff_t>(index));
        place();
    }

    void Rows::clear_rows()
    {
        for (const Row& row : rows_)
            (void)remove(row.widget);
        rows_.clear();
    }

    void Rows::place()
    {
        const bool column = direction == StackDirection::Column;
        const auto starts_group = [&](usize i) { return i > 0 && group && rows_[i].values->numbers[*group] != 0; };
        f32 total = 0;
        for (usize i = 0; i < rows_.size(); ++i)
        {
            if (i > 0)
                total += gap;
            if (starts_group(i))
                total += group_gap;
            total += column ? rows_[i].size.y : rows_[i].size.x;
        }
        // Against the end, the rows hang from it, so they follow it as the widget is resized.
        const f32 tied = along == Align::End ? 1.0f : 0.0f;
        f32 at = along == Align::End ? -total : 0;
        for (usize i = 0; i < rows_.size(); ++i)
        {
            if (i > 0)
                at += gap;
            if (starts_group(i))
                at += group_gap;
            const Point size = rows_[i].size;
            const f32 length = column ? size.y : size.x;
            const f32 across = column ? size.x : size.y;
            // No width across: as wide as the widget.
            const f32 across_end = across > 0 ? 0.0f : 1.0f;
            Placement placed;
            if (column)
                placed = { { 0, tied, across_end, tied }, { 0, at, across, at + length } };
            else
                placed = { { tied, 0, tied, across_end }, { at, 0, at + length, across } };
            rows_[i].widget->placement = placed;
            at += length;
        }
    }

    void Rows::update(const UpdateContext&)
    {
        place();
    }

} // namespace rct3::ui::widgets
