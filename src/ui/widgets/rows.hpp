// SPDX-License-Identifier: GPL-3.0-or-later
//
// Rows made from one template of the layout files, one for each item of a list the owner keeps: a file of a
// folder, a career, a layer of the map. The rows lie top to bottom (or left to right), each as large as its
// template says, `gap` apart; one with no width (no height, in a row) is as wide as the widget. A row whose
// `group` field is not 0 starts a group, `group_gap` further on, unless it is the first.
//
// Each row has its own values (ui/values.hpp), one slot for each of the list's fields in their order, which the
// widgets of its template bind to by the field's name. The owner adds and takes away rows as its list changes,
// which builds them; nothing is built or looked up by name while the rows are only shown.
//
// A row is the template's widget, or, when the owner gives `make`, a widget of its own class that takes the
// template's placement, help and children, for a row that draws or is clicked in its own way.
#pragma once

#include "core/types.hpp"
#include "ui/values.hpp"
#include "ui/widget.hpp"
#include "ui/widgets/stack.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::ui::widgets
{

    class Rows : public Widget
    {
    public:
        /// The template's widget named `name`, bound to `values`; nothing when the template cannot be built, which
        /// the layout's check has ruled out.
        using BuildRow = std::function<std::unique_ptr<Widget>(std::string name, const ValueTable* values)>;
        Rows(std::string name, BuildRow build, std::vector<std::string> fields);

        StackDirection direction = StackDirection::Column;
        f32 gap = 0;
        std::optional<usize> group;                                    ///< The field that tells a row starts a group
        f32 group_gap = 0;                                             ///< Before such a row
        Align along = Align::Start;                                    ///< Where the rows lie: from the start or against the end
        std::function<std::unique_ptr<Widget>(std::string name)> make; ///< The owner's row class; set before adding rows

        Widget& add_row(std::string name);
        void remove_row(usize index);
        void clear_rows();
        [[nodiscard]] usize row_count() const
        {
            return rows_.size();
        }
        [[nodiscard]] Widget& row(usize index) const
        {
            return *rows_.at(index).widget;
        }
        [[nodiscard]] ValueTable& values(usize index) const
        {
            return *rows_.at(index).values;
        }
        [[nodiscard]] std::span<const std::string> fields() const
        {
            return fields_;
        }
        [[nodiscard]] std::optional<usize> field(std::string_view name) const;

        /// Places the rows; update() does it each frame, for a row whose group changed.
        void place();
        void update(const UpdateContext& context) override;

    private:
        struct Row
        {
            Widget* widget = nullptr;
            std::unique_ptr<ValueTable> values; ///< Where its widgets read, so it stays put as rows come and go
            Point size { };                     ///< As its template says
        };

        BuildRow build_;
        std::vector<std::string> fields_;
        std::vector<Row> rows_;
    };

} // namespace rct3::ui::widgets
