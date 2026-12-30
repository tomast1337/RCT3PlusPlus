// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/build/designs.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "ui/skin/library.hpp"

#include <algorithm>
#include <format>

namespace rct3::ui::screens::build
{

    namespace
    {
        constexpr usize kCustomRow = 0; ///< Id of the row that builds a custom track; it stays first
    } // namespace

    std::expected<std::unique_ptr<Widget>, std::string> build_design_browser(const InterfaceLayout* layout, const Palette* palette)
    {
        const BuildContext context { .palette = palette };
        auto held = build_part(layout, kDesignsPart, &context);
        if (!held)
            return held;
        if ((*held)->placement.offsets.width() <= 0 || (*held)->placement.offsets.height() <= 0)
            return std::unexpected(std::format("{} needs a size", kDesignsPart));
        if (!(*held)->find("list") || dynamic_cast<const widgets::ColumnTable*>(&*(*held)->find("list")) == nullptr)
            return std::unexpected(std::format("{} needs a table named list", kDesignsPart));
        for (const std::string_view group : { "details", "details/picture", "details/lines" })
        {
            if (!(*held)->find(group))
                return std::unexpected(std::format("{} needs a group named {}", kDesignsPart, group));
        }
        for (const std::string_view button : { "details/previous_train", "details/next_train", "build", "cancel" })
        {
            if (!(*held)->find(button) || dynamic_cast<const widgets::Button*>(&*(*held)->find(button)) == nullptr)
                return std::unexpected(std::format("{} needs a button named {}", kDesignsPart, button));
        }
        if (!(*held)->find("details/train") || dynamic_cast<const widgets::Label*>(&*(*held)->find("details/train")) == nullptr)
            return std::unexpected(std::format("{} needs a label named details/train", kDesignsPart));
        return held;
    }

    DesignBrowser::DesignBrowser(std::string name, const DesignBrowserStyle* style, std::unique_ptr<Widget> held, std::u16string title, std::string icon, std::vector<widgets::TableColumn> columns, std::vector<widgets::TableRow> rows, std::u16string build_text, std::u16string cancel_text)
        : widgets::Window(std::move(name), style->window, held->placement.offsets.width() + style->window.content_inset.x0 + style->window.content_inset.x1, held->placement.offsets.height() + style->window.content_inset.y0 + style->window.content_inset.y1)
        , style_(*style)
    {
        this->title = std::move(title);
        this->icon = std::move(icon);
        Widget& body = content();
        while (!held->children().empty())
            body.adopt(held->remove(held->children().front().get()));
        table_ = core::as_pointer(body.find_as<widgets::ColumnTable>("list"));
        table_->columns = std::move(columns);
        table_->rows = std::move(rows);

        details_ = core::as_pointer(body.find("details"));
        picture_box_ = core::as_pointer(details_->find("picture"));
        lines_ = core::as_pointer(details_->find("lines"));
        previous_ = core::as_pointer(details_->find_as<widgets::Button>("previous_train"));
        next_ = core::as_pointer(details_->find_as<widgets::Button>("next_train"));
        train_ = core::as_pointer(details_->find_as<widgets::Label>("train"));
        train_->style.colour = style->text_colour;

        build_button_ = core::as_pointer(body.find_as<widgets::Button>("build"));
        build_button_->text = std::move(build_text);
        build_button_->text_inset = style->button_inset;
        cancel_button_ = core::as_pointer(body.find_as<widgets::Button>("cancel"));
        cancel_button_->text = std::move(cancel_text);
        cancel_button_->text_inset = style->button_inset;
        default_button = build_button_;
        cancel_button = cancel_button_;

        widgets::sort_table_rows(&table_->rows, 0, false);
        std::ranges::stable_partition(table_->rows, [](const widgets::TableRow& r) { return r.id == kCustomRow; });
        table_->sorted_by = 0;
        table_->select(0);
        show_train({ }, false);
    }

    void DesignBrowser::show_design(TextureId picture, std::vector<info::InfoLine> lines, bool buildable)
    {
        picture_ = picture;
        while (!lines_->children().empty())
            (void)lines_->remove(&(*lines_->children().back()));
        f32 y = 0;
        for (usize i = 0; i < lines.size(); ++i)
        {
            info::InfoLine& l = lines[i];
            const bool both = !l.value.empty();
            widgets::Label& label = lines_->add<widgets::Label>(info::keyed_name(l.name, "label", i), std::move(l.label));
            label.placement = { { 0, 0, both ? style_.value_column : 1, 0 }, { 0, y, 0, y + style_.line_height } };
            label.style.colour = style_.text_colour;
            label.style.wrap = !both;
            if (both)
            {
                widgets::Label& value = lines_->add<widgets::Label>(info::keyed_name(l.name, "value", i), std::move(l.value));
                value.placement = { { style_.value_column, 0, 1, 0 }, { 0, y, 0, y + style_.line_height } };
                value.style.colour = style_.text_colour;
            }
            y += style_.line_height * (both ? 1 : 2);
        }
        build_button_->enabled = buildable;
    }

    void DesignBrowser::show_train(std::u16string name, bool steps)
    {
        train_->text = std::move(name);
        previous_->visible = steps;
        next_->visible = steps;
    }

    void DesignBrowser::update(const UpdateContext& context)
    {
        widgets::Window::update(context);
        if (const auto column = table_->take_sort())
        {
            const bool descending = table_->sorted_by == column && !table_->descending;
            const auto selected = table_->selected() ? std::optional(table_->rows.at(*table_->selected()).id) : std::nullopt;
            widgets::sort_table_rows(&table_->rows, *column, descending);
            std::ranges::stable_partition(table_->rows, [](const widgets::TableRow& r) { return r.id == kCustomRow; });
            table_->sorted_by = column;
            table_->descending = descending;
            const auto found = selected ? std::ranges::find(table_->rows, *selected, &widgets::TableRow::id) : table_->rows.end();
            table_->select(found == table_->rows.end() ? std::nullopt : std::optional(static_cast<usize>(found - table_->rows.begin())));
        }
        const auto selected = table_->selected() ? std::optional(table_->rows.at(*table_->selected()).id) : std::nullopt;
        if (selected != shown_)
        {
            shown_ = selected;
            if (selected)
                picked_ = selected;
        }
        if (previous_->take_click())
            train_step_ = -1;
        if (next_->take_click())
            train_step_ = 1;
        if ((build_button_->take_click() || table_->take_activate()) && build_button_->enabled && shown_)
            build_ = shown_;
        if (cancel_button_->take_click())
            cancel_ = true;
    }

    void DesignBrowser::draw(DrawContext& context) const
    {
        widgets::Window::draw(context);
        if (picture_ == 0 || !details_->visible)
            return;
        const Rect& r = picture_box_->rect();
        skin::draw_skin(&context.list, context.skins.find(style_.border), r);
        context.list.image({ r.x0 + 2, r.y0 + 2, r.x1 - 2, r.y1 - 2 }, picture_, { 0, 0, 1, 1 });
    }

} // namespace rct3::ui::screens::build
