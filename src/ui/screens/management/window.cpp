// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/management/window.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "ui/widgets/panel.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <utility>

namespace rct3::ui::screens::management
{

    namespace
    {
        /// A text button's width for `text`, without measuring: enough for the small font's letters.
        constexpr f32 kLetterWidth = 7; // A long text of 6 a letter ran past its button
        constexpr f32 kTextButtonMargin = 24;
        constexpr f32 kNarrowestTextButton = 70;
        constexpr usize kSeriesPerRow = 4; ///< Names of a graph's series in a row under it, at most
        /// Words under a graph's marks, at most; the rest are left out, evenly. Chosen by eye: a year of months
        /// fits the window without the words running into each other.
        constexpr usize kMostMarkWords = 8;
        /// A half line's value, at the right end of its half.
        constexpr f32 kHalfValueWidth = 60;
        /// A word under a graph's mark, centred on it.
        constexpr f32 kMarkWordWidth = 60;

        Placement band(f32 x0, f32 x1, f32 y, f32 height)
        {
            // From fraction x0 to fraction x1 of the page's width.
            return { { x0, 0, x1, 0 }, { 0, y, 0, y + height } };
        }
    } // namespace

    std::expected<std::unique_ptr<Widget>, std::string> build_management_window(const InterfaceLayout* layout, const Palette* palette)
    {
        ValueTable values;
        values.add_list(std::string(kManagementTabRows), { });
        const BuildContext context { .values = &values, .palette = palette };
        auto held = build_part(layout, kManagementWindowPart, &context);
        if (!held)
            return held;
        if (!(*held)->find("caption") || dynamic_cast<const widgets::Label*>(&*(*held)->find("caption")) == nullptr)
            return std::unexpected(std::format("{} needs a label named caption", kManagementWindowPart));
        for (const std::string_view group : { "page", "page/lines", "page/controls" })
        {
            if (!(*held)->find(group))
                return std::unexpected(std::format("{} needs a group named {}", kManagementWindowPart, group));
        }
        if (!(*held)->find("page/table") || dynamic_cast<const widgets::ColumnTable*>(&*(*held)->find("page/table")) == nullptr)
            return std::unexpected(std::format("{} needs a table named table in its page", kManagementWindowPart));
        auto* tabs = dynamic_cast<widgets::Rows*>(core::as_pointer((*held)->find("tabs")));
        if (tabs == nullptr)
            return std::unexpected(std::format("{} needs a group named tabs with rows bound to {}", kManagementWindowPart, kManagementTabRows));
        const bool button = dynamic_cast<const widgets::Button*>(&tabs->add_row("tab")) != nullptr;
        tabs->clear_rows();
        if (!button)
            return std::unexpected(std::format("{}/tabs: each row is a button", kManagementWindowPart));
        return held;
    }

    ManagementWindow::ManagementWindow(std::string name, const ManagementWindowStyle* style, std::unique_ptr<Widget> held, f32 width, f32 height, std::vector<ManagementTab> tabs, usize picked)
        : widgets::Window(std::move(name), style->window, width, height)
        , style_(*style)
    {
        Widget& body = content();
        while (!held->children().empty())
            body.adopt(held->remove(held->children().front().get()));
        caption_ = core::as_pointer(body.find_as<widgets::Label>("caption"));
        tab_list_ = core::as_pointer(body.find_as<widgets::Rows>("tabs"));
        for (usize i = 0; i < tabs.size(); ++i)
        {
            auto& tab = static_cast<widgets::Button&>(tab_list_->add_row(tabs[i].icon));
            tab.skin = tabs[i].icon;
            tab.tooltip = tabs[i].name;
            tabs_.push_back(&tab);
            names_.push_back(std::move(tabs[i].name));
        }
        // The caption ends where the tabs begin.
        caption_->placement.offsets.x1 = -style->gap;
        if (!tabs_.empty())
            caption_->placement.offsets.x1 += tabs_.front()->placement.offsets.x0;
        // With one tab there is nothing to pick.
        if (tabs_.size() == 1)
            tabs_.front()->visible = false;
        sorts_.resize(tabs_.size());

        page_ = core::as_pointer(body.find("page"));
        lines_ = core::as_pointer(page_->find("lines"));
        controls_box_ = core::as_pointer(page_->find("controls"));
        table_ = core::as_pointer(page_->find_as<widgets::ColumnTable>("table"));
        table_->visible = false;
        // The box a page's lines scroll in when it asks, in its frame over the whole page.
        list_border_ = &page_->add<widgets::Panel>("list_border", style_.list_border);
        list_border_->placement = { { 0, 0, 1, 1 }, { } };
        list_ = &page_->add<widgets::ScrollArea>("list", style_.scroll);
        list_->placement = { { 0, 0, 1, 1 }, { 2, 2, -2, -2 } };
        list_->visible = false;
        list_border_->visible = false;
        open_tab(std::min(picked, tabs_.empty() ? 0 : tabs_.size() - 1));
    }

    void ManagementWindow::open_tab(usize i)
    {
        if (i >= tabs_.size())
        {
            caption_->text.clear();
            return;
        }
        tab_ = i;
        for (usize t = 0; t < tabs_.size(); ++t)
            tabs_[t]->on = t == i;
        caption_->text = names_[i];
    }

    void ManagementWindow::show_page(const ManagementPage* shown)
    {
        page_age_ = { };

        // 1. Clear the last page. The fan goes with the buttons, and comes back beside the same button if it is still
        // there.
        const std::optional<usize> choosing = choosing_;
        close_choices();
        while (!lines_->children().empty())
            (void)lines_->remove(&(*lines_->children().back()));
        Widget& listed = list_->content();
        while (!listed.children().empty())
            (void)listed.remove(&(*listed.children().back()));
        Widget& list_border = *list_border_;
        list_->visible = shown->scrolls;
        list_border.visible = shown->scrolls;
        list_border.placement.offsets.y0 = 0;
        list_->placement.offsets.y0 = 2;
        buttons_.clear();
        button_choices_.clear();
        marks_.clear();
        ranges_.clear();

        // 2. The lines, a row each, or two half lines side by side; in the scrolling box when the page asks, all
        // but its heading lines, which stand above the box.
        f32 y = 0; // Down the page, past what is placed so far
        {
            Widget* into = shown->scrolls && shown->heading_lines == 0 ? &listed : lines_;
            const auto label = [&](std::string name, const std::u16string& text, Placement placement, Color colour, Align align = Align::Start) -> widgets::Label& {
                widgets::Label& l = into->add<widgets::Label>(std::move(name), text, font::FontRole::Small);
                l.placement = placement;
                l.style.colour = colour;
                l.style.horizontal = align;
                return l;
            };
            const auto picture = [&](std::string name, const std::string& skin, Placement placement) { into->add<widgets::Panel>(std::move(name), skin).placement = placement; };
            f32 indent = 0;          // Of the lines under a band
            bool right = false;      // Whether the row has a half line on its left, waiting for one on its right
            bool after_band = false; // Whether the line just placed was a band
            for (usize i = 0; i < shown->lines.size(); ++i)
            {
                const info::InfoLine& l = shown->lines[i];
                if (shown->scrolls && i == shown->heading_lines && i > 0)
                {
                    // The scrolling box starts under the heading lines.
                    y += style_.gap;
                    list_border.placement.offsets.y0 = y;
                    list_->placement.offsets.y0 = y + 2;
                    into = &listed;
                    y = 0;
                }
                const bool heading = shown->scrolls && i < shown->heading_lines;
                const bool under_band = std::exchange(after_band, false);
                if (l.half)
                {
                    const f32 x0 = right ? 0.5f : 0;
                    label(info::keyed_name(l.name, "label", i), l.label, { { x0, 0, x0 + 0.5f, 0 }, { right ? style_.pair_gap / 2 : 0, y, -style_.pair_gap / 2 - kHalfValueWidth, y + style_.line_height } }, style_.text_colour);
                    label(info::keyed_name(l.name, "value", i), l.value, { { x0 + 0.5f, 0, x0 + 0.5f, 0 }, { -style_.pair_gap / 2 - kHalfValueWidth, y, -style_.pair_gap / 2, y + style_.line_height } }, style_.text_colour, Align::End);
                    if (right)
                        y += style_.line_height;
                    right = !right;
                    continue;
                }
                if (right)
                {
                    y += style_.line_height;
                    right = false;
                }
                if (l.large)
                {
                    // The page's title, or with an icon a band over the lines below it, which are set in past
                    // the icon; any value icon at the band's end.
                    const f32 middle = (style_.large_height - style_.line_icon) / 2;
                    indent = 0;
                    if (!l.icon.empty())
                    {
                        // A thin gap between two bands, so they read apart.
                        if (under_band)
                            y += 2;
                        auto& band = into->add<widgets::Panel>(info::keyed_name(l.name, "band", i), std::string { });
                        band.placement = { { 0, 0, 1, 0 }, { 0, y, 0, y + style_.large_height } };
                        band.colour = style_.band;
                        const f32 icon_top = (style_.large_height - style_.band_icon) / 2;
                        picture(info::keyed_name(l.name, "icon", i), l.icon, top_left(style_.gap, y + icon_top, style_.band_icon, style_.band_icon));
                        indent = style_.band_indent;
                    }
                    after_band = !l.icon.empty();
                    if (!l.value_icon.empty())
                        picture(info::keyed_name(l.name, "value_icon", i), l.value_icon, top_right(style_.gap, y + middle, style_.line_icon, style_.line_icon));
                    widgets::Label& title = label(info::keyed_name(l.name, "label", i), l.label, { { 0, 0, 1, 0 }, { indent, y, 0, y + style_.large_height } }, style_.text_colour);
                    title.font = font::FontRole::Large;
                    title.style.vertical = Align::Centre;
                    y += style_.large_height;
                    continue;
                }
                if (heading && l.plain)
                {
                    // A line of text in a frame of its own, as a scenario's description.
                    // shortcut: one line high, text past the frame's width is cut off; let it wrap when a page needs more.
                    auto& frame = into->add<widgets::Panel>(info::keyed_name(l.name, "frame", i), style_.list_border);
                    frame.placement = band(0, 1, y, style_.line_height + 6);
                    Placement inside = band(0, 1, y + 3, style_.line_height);
                    inside.offsets.x0 = 4;
                    inside.offsets.x1 = -4;
                    label(info::keyed_name(l.name, "label", i), l.label, inside, style_.text_colour);
                    y += style_.line_height + 6;
                    continue;
                }
                // Room at the line's end for its tick box and its picture, right to left.
                f32 end = 0;
                if (l.ticked)
                {
                    // A rule between one goal's lines and the next one's.
                    if (!under_band && y > 0)
                    {
                        auto& rule = into->add<widgets::Panel>(info::keyed_name(l.name, "rule", i), std::string { });
                        rule.placement = { { 0, 0, 1, 0 }, { 0, y + 1, 0, y + 2 } };
                        rule.colour = style_.band;
                        y += 3;
                    }
                    const f32 top = y + (style_.line_height - style_.tick_size) / 2;
                    picture(info::keyed_name(l.name, "box", i), style_.tick_box, top_right(style_.gap, top, style_.tick_size, style_.tick_size));
                    if (*l.ticked)
                        picture(info::keyed_name(l.name, "tick", i), style_.tick, top_right(style_.gap, top, style_.tick_size, style_.tick_size));
                    end = style_.tick_size + style_.gap * 2;
                }
                if (!l.value_icon.empty())
                {
                    picture(info::keyed_name(l.name, "value_icon", i), l.value_icon, top_right(end + style_.gap, y, style_.line_icon, style_.line_icon));
                    end += style_.line_icon + style_.gap * 2;
                }
                if (l.value.empty())
                {
                    // A heading over the lines below it, with a little room above unless it starts the page.
                    if (y > 0 && !l.plain)
                        y += style_.gap / 2;
                    Placement across = band(0, 1, y, style_.line_height);
                    across.offsets.x0 = indent;
                    across.offsets.x1 = -end;
                    label(info::keyed_name(l.name, "label", i), l.label, across, l.plain ? style_.text_colour : style_.heading_colour);
                }
                else
                {
                    Placement name = band(0, style_.value_column, y, style_.line_height);
                    name.offsets.x0 = indent;
                    label(info::keyed_name(l.name, "label", i), l.label, name, style_.text_colour);
                    Placement value = band(style_.value_column, 1, y, style_.line_height);
                    if (l.bar)
                    {
                        // The value after its bar.
                        const Placement bar = { { style_.value_column, 0, style_.value_column, 0 }, { 0, y + 1, style_.bar_width, y + style_.line_height - 1 } };
                        auto& back = into->add<widgets::Panel>(info::keyed_name(l.name, "bar", i), std::string { });
                        back.placement = bar;
                        back.colour = style_.bar_back;
                        auto& filled = into->add<widgets::Panel>(info::keyed_name(l.name, "filled", i), std::string { });
                        filled.placement = bar;
                        filled.placement.offsets.x1 = std::round(style_.bar_width * std::clamp(*l.bar, 0.0f, 1.0f));
                        filled.colour = l.bar_colour;
                        value.offsets.x0 = style_.bar_width + style_.gap;
                    }
                    label(info::keyed_name(l.name, "value", i), l.value, value, style_.text_colour);
                }
                y += style_.line_height;
            }
            if (right)
                y += style_.line_height;
        }

        // 3. The controls, a row each. The widgets stay while the controls are the same ones, so a drag goes on.
        {
            const bool same = std::ranges::equal(shown->controls, controls_, [](const info::InfoControl& a, const Control& b) { return a.id == b.control.id && a.kind == b.control.kind; });
            // Over the whole page, an empty box would take the wheel from the graph under it.
            controls_box_->visible = !shown->controls.empty();
            if (!same)
            {
                while (!controls_box_->children().empty())
                    (void)controls_box_->remove(&(*controls_box_->children().back()));
                controls_.clear();
                for (usize i = 0; i < shown->controls.size(); ++i)
                {
                    const info::InfoControl& c = shown->controls[i];
                    Control made { .control = c };
                    made.label = &controls_box_->add<widgets::Label>(info::keyed_name(c.name, "label", i), std::u16string { }, font::FontRole::Small);
                    const std::string name = info::keyed_name(c.name, c.name.empty() ? "control" : "", i);
                    if (c.kind == info::InfoControlKind::Number)
                    {
                        auto& n = controls_box_->add<widgets::Spinner>(name, style_.spinner);
                        n.field().visible = false;
                        made.widget = &n;
                    }
                    else if (c.kind == info::InfoControlKind::Bar)
                    {
                        made.widget = &controls_box_->add<widgets::Slider>(name, style_.bar);
                    }
                    if (made.widget != nullptr)
                        made.shown = &controls_box_->add<widgets::Label>(info::keyed_name(c.name, "value", i), std::u16string { }, font::FontRole::Small);
                    controls_.push_back(made);
                }
            }
            for (usize i = 0; i < controls_.size(); ++i)
            {
                const info::InfoControl& c = shown->controls[i];
                Control& at = controls_[i];
                at.control = c;
                const bool words = at.widget == nullptr;
                if (words && y > 0)
                    y += style_.gap / 2;
                at.label->text = c.label;
                at.label->style.colour = words ? style_.heading_colour : style_.text_colour;
                at.label->tooltip = c.help;
                at.label->placement = band(0, words ? 1 : style_.value_column, y, style_.line_height);
                if (!words)
                {
                    // The arrows or the bar in the value column, the value in words after them.
                    const f32 width = c.kind == info::InfoControlKind::Number ? style_.spinner.arrow_width : style_.bar_width;
                    at.widget->placement = { { style_.value_column, 0, style_.value_column, 0 }, { 0, y, width, y + style_.line_height } };
                    at.widget->enabled = c.enabled;
                    at.widget->tooltip = c.help;
                    if (auto* n = dynamic_cast<widgets::Spinner*>(at.widget))
                    {
                        n->minimum = c.minimum;
                        n->maximum = c.maximum;
                        n->step = c.step;
                        n->set_value(c.value);
                    }
                    else if (auto* b = dynamic_cast<widgets::Slider*>(at.widget))
                    {
                        b->minimum = static_cast<f32>(c.minimum);
                        b->maximum = static_cast<f32>(c.maximum);
                        b->step = static_cast<f32>(c.step);
                        b->set_value(static_cast<f32>(c.value));
                    }
                    at.shown->text = c.shown;
                    at.shown->style.colour = style_.text_colour;
                    at.shown->placement = { { style_.value_column, 0, 1, 0 }, { width + style_.gap, y, 0, y + style_.line_height } };
                }
                y += style_.line_height;
            }
        }

        // 4. The graph. Room the buttons take from the page's bottom, kept clear by the graph and the table.
        f32 bottom = 0;
        for (const ManagementButton& b : shown->buttons)
            bottom = std::max(bottom, (b.text.empty() ? style_.icon_button_size : style_.button_height) + style_.gap);
        plot_ = nullptr;
        graph_ = shown->graph;
        graph_slots_ = shown->graph_slots;
        graph_ticks_ = shown->graph_ticks;
        graph_when_ = shown->graph_when;
        graph_ranges_ = shown->graph_ranges;
        series_ticks_.clear();
        axis_.fill(nullptr);
        if (!shown->graph.empty())
        {
            if (y > 0)
                y += style_.gap;
            // The spans to pick, in a row at the right above the plot.
            f32 right = 0;
            for (usize i = shown->graph_ranges.size(); i-- > 0;)
            {
                const GraphRange& range = shown->graph_ranges[i];
                widgets::Button& button = lines_->add<widgets::Button>(std::format("range{}", i), style_.button);
                button.text = range.name;
                button.text_inset = style_.button_inset;
                const f32 width = std::max(kNarrowestTextButton, static_cast<f32>(range.name.size()) * kLetterWidth + kTextButtonMargin);
                button.placement = top_right(right, y, width, style_.button_height);
                right += width + style_.gap / 2;
                ranges_.insert(ranges_.begin(), &button);
            }
            if (!ranges_.empty())
                y += style_.button_height + style_.gap / 2;
            // The series' ticks and names under the plot, a few to a row, and under the plot the marks' words. A
            // page with nothing under its graph gives the graph all the room down to the buttons.
            const usize n = shown->graph.size();
            const usize per_row = n <= kSeriesPerRow ? n : (n + 1) / 2;
            const usize name_rows = (n + per_row - 1) / per_row;
            const bool marked = std::ranges::any_of(shown->graph_ticks, [](const info::InfoTick& t) { return !t.label.empty(); });
            const f32 names = static_cast<f32>(name_rows) * style_.line_height + (marked ? style_.line_height : 0);
            const bool fill = shown->columns.empty() && shown->note.empty();
            // Half a line above for the top number's upper half; the plot's top and bottom, each an anchor and an
            // offset down the page.
            const f32 top = y + style_.line_height / 2;
            const f32 bottom_anchor = fill ? 1 : 0;
            const f32 plot_bottom = fill ? -bottom - names - 1 : top + style_.plot_height;
            // A share of the way down the plot, as an anchor and an offset.
            const auto down = [&](f32 share) { return std::pair(share * bottom_anchor, top + share * (plot_bottom - top)); };
            widgets::LinePlot& plot = lines_->add<widgets::LinePlot>("graph");
            plot.placement = { { 0, 0, 1, bottom_anchor }, { style_.axis_width, top, 0, plot_bottom } };
            plot.background = style_.plot_background;
            plot.rule_colour = style_.plot_rule;
            plot.slots = shown->graph_slots;
            plot.most_slots = shown->graph_ranges.empty() ? 0 : shown->graph_slots;
            for (const info::InfoTick& t : shown->graph_ticks)
                plot.ticks.push_back({ t.back, !t.label.empty() });
            plot_ = &plot;
            for (usize k = 0; k < axis_.size(); ++k)
            {
                const auto [anchor, offset] = down(static_cast<f32>(k) / static_cast<f32>(axis_.size() - 1));
                widgets::Label& number = lines_->add<widgets::Label>(std::format("axis{}", k), std::u16string { }, font::FontRole::Tiny);
                number.placement = { { 0, anchor, 0, anchor }, { 0, offset - style_.line_height / 2, style_.axis_width - style_.gap / 2, offset + style_.line_height / 2 } };
                number.style.colour = style_.text_colour;
                number.style.horizontal = Align::End;
                number.style.vertical = Align::Centre;
                axis_[k] = &number;
            }
            // Under the plot: the marks' words, centred on them, then the ticks.
            const auto [under_anchor, under] = down(1);
            marks_top_ = { under_anchor, under + 1 };
            span_graph();
            const f32 names_top = under + 1 + (marked ? style_.line_height : 0);
            for (usize i = 0; i < n; ++i)
            {
                const Color colour = style_.series_colours.empty() ? style_.text_colour : style_.series_colours[i % style_.series_colours.size()];
                const f32 column = static_cast<f32>(i % per_row);
                const f32 row = static_cast<f32>(i / per_row);
                const f32 across = static_cast<f32>(per_row);
                const f32 row_top = names_top + row * style_.line_height;
                const std::string key = info::keyed_name(shown->graph[i].key, shown->graph[i].key.empty() ? "series" : "", i);
                widgets::Tickbox& tick = lines_->add<widgets::Tickbox>(std::format("{}_tick", key), style_.tick_box, style_.tick);
                tick.placement = { { column / across, under_anchor, column / across, under_anchor }, { 0, row_top + (style_.line_height - style_.tick_size) / 2, style_.tick_size, row_top + (style_.line_height + style_.tick_size) / 2 } };
                tick.ticked = !std::ranges::contains(hidden_, shown->graph[i].key);
                series_ticks_.push_back(&tick);
                widgets::Label& name = lines_->add<widgets::Label>(key, shown->graph[i].name, font::FontRole::Small);
                name.placement = { { column / across, under_anchor, (column + 1) / across, under_anchor }, { style_.tick_size + 4, row_top, 0, row_top + style_.line_height } };
                name.style.colour = colour;
            }
            fill_graph();
            if (!fill)
                y = under + 1 + names;
        }

        // 5. The note.
        if (!shown->note.empty())
        {
            if (y > 0)
                y += style_.gap / 2;
            widgets::Label& note = lines_->add<widgets::Label>("note", shown->note, font::FontRole::Small);
            note.placement = band(0, 1, y, style_.line_height);
            note.style.colour = style_.text_colour;
            note.style.wrap = true;
            y += style_.line_height * 2;
        }

        // 6. The buttons, from the left along the bottom.
        if (!shown->buttons.empty())
        {
            f32 x = 0;
            for (usize i = 0; i < shown->buttons.size(); ++i)
            {
                const ManagementButton& b = shown->buttons[i];
                widgets::Button& button = lines_->add<widgets::Button>(!b.key.empty() ? b.key : b.icon.empty() ? std::format("button{}", i) : b.icon, style_.button, b.icon);
                button.text = b.text;
                button.text_inset = style_.button_inset;
                button.tooltip = b.help;
                button.enabled = b.enabled;
                const bool icon = b.text.empty();
                const f32 width = icon ? style_.icon_button_size : std::max(kNarrowestTextButton, static_cast<f32>(b.text.size()) * kLetterWidth + kTextButtonMargin);
                const f32 height = icon ? style_.icon_button_size : style_.button_height;
                button.placement = bottom_left(x, 0, width, height);
                x += width + style_.gap / 2;
                buttons_.push_back(&button);
                button_choices_.push_back(b.choices);
            }
            if (choosing && *choosing < buttons_.size() && !button_choices_[*choosing].empty() && buttons_[*choosing]->enabled)
                open_choices(*choosing);
        }

        // 7. The table. The lines' widget covers the whole page so its buttons can sit at the bottom; the table goes over the
        // rest.
        lines_->placement = fill();
        const bool has_table = !shown->columns.empty();
        table_->visible = has_table;
        if (!has_table)
        {
            shown_row_.reset();
            return;
        }
        if (y > 0)
            y += style_.gap;
        table_->placement = { { 0, 0, 1, 1 }, { 0, y, 0, -bottom } };
        const auto selected = picked_row();
        table_->columns = shown->columns;
        table_->rows = shown->rows;
        page_sort_ = shown->sort ? std::optional(ColumnSort { *shown->sort, shown->sort_descending }) : std::nullopt;
        sort_rows();
        table_->select(std::nullopt);
        if (selected)
        {
            const auto found = std::ranges::find(table_->rows, *selected, &widgets::TableRow::id);
            if (found != table_->rows.end())
                table_->select(static_cast<usize>(found - table_->rows.begin()));
        }
        shown_row_ = picked_row();
    }

    std::optional<i32> ManagementWindow::control_value(i32 id) const
    {
        for (const Control& c : controls_)
        {
            if (c.control.id != id)
                continue;
            if (const auto* n = dynamic_cast<const widgets::Spinner*>(c.widget))
                return n->value();
            if (const auto* b = dynamic_cast<const widgets::Slider*>(c.widget))
                return static_cast<i32>(std::lround(b->value()));
        }
        return std::nullopt;
    }

    std::optional<usize> ManagementWindow::picked_row() const
    {
        return table_->visible && table_->selected() ? std::optional(table_->rows.at(*table_->selected()).id) : std::nullopt;
    }

    void ManagementWindow::open_choices(usize i)
    {
        close_choices();
        // Our own layout: a row of small buttons after the button, level with its middle.
        const Rect at = buttons_[i]->placement.offsets;
        const f32 middle = (at.y0 + at.y1) / 2;
        f32 x = at.x1 + style_.gap / 2;
        for (usize j = 0; j < button_choices_[i].size(); ++j)
        {
            const info::InfoChoice& c = button_choices_[i][j];
            widgets::Button& b = lines_->add<widgets::Button>(c.icon.empty() ? std::format("choice{}", j) : c.icon, std::string { }, c.icon);
            b.tooltip = c.help;
            b.enabled = c.enabled;
            b.icon_scale = info::info_panel::kChoiceIconScale;
            b.placement = { { 0, 1, 0, 1 }, { x, middle - info::info_panel::kChoiceSize / 2, x + info::info_panel::kChoiceSize, middle + info::info_panel::kChoiceSize / 2 } };
            x += info::info_panel::kChoiceSize + style_.gap / 2;
            choices_.push_back(&b);
        }
        choosing_ = i;
    }

    void ManagementWindow::fill_graph()
    {
        if (plot_ == nullptr)
            return;
        plot_->series.clear();
        const info::InfoSeries* focus = nullptr;
        for (usize i = 0; i < graph_.size(); ++i)
        {
            const info::InfoSeries& s = graph_[i];
            if (std::ranges::contains(hidden_, s.key))
                continue;
            const Color colour = style_.series_colours.empty() ? style_.text_colour : style_.series_colours[i % style_.series_colours.size()];
            plot_->series.push_back({ .values = s.values, .colour = colour, .full = s.full, .centred = s.centred });
            if (focus == nullptr || s.key == focus_)
                focus = &s;
        }
        for (usize k = 0; k < axis_.size(); ++k)
            if (axis_[k] != nullptr)
                axis_[k]->text = focus != nullptr && k < focus->axis.size() ? focus->axis[k] : std::u16string { };
    }

    void ManagementWindow::span_graph()
    {
        for (const widgets::Label* word : marks_)
            (void)lines_->remove(word);
        marks_.clear();
        if (plot_ == nullptr)
            return;
        // shortcut: zoomed in, each series keeps the scale of all its samples; fit it to those in sight if small
        // changes get lost.
        plot_->slots = graph_span_ && graph_slots_ > 0 ? std::min(*graph_span_, graph_slots_) : graph_slots_;
        for (usize i = 0; i < ranges_.size(); ++i)
        {
            const usize slots = graph_ranges_[i].slots;
            ranges_[i]->kept_down = slots == 0 ? !graph_span_ : graph_span_ == slots;
        }
        const usize span = plot_->span();
        const auto fits = [&](const info::InfoTick& t) { return !t.label.empty() && t.back + 1 <= static_cast<f32>(span); };
        const auto named = static_cast<usize>(std::ranges::count_if(graph_ticks_, fits));
        const usize every = std::max<usize>(1, (named + kMostMarkWords - 1) / kMostMarkWords);
        usize seen = 0;
        for (usize k = 0; k < graph_ticks_.size(); ++k)
        {
            const info::InfoTick& t = graph_ticks_[k];
            if (!fits(t) || seen++ % every != 0)
                continue;
            // Across the plot, which starts axis_width in from the page's left.
            const f32 across = widgets::plot_x(t.back, span, 1);
            const f32 x = style_.axis_width * (1 - across);
            widgets::Label& word = lines_->add<widgets::Label>(std::format("mark{}", k), t.label, font::FontRole::Tiny);
            const auto [anchor, top] = marks_top_;
            word.placement = { { across, anchor, across, anchor }, { x - kMarkWordWidth / 2, top, x + kMarkWordWidth / 2, top + style_.line_height } };
            word.style.colour = style_.text_colour;
            word.style.horizontal = Align::Centre;
            marks_.push_back(&word);
        }
    }

    void ManagementWindow::close_choices()
    {
        for (const widgets::Button* b : choices_)
            (void)lines_->remove(b);
        choices_.clear();
        choosing_.reset();
    }

    void ManagementWindow::sort_rows()
    {
        const auto sort = tab_ < sorts_.size() && sorts_[tab_] ? sorts_[tab_] : page_sort_;
        if (!sort || sort->column >= table_->columns.size())
        {
            table_->sorted_by.reset();
            return;
        }
        widgets::sort_table_rows(&table_->rows, sort->column, sort->highest_first);
        table_->sorted_by = sort->column;
        table_->descending = sort->highest_first;
    }

    void ManagementWindow::update(const UpdateContext& context)
    {
        widgets::Window::update(context);
        page_age_ += context.elapsed;
        for (usize i = 0; i < tabs_.size(); ++i)
        {
            if (!tabs_[i]->take_click())
                continue;
            if (i != tab_)
            {
                open_tab(i);
                tab_now_ = i;
                table_->bar().position = 0;
                table_->select(std::nullopt);
            }
            tabs_[i]->on = true; // Pressing the open tab leaves it open
        }
        for (usize i = 0; i < series_ticks_.size() && i < graph_.size(); ++i)
        {
            if (!series_ticks_[i]->take_change())
                continue;
            const std::string& key = graph_[i].key;
            std::erase(hidden_, key);
            if (series_ticks_[i]->ticked)
                focus_ = key;
            else
                hidden_.push_back(key);
            fill_graph();
        }
        for (usize i = 0; i < ranges_.size(); ++i)
        {
            if (!ranges_[i]->take_click())
                continue;
            const usize slots = graph_ranges_[i].slots;
            graph_span_ = slots == 0 || slots >= graph_slots_ ? std::nullopt : std::optional(slots);
            span_graph();
            break;
        }
        if (const auto zoomed = plot_ != nullptr ? plot_->take_zoom() : std::nullopt)
        {
            graph_span_ = *zoomed >= graph_slots_ ? std::nullopt : zoomed;
            span_graph();
        }
        // The readout of the week under the pointer: when it was, and each series shown then.
        if (plot_ != nullptr)
        {
            std::u16string readout;
            if (const auto back = plot_->pointed())
            {
                if (*back < graph_when_.size())
                    readout = graph_when_[*back];
                for (const info::InfoSeries& s : graph_)
                {
                    if (std::ranges::contains(hidden_, s.key) || *back >= s.readings.size())
                        continue;
                    if (!readout.empty())
                        readout += u'\n';
                    readout += s.name + u": " + s.readings[s.readings.size() - 1 - *back];
                }
            }
            plot_->tooltip = std::move(readout);
        }
        for (usize j = 0; j < choices_.size(); ++j)
        {
            if (choices_[j]->take_click() && choosing_)
            {
                choice_now_ = ButtonChoice { *choosing_, j };
                close_choices();
                break;
            }
        }
        for (usize i = 0; i < buttons_.size(); ++i)
        {
            if (!buttons_[i]->take_click())
                continue;
            if (button_choices_[i].empty())
                button_now_ = i;
            else if (choosing_ == i)
                close_choices();
            else
                open_choices(i);
        }
        if (const auto column = table_->take_sort())
        {
            const auto now = table_->sorted_by;
            const bool flip = now == column;
            const ColumnSort sort { *column, flip ? !table_->descending : false };
            if (tab_ < sorts_.size())
                sorts_[tab_] = sort;
            const auto selected = table_->selected() ? std::optional(table_->rows.at(*table_->selected()).id) : std::nullopt;
            sort_rows();
            if (selected)
            {
                const auto found = std::ranges::find(table_->rows, *selected, &widgets::TableRow::id);
                table_->select(found != table_->rows.end() ? std::optional(static_cast<usize>(found - table_->rows.begin())) : std::nullopt);
            }
        }
        for (const Control& c : controls_)
        {
            if (auto* n = dynamic_cast<widgets::Spinner*>(c.widget); n != nullptr && n->take_change())
                change_now_ = info::InfoChange { c.control.id, n->value(), 0, { } };
            else if (auto* b = dynamic_cast<widgets::Slider*>(c.widget); b != nullptr && b->take_change())
                change_now_ = info::InfoChange { c.control.id, static_cast<i32>(std::lround(b->value())), 0, { } };
        }
        if (table_->take_activate() && table_->selected())
            row_now_ = table_->rows.at(*table_->selected()).id;
    }

} // namespace rct3::ui::screens::management
