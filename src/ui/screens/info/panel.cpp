// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/info/panel.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "ui/shape.hpp"
#include "ui/widgets/edit_box.hpp"
#include "ui/widgets/label.hpp"
#include "ui/widgets/panel.hpp"
#include "ui/widgets/tickbox.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <numbers>

namespace rct3::ui::screens::info
{

    Point info_tab_offset(i32 slot)
    {
        const f32 degrees = info_panel::kFirstAngle + info_panel::kSlotAngle * static_cast<f32>(slot);
        const f32 a = degrees * std::numbers::pi_v<f32> / 180;
        return { std::round(info_panel::kRingRadius * std::cos(a)), std::round(-info_panel::kRingRadius * std::sin(a)) };
    }

    Point info_choice_offset(i32 slot, usize i, usize count)
    {
        const f32 degrees = info_panel::kFirstAngle + info_panel::kSlotAngle * static_cast<f32>(slot);
        f32 a = degrees * std::numbers::pi_v<f32> / 180;
        if (count == 2)
            a += i == 0 ? info_panel::kTwoChoiceSpread : -info_panel::kTwoChoiceSpread;
        else if (count == 3)
            a += info_panel::kThreeChoiceSpread * (1 - static_cast<f32>(i));
        return { std::round(info_panel::kChoiceRadius * std::cos(a)), std::round(-info_panel::kChoiceRadius * std::sin(a)) };
    }

    std::expected<void, std::string> read_info_panel(const InterfaceLayout* layout, std::string_view part, InfoPanelStyle* style)
    {
        const auto node = layout->parts.find(std::string(part));
        if (!layout->parts.is_object() || node == layout->parts.end() || !node->is_object())
            return std::unexpected(std::format("no part named {}", part));
        const auto place = node->find("place");
        if (const auto kind = node->find("kind"); kind == node->end() || *kind != "round_panel" || place == node->end() || !place->is_object())
            return std::unexpected(std::format("{}: its kind is round_panel, with a place", part));
        for (const auto& [setting, value] : node->items())
        {
            if (setting == "hide_icon" && value.is_string())
                style->hide_icon = value.get<std::string>();
            else if (setting != "about" && setting != "kind" && setting != "place")
                return std::unexpected(std::format("{}: a round_panel has no setting named {}, or it is not text", part, setting));
        }
        const auto anchor = place->find("anchor");
        if (anchor == place->end() || (*anchor != "bottom_left" && *anchor != "bottom_right"))
            return std::unexpected(std::format("{}: a round_panel's anchor is bottom_left or bottom_right", part));
        style->left = *anchor == "bottom_left";
        for (const auto& [setting, value] : place->items())
        {
            if (setting == "anchor" || setting == "about")
                continue;
            const auto measure = [&](usize i) { return value[i].is_number() && std::isfinite(value[i].get<f32>()) && value[i].get<f32>() >= 0; };
            if (setting != "offset" || !value.is_array() || value.size() != 2 || !measure(0) || !measure(1))
                return std::unexpected(std::format("{}: place takes an anchor and an offset of two measures", part));
            style->margin = { value[0].get<f32>(), value[1].get<f32>() };
        }
        return { };
    }

    InfoPanel::InfoPanel(std::string name, InfoPanelStyle style)
        : Widget(std::move(name))
        , style_(std::move(style))
    {
        // The panel spans the screen so its parts can sit by its corner; it lets the pointer through elsewhere.
        placement = fill();
        body_ = &add<Widget>("body");
        body_->clip_children = true;
        bar_ = &add<widgets::ScrollBar>("scroll", style_.menu.bar, widgets::Orientation::Vertical);
        // Over the band along the strip's top, outside the body, which cuts its lines to itself.
        title_ = &add<widgets::Label>("title", std::u16string { }, font::FontRole::Medium);
        title_->style.colour = style_.text_colour;
        title_->style.vertical = Align::Centre;
        title_->copyable = true;
        title_->selection_colour = style_.title_selection; // The band is blue, as the usual tint is
        view_text_ = &add<widgets::Label>("view_text", std::u16string { }, font::FontRole::Medium);
        view_text_->style.colour = style_.text_colour;
        view_text_->style.horizontal = Align::Centre;
        view_text_->style.vertical = Align::Centre;
        close_ = &add<widgets::Button>("close", std::string { }, style_.close_icon);
        hide_ = &add<widgets::Button>("hide", std::string { }, style_.hide_icon);
        hide_->icon_scale = 0.5f; // The arrow's picture is twice the band's room
        visible = false;
        restyle(style_);
        set_body_size(0, 0);
    }

    void InfoPanel::restyle(InfoPanelStyle style)
    {
        style_ = std::move(style);
        close_->icon = style_.close_icon;
        hide_->icon = style_.hide_icon;
        const f32 close_bottom = info_panel::kCloseBottom + style_.raise;
        close_->placement = style_.left ? bottom_left(info_panel::kCloseRight, close_bottom, info_panel::kCloseSize, info_panel::kCloseSize) : bottom_right(info_panel::kCloseRight, close_bottom, info_panel::kCloseSize, info_panel::kCloseSize);
        set_body_size(body_width_, body_height_);
    }

    void InfoPanel::show(std::vector<InfoTab> tabs, usize picked)
    {
        close_choices();
        close_palette();
        paints_.clear();
        paint_colours_.clear();
        for (const widgets::Button* b : tabs_)
            (void)remove(b);
        tabs_.clear();
        slots_.clear();
        tab_choices_.clear();
        actions_.clear();
        for (usize i = 0; i < tabs.size(); ++i)
        {
            widgets::PaintButton* paint = nullptr;
            // Named by its icon, the key its maker gave it; a paint tab by what it is.
            const std::string tab_name = tabs[i].icon.empty() ? std::format("paint{}", i) : tabs[i].icon;
            if (!tabs[i].paints.empty())
            {
                widgets::PaintButtonStyle look = style_.paint;
                look.face = style_.tab_face;
                paint = &add<widgets::PaintButton>(tab_name, std::move(look), std::move(tabs[i].paints));
            }
            widgets::Button& b = paint != nullptr ? *paint : add<widgets::Button>(tab_name, style_.tab_face, std::move(tabs[i].icon));
            paints_.push_back(paint);
            paint_colours_.push_back(tabs[i].colours);
            b.tooltip = std::move(tabs[i].help);
            b.toggle = tabs[i].choices.empty() && !tabs[i].action && paint == nullptr;
            b.swell = { (info_panel::kTabGrown - info_panel::kTabSize) / 2 };
            b.icon_scale = info_panel::kTabSize / info_panel::kIconSize;
            tabs_.push_back(&b);
            slots_.push_back(tabs[i].slot);
            tab_choices_.push_back(std::move(tabs[i].choices));
            actions_.push_back(tabs[i].action);
        }
        // Shown again as the park runs, the same page keeps where it was scrolled to.
        if (!visible || picked != picked_)
            bar_->position = 0;
        picked_ = picked;
        mark_picked();
        visible = true;
        closed_ = false;
        place();
    }

    void InfoPanel::hide()
    {
        close_choices();
        close_palette();
        visible = false;
    }

    void InfoPanel::open_choices(usize tab)
    {
        close_choices();
        const std::vector<InfoChoice>& list = tab_choices_[tab];
        for (usize i = 0; i < list.size(); ++i)
        {
            widgets::Button& b = add<widgets::Button>(list[i].icon.empty() ? std::format("choice{}", i) : list[i].icon, std::string { }, list[i].icon);
            b.tooltip = list[i].help;
            b.enabled = list[i].enabled;
            b.icon_scale = info_panel::kChoiceIconScale;
            choices_.push_back(&b);
        }
        choosing_ = tab;
        place();
    }

    void InfoPanel::close_choices()
    {
        for (const widgets::Button* b : choices_)
            (void)remove(b);
        choices_.clear();
        choosing_.reset();
    }

    void InfoPanel::open_palette(usize tab, usize pot)
    {
        close_palette();
        widgets::PaintButton& pots = *paints_[tab];
        const usize count = paint_colours_.at(tab) > 0 ? paint_colours_.at(tab) : style_.palette_count;
        palette_ = &add<widgets::ColourPalette>("palette", style_.palette, count, style_.palette_columns, pots.colours.at(pot));
        pots.held = pot;
        painting_ = tab;
        painting_pot_ = pot;
        place();
    }

    void InfoPanel::close_palette()
    {
        if (palette_ != nullptr)
            (void)remove(palette_);
        palette_ = nullptr;
        if (painting_ && *painting_ < paints_.size() && paints_[*painting_] != nullptr)
            paints_[*painting_]->held.reset();
        if (painting_page_ && *painting_page_ < controls_.size())
            static_cast<widgets::PaintButton*>(controls_[*painting_page_].widget)->held.reset();
        painting_.reset();
        painting_page_.reset();
    }

    void InfoPanel::open_page_palette(usize control, usize pot)
    {
        close_palette();
        close_choices();
        auto& pots = *static_cast<widgets::PaintButton*>(controls_[control].widget);
        palette_ = &add<widgets::ColourPalette>("palette", style_.palette, style_.palette_count, style_.palette_columns, pots.colours.at(pot));
        pots.held = pot;
        painting_page_ = control;
        painting_pot_ = pot;
        place();
    }

    void InfoPanel::set_body_size(f32 width, f32 height)
    {
        body_width_ = width;
        body_height_ = height;
        place();
    }

    void InfoPanel::mark_graph(std::optional<f32> now)
    {
        if (auto plot = body_->find_as<widgets::LinePlot>("graph"))
            plot->marker = now;
    }

    void InfoPanel::show_values(const InfoPage* page)
    {
        for (usize i = 0; i < page->lines.size(); ++i)
        {
            const InfoLine& l = page->lines[i];
            const auto value = body_->find_as<widgets::Label>(keyed_name(l.name, "value", i));
            if (!value)
                continue;
            value->text = l.value;
            if (const auto row = std::ranges::find(value_rows_, &*value, &ValueRow::value); row != value_rows_.end())
                row->fill = std::clamp(l.bar.value_or(0), 0.0f, 1.0f);
        }
        for (usize i = 0; i < page->controls.size(); ++i)
            if (const InfoControl& c = page->controls[i]; c.kind == InfoControlKind::Words)
                if (const auto label = body_->find_as<widgets::Label>(keyed_name(c.name, "label", i)))
                    label->text = c.label;
        // Placed again, for the values' and the bars' new widths.
        measured_ = false;
    }

    void InfoPanel::show_page(const InfoPage* page)
    {
        // 1. Clear the last page.
        if (painting_page_)
            close_palette();
        // A menu shown again keeps where it was scrolled to.
        const f32 scrolled = menu_ != nullptr ? menu_->scrolled() : 0;
        menu_ = nullptr;
        controls_.clear();
        while (!body_->children().empty())
            (void)body_->remove(&(*body_->children().back()));
        sections_.clear();
        section_list_ = nullptr;
        value_rows_.clear();
        value_icons_.clear();
        control_rows_.clear();
        measured_ = false;

        // 2. What the page is drawn on, and its title.
        paper_ = !page->bare && (!page->lines.empty() || !page->note.empty() || !page->stamps.empty() || !page->graph.empty() || !page->controls.empty());
        // Toggles with pictures, a task's, sit on the stripes as lines do.
        striped_ = !page->lines.empty() || std::ranges::any_of(page->controls, [](const InfoControl& c) { return c.kind == InfoControlKind::Tick && !c.icon.empty(); });
        const Color ink = paper_ ? style_.paper_text_colour : style_.text_colour;
        f32 y = 0;
        const auto line = [&](std::string name, const std::u16string& text, f32 x, f32 width, font::FontRole font) -> widgets::Label& {
            widgets::Label& l = body_->add<widgets::Label>(std::move(name), text, font);
            l.placement = top_left(x, y, width, info_panel::kLineHeight);
            l.style.colour = ink;
            return l;
        };
        title_->text = page->title;

        // 3. The heading.
        if (!page->heading.empty())
        {
            line("heading", page->heading, 0, info_panel::kPageWidth, font::FontRole::Small);
            y += info_panel::kLineHeight;
        }

        // 4. The sections: a list to pick from, or their names across the page.
        if (page->sections.size() > 1 && page->section_list)
        {
            widgets::Dropdown& d = body_->add<widgets::Dropdown>("sections", style_.dropdown);
            d.items = page->sections;
            d.select(page->section);
            d.placement = top_left(0, y, page->width > 0 ? page->width : info_panel::kPageWidth, info_panel::kControlHeight); // Across the page
            section_list_ = &d;
            y += info_panel::kControlHeight + 2;
        }
        else if (page->sections.size() > 1)
        {
            // Each as wide as its share of the letters, so long names keep their room.
            usize letters = 0;
            for (const std::u16string& s : page->sections)
                letters += s.size() + 1;
            f32 x = 0;
            for (usize i = 0; i < page->sections.size(); ++i)
            {
                const f32 width = std::floor(info_panel::kPageWidth * static_cast<f32>(page->sections[i].size() + 1) / static_cast<f32>(letters));
                // Plain words: the shown one stands out by its colour.
                widgets::Button& b = body_->add<widgets::Button>(std::format("section{}", i), std::string { });
                b.text = page->sections[i];
                b.font = font::FontRole::Tiny;
                if (paper_)
                    b.text_colour = i == page->section ? ink : style_.coded.band;
                else
                    b.text_colour = i == page->section ? style_.picked_section_colour : style_.section_colour;
                b.placement = top_left(x, y, width, info_panel::kSectionHeight);
                x += width;
                sections_.push_back(&b);
            }
            y += info_panel::kSectionHeight + 2;
        }

        // 5. The lines, a row each, or two half lines side by side; drawn below, some before the controls and the
        // rest after them.
        const auto lines = [&](usize from, usize to) {
            bool right = false; // Whether the row has a half line on its left, waiting for one on its right
            for (usize i = from; i < to; ++i)
            {
                const InfoLine& l = page->lines[i];
                if (l.half)
                {
                    // The right column stops short of the page's end, where the ring's tabs reach over it.
                    const f32 width = (info_panel::kPageWidth - info_panel::kRingReach) / 2 - info_panel::kPairGap;
                    const f32 x = right ? info_panel::kPageWidth - info_panel::kRingReach - width : 0;
                    // The value at the column's right edge, so a long label keeps the room a short value leaves it.
                    line(keyed_name(l.name, "label", i), l.label, x, width, font::FontRole::Small);
                    line(keyed_name(l.name, "value", i), l.value, x, width, font::FontRole::Small).style.horizontal = Align::End;
                    if (right)
                        y += info_panel::kLineHeight;
                    right = !right;
                    continue;
                }
                if (right)
                {
                    y += info_panel::kLineHeight;
                    right = false;
                }
                // A line without a value is text across the whole page, after its picture if it has one.
                const f32 label_width = l.value.empty() ? info_panel::kPageWidth : info_panel::kValueColumn;
                f32 label_left = 0;
                if (!l.icon.empty())
                {
                    body_->add<widgets::Panel>(keyed_name(l.name, "icon", i), l.icon).placement = top_left(0, y + (info_panel::kLineHeight - info_panel::kLineIcon) / 2, info_panel::kLineIcon, info_panel::kLineIcon);
                    label_left = info_panel::kLineIcon + info_panel::kLineIconGap;
                }
                widgets::Label& label = line(keyed_name(l.name, "label", i), l.label, label_left, label_width - label_left, font::FontRole::Small);
                // A bar goes under its value, so it is made first; place_page puts it where the value goes.
                widgets::Panel* bar = l.bar ? &body_->add<widgets::Panel>(keyed_name(l.name, "bar", i), std::string { }) : nullptr;
                widgets::Panel* filled = l.bar ? &body_->add<widgets::Panel>(keyed_name(l.name, "filled", i), std::string { }) : nullptr;
                if (bar != nullptr)
                {
                    bar->colour = style_.bar_back;
                    filled->colour = l.bar_colour;
                    bar->placement = top_left(0, y + 1, info_panel::kBarWidth, info_panel::kLineHeight - 2);
                    filled->placement = bar->placement;
                }
                if (!l.value_icon.empty())
                {
                    widgets::Panel& face = body_->add<widgets::Panel>(keyed_name(l.name, "value_icon", i), l.value_icon);
                    face.placement = top_left(info_panel::kValueColumn, y + (info_panel::kLineHeight - info_panel::kLineIcon) / 2, info_panel::kLineIcon, info_panel::kLineIcon);
                    value_icons_.push_back(&face);
                }
                widgets::Label& value = line(keyed_name(l.name, "value", i), l.value, info_panel::kValueColumn, info_panel::kPageWidth - info_panel::kValueColumn, font::FontRole::Small);
                if (!l.value.empty())
                    value_rows_.push_back({ &label, &value, bar, filled, std::clamp(l.bar.value_or(0), 0.0f, 1.0f) });
                y += info_panel::kLineHeight;
            }
            if (right)
                y += info_panel::kLineHeight;
            if (!page->note.empty() && to == page->lines.size())
            {
                line("note", page->note, 0, info_panel::kPageWidth, font::FontRole::Small);
                y += info_panel::kLineHeight;
            }
        };

        // 6. A passport's stamps, each where it fell on the page, across the page clear of the ring's tabs.
        if (!page->stamps.empty())
        {
            const f32 across = info_panel::kPageWidth - info_panel::kRingReach - info_panel::kStampSize;
            const f32 down = info_panel::kStampPage - info_panel::kStampSize;
            for (usize i = 0; i < page->stamps.size(); ++i)
            {
                const InfoStamp& s = page->stamps[i];
                widgets::Panel& stamp = body_->add<widgets::Panel>(std::format("{}_{}", style_.stamp, i), style_.stamp);
                stamp.tint = s.colour;
                stamp.placement = top_left(std::clamp(s.x, 0.0f, 1.0f) * across, y + std::clamp(s.y, 0.0f, 1.0f) * down, info_panel::kStampSize, info_panel::kStampSize);
            }
            y += info_panel::kStampPage;
        }

        // 7. The lines before the controls.
        const usize split = std::min(page->controls_after.value_or(page->lines.size()), page->lines.size());
        lines(0, split);

        // 8. The graph.
        if (!page->graph.empty())
        {
            widgets::LinePlot& plot = body_->add<widgets::LinePlot>("graph");
            const f32 left = page->graph_axis.empty() ? 0 : info_panel::kAxisWidth;
            const f32 plot_width = info_panel::kPageWidth - left - (page->graph_axis.empty() ? 0 : info_panel::kRingReach);
            const f32 plot_height = page->graph_axis.empty() ? info_panel::kPlotHeight : info_panel::kAxisPlotHeight;
            const bool timed = std::ranges::any_of(page->graph_ticks, [](const InfoTick& t) { return !t.label.empty(); });
            if (timed)
                y += info_panel::kLineHeight; // The times go over the plot, as the game has them
            else if (!page->graph_axis.empty())
                y += info_panel::kLineHeight / 2; // Room for the top number's upper half
            plot.placement = top_left(left, y, plot_width, plot_height);
            for (usize i = 0; i < page->graph_axis.size(); ++i)
            {
                // Each number centred on its height up the plot.
                const f32 at = page->graph_axis.size() > 1 ? plot_height * static_cast<f32>(i) / static_cast<f32>(page->graph_axis.size() - 1) : 0;
                widgets::Label& n = line(std::format("axis{}", i), page->graph_axis[i], 0, left - info_panel::kPairGap, font::FontRole::Tiny);
                n.placement = top_left(0, y + at - info_panel::kLineHeight / 2, left - info_panel::kPairGap, info_panel::kLineHeight);
                n.style.horizontal = Align::End;
                n.style.vertical = Align::Centre;
            }
            plot.marker = page->graph_now;
            // Across the longest series, shown or not, so the marks stay put as series are ticked.
            for (const InfoSeries& series : page->graph)
                plot.slots = std::max(plot.slots, series.values.size());
            // The marks along the bottom, their words over the plot, centred on them.
            for (usize i = 0; i < page->graph_ticks.size(); ++i)
            {
                const InfoTick& t = page->graph_ticks[i];
                plot.ticks.push_back({ t.back, !t.label.empty() });
                if (t.label.empty())
                    continue;
                // Kept inside the plot, clear of the numbers up its left.
                constexpr f32 kWordWidth = 40;
                const f32 x = left + std::clamp(widgets::plot_x(t.back, plot.span(), plot_width), kWordWidth / 2, plot_width - kWordWidth / 2);
                widgets::Label& word = line(std::format("mark{}", i), t.label, 0, 0, font::FontRole::Tiny);
                word.placement = top_left(x - kWordWidth / 2, y - info_panel::kLineHeight, kWordWidth, info_panel::kLineHeight);
                word.style.horizontal = Align::Centre;
                word.style.vertical = Align::End;
            }
            const f32 width = std::floor(info_panel::kPageWidth / static_cast<f32>(page->graph.size()));
            y += plot_height + 1;
            for (usize i = 0; i < page->graph.size(); ++i)
            {
                const Color colour = series_colour(i);
                if (page->graph[i].shown)
                    plot.series.push_back({ .values = page->graph[i].values, .colour = colour, .full = page->graph[i].full, .centred = page->graph[i].centred });
                if (!page->graph_axis.empty())
                    continue;
                widgets::Label& name = body_->add<widgets::Label>(keyed_name(page->graph[i].key, page->graph[i].key.empty() ? "series" : "", i), page->graph[i].name, font::FontRole::Small);
                name.placement = top_left(width * static_cast<f32>(i), y, width, info_panel::kLineHeight);
                name.style.colour = colour;
            }
            if (page->graph_axis.empty())
                y += info_panel::kLineHeight;
            else
                y += info_panel::kLineHeight / 2; // Room for the lowest number's lower half
        }

        // 9. The controls go in rows under the rest, down the page's left or, for those that ask, down its right half.
        std::array<f32, 2> bottom { y, y };
        for (usize i = 0; i < page->controls.size(); ++i)
        {
            // 1. Its row, and its label.
            const InfoControl& c = page->controls[i];
            const auto column = static_cast<usize>(std::clamp(c.column, 0, 1));
            const bool big = c.kind == InfoControlKind::Paint || !c.icon.empty();
            const bool toggle = c.kind == InfoControlKind::Tick && !c.icon.empty();
            // A toggle's row and a number shown in words take a stripe each, with no gap after.
            const bool striped = toggle || !c.shown.empty();
            // A picture button given a width is that square.
            const bool square = c.kind == InfoControlKind::Button && !c.icon.empty() && c.width > 0;
            const f32 height = striped ? info_panel::kLineHeight : square ? c.width : big ? info_panel::kPaintSize : info_panel::kControlHeight;
            const bool joins = c.beside && !control_rows_.empty() && control_rows_.back().column == column;
            const f32 top = joins ? control_rows_.back().y : bottom[column];
            bottom[column] = std::max(joins ? bottom[column] : top, top + height + (striped ? 0 : 1));
            widgets::Label& label = line(keyed_name(c.name, "label", i), c.label, 0, 0, font::FontRole::Small);
            label.style.vertical = Align::Centre;
            if (c.colour)
                label.style.colour = *c.colour;
            if (c.series)
                label.style.colour = series_colour(*c.series);

            // 2. Its widget, by kind.
            const std::string name = keyed_name(c.name, c.name.empty() ? "control" : "", i);
            Widget* w = nullptr;
            switch (c.kind)
            {
                case InfoControlKind::Number:
                {
                    widgets::Spinner& n = body_->add<widgets::Spinner>(name, style_.spinner);
                    n.minimum = c.minimum;
                    n.maximum = c.maximum;
                    n.step = c.step;
                    n.decimals = c.decimals;
                    n.unit = c.text;
                    n.set_value(c.value);
                    n.field().visible = c.shown.empty();
                    w = &n;
                    break;
                }
                case InfoControlKind::Choice:
                {
                    widgets::Dropdown& d = body_->add<widgets::Dropdown>(name, style_.dropdown);
                    d.items = c.items;
                    d.select(c.value >= 0 ? std::optional<usize>(static_cast<usize>(c.value)) : std::nullopt);
                    w = &d;
                    break;
                }
                case InfoControlKind::Tick:
                {
                    if (toggle)
                    {
                        widgets::Button& b = body_->add<widgets::Button>(name, c.icon);
                        b.toggle = true;
                        b.on = c.value != 0;
                        w = &b;
                        break;
                    }
                    widgets::Tickbox& t = body_->add<widgets::Tickbox>(name, style_.tick_box, style_.tick);
                    t.ticked = c.value != 0;
                    w = &t;
                    break;
                }
                case InfoControlKind::Button:
                {
                    // An icon sits on a bubble, as the tabs' do, unless flat.
                    widgets::Button& b = body_->add<widgets::Button>(name, c.icon.empty() ? style_.button : c.flat ? std::string() : style_.tab_face, c.icon);
                    b.text = c.text;
                    b.font = font::FontRole::Small;
                    // Fitted, as a look's picture (a fence's, a door's) may be bigger than the icons'.
                    b.icon_fit = c.width > 0 ? c.width : info_panel::kPaintSize;
                    b.kept_down = c.value != 0;
                    if (c.flat && !b.kept_down)
                        b.icon_colour = info_panel::kUnheldPicture;
                    w = &b;
                    break;
                }
                case InfoControlKind::Text:
                {
                    widgets::EditBox& e = body_->add<widgets::EditBox>(name, c.text);
                    e.skin = style_.spinner.field;
                    e.focused_skin = style_.spinner.field_focused;
                    e.max_length = static_cast<usize>(std::max(c.maximum, 0));
                    w = &e;
                    break;
                }
                case InfoControlKind::Paint:
                {
                    widgets::PaintButtonStyle look = style_.paint;
                    look.face = style_.tab_face;
                    w = &body_->add<widgets::PaintButton>(name, std::move(look), c.paints);
                    break;
                }
                case InfoControlKind::Words:
                    break;
                case InfoControlKind::Bar:
                {
                    widgets::Slider& b = body_->add<widgets::Slider>(name, style_.bar);
                    b.minimum = static_cast<f32>(c.minimum);
                    b.maximum = static_cast<f32>(c.maximum);
                    b.step = static_cast<f32>(c.step);
                    b.set_value(static_cast<f32>(c.value));
                    w = &b;
                    break;
                }
            }

            // 3. Whether it can be used, the number it shows in words, and kept.
            if (w != nullptr)
            {
                w->enabled = c.enabled;
                w->tooltip = c.help;
            }
            if (!c.enabled)
                label.style.colour.a /= 2;
            widgets::Label* shown = nullptr;
            if (!c.shown.empty())
            {
                shown = &line(keyed_name(c.name, "value", i), c.shown, 0, 0, font::FontRole::Small);
                shown->style.vertical = Align::Centre;
            }
            controls_.push_back({ .control = c, .widget = w });
            control_rows_.push_back({ &label, column, top, height, shown });
        }
        y = std::max(bottom[0], bottom[1]);

        // 10. The lines after the controls.
        if (split < page->lines.size())
            lines(split, page->lines.size());

        // 11. A stall's menu.
        if (page->menu)
        {
            menu_ = &body_->add<StallMenu>("StallMenu", style_.menu, *page->menu);
            menu_->placement = top_left(0, y, page->width > 0 ? page->width : info_panel::kPageWidth, page->menu_height);
            menu_->scroll_to(scrolled);
            y += page->menu_height;
            // Its pots open the colours as the page's own do.
            for (const auto& [line, pot] : menu_->pots())
            {
                InfoControl c;
                c.id = page->menu->ids[std::to_underlying(MenuAction::Colour)] + static_cast<i32>(line);
                c.kind = InfoControlKind::Paint;
                c.paints = pot->colours;
                controls_.push_back({ .control = std::move(c), .widget = pot });
            }
        }

        // 12. The page's size and scroll. Shown again, as it is as the park runs, the page stays where it was
        // scrolled to while it still reaches.
        page_width_ = page->width > 0 ? page->width : info_panel::kPageWidth;
        bar_->content = y;
        bar_->visible = info_panel::kBodyView;
        bar_->clamp();
        static_cast<Widget&>(*bar_).visible = bar_->range() > 0; // Its length, `visible`, hides the widget's
        scroll_ = 0;
        scroll_by(bar_->position);
        place_page(std::nullopt);
        // An empty page has no strip.
        set_body_size(y > 0 ? page_width_ : 0, y);
    }

    void InfoPanel::place_page(std::optional<const font::Font&> font)
    {
        const f32 gap = info_panel::kPairGap;
        // shortcut: without the fonts a label is guessed at 6 units a letter; they are measured on the next update.
        const auto needs = [&](const std::u16string& text) { return text.empty() ? 0.0f : (font ? std::ceil(text_width(&*font, text)) : 6.0f * static_cast<f32>(text.size())) + 2 * gap; };
        const bool halves = std::ranges::any_of(control_rows_, [](const ControlRow& r) { return r.column == 1; });
        // The ring's tabs reach over the page's right end, or its left one turned the other way, and the scroll bar,
        // when shown, sits before the right end.
        const f32 start = style_.left ? info_panel::kRingReach : 0.0f;
        const f32 end = page_width_ - (style_.left ? 0.0f : info_panel::kRingReach) - (static_cast<const Widget&>(*bar_).visible ? bar_->style().thickness + 2 * info_panel::kScrollGap : 0);
        const std::array<std::pair<f32, f32>, 2> spans { { { start, halves ? (start + end) / 2 - gap : end }, { (start + end) / 2 + gap, end } } };
        const auto starts_row = [](const InfoControl& c) { return !c.beside && !c.label.empty() && c.kind != InfoControlKind::Tick && c.kind != InfoControlKind::Words; };
        // The lines' values and the controls starting their rows after a label line up clear of the widest label
        // of their column; on a page of halves the left starts no further than its labels need.
        std::array<f32, 2> aligned { halves ? 0.0f : info_panel::kValueColumn, 0.0f };
        for (const ValueRow& r : value_rows_)
            aligned[0] = std::max(aligned[0], needs(r.label->text));
        // The menu's pots, after the page's controls, are its own to place.
        for (usize i = 0; i < control_rows_.size(); ++i)
            if (starts_row(controls_[i].control))
                aligned[control_rows_[i].column] = std::max(aligned[control_rows_[i].column], needs(controls_[i].control.label));
        for (Widget* face : value_icons_)
        {
            face->placement.offsets.x0 = aligned[0];
            face->placement.offsets.x1 = aligned[0] + info_panel::kLineIcon;
        }
        for (const ValueRow& r : value_rows_)
        {
            r.label->placement.offsets.x1 = std::max(r.label->placement.offsets.x1, aligned[0]);
            r.value->placement.offsets.x0 = aligned[0];
            r.value->placement.offsets.x1 = std::max(page_width_, aligned[0]);
            if (r.bar == nullptr)
                continue;
            // The value after its bar.
            r.value->placement.offsets.x0 = aligned[0] + info_panel::kBarWidth + 2 * gap;
            r.bar->placement.offsets.x0 = aligned[0];
            r.bar->placement.offsets.x1 = aligned[0] + info_panel::kBarWidth;
            r.filled->placement.offsets.x0 = aligned[0];
            r.filled->placement.offsets.x1 = aligned[0] + std::round(info_panel::kBarWidth * r.fill);
        }
        f32 x = 0;
        f32 reach = end; // The furthest right a control's widget ends
        for (usize i = 0; i < control_rows_.size(); ++i)
        {
            const auto& [c, w] = controls_[i];
            ControlRow row = control_rows_[i];
            row.y -= scroll_;
            const auto [x0, x1] = spans[row.column];
            if (!c.beside || i == 0 || control_rows_[i - 1].column != row.column)
                x = x0;
            widgets::Label& label = *row.label;
            if (c.kind == InfoControlKind::Words)
            {
                label.placement = top_left(x, row.y, std::max(x1 - x, 0.0f), row.height);
                x = x1;
                continue;
            }
            f32 width = c.width;
            if (width <= 0)
            {
                switch (c.kind)
                {
                    case InfoControlKind::Number:
                        width = info_panel::kNumberWidth;
                        break;
                    case InfoControlKind::Tick:
                        width = info_panel::kTickSize;
                        break;
                    case InfoControlKind::Paint:
                        width = info_panel::kPaintSize * static_cast<f32>(c.paints.size());
                        break;
                    case InfoControlKind::Choice:
                        width = info_panel::kChoiceWidth;
                        break;
                    case InfoControlKind::Bar:
                        width = info_panel::kBarWidth;
                        break;
                    case InfoControlKind::Button:
                    case InfoControlKind::Text:
                    case InfoControlKind::Words:
                        width = c.icon.empty() ? x1 : info_panel::kPaintSize;
                        break;
                }
            }
            const f32 w_height = c.kind == InfoControlKind::Tick ? info_panel::kTickSize : row.height;
            if (c.kind == InfoControlKind::Tick && !c.icon.empty())
            {
                // Its words on the left, the toggle near the page's end, where it stays whether the bar shows or not.
                const f32 at = page_width_ - info_panel::kRingReach - 2 * info_panel::kScrollGap - bar_->style().thickness - info_panel::kToggleInset - info_panel::kToggleSize;
                label.placement = top_left(x, row.y, std::max(at - x, 0.0f), row.height);
                w->placement = top_left(at, row.y + (row.height - info_panel::kToggleSize) / 2, info_panel::kToggleSize, info_panel::kToggleSize);
                continue;
            }
            if (row.shown != nullptr)
            {
                // As a line: the words in the value column, the arrows after them.
                label.placement = top_left(x0, row.y, aligned[0], row.height);
                const f32 words = needs(row.shown->text);
                row.shown->placement = top_left(x0 + aligned[0], row.y, words, row.height);
                w->placement = top_left(x0 + aligned[0] + words, row.y, style_.spinner.arrow_width, row.height);
                continue;
            }
            if (c.kind == InfoControlKind::Tick)
            {
                // The box first, its label after it.
                w->placement = top_left(x, row.y + (row.height - w_height) / 2, width, w_height);
                x += width + gap;
                label.placement = top_left(x, row.y, std::max(needs(c.label), x1 - x), row.height);
                x += needs(c.label);
                continue;
            }
            label.placement = top_left(x, row.y, needs(c.label), row.height);
            x = starts_row(c) ? std::max(x0 + aligned[row.column], x + needs(c.label)) : x + needs(c.label);
            // What would run past the column keeps to it.
            if (c.icon.empty() && c.kind != InfoControlKind::Number && c.kind != InfoControlKind::Paint)
                width = std::min(width, std::max(x1 - x, 0.0f));
            w->placement = top_left(x, row.y + (row.height - w_height) / 2, width, w_height);
            x += width + gap;
            reach = std::max(reach, x - gap);
        }
        // A row wider than the page, a ride's many picture buttons say, widens the page and its strip to fit. Once
        // is enough: no control placed here grows with the page.
        constexpr f32 kRowRoom = 10; // Left clear after a widened row, so its last control doesn't touch the ring. Chosen by eye
        if (reach > end)
        {
            page_width_ += std::ceil(reach + kRowRoom - end);
            place_page(font);
            if (body_width_ > 0)
                set_body_size(page_width_, body_height_);
        }
    }

    std::optional<Widget&> InfoPanel::control(i32 id) const
    {
        const auto found = std::ranges::find_if(controls_, [&](const auto& c) { return c.control.id == id; });
        return found == controls_.end() ? std::nullopt : core::maybe(found->widget);
    }

    void InfoPanel::read_controls()
    {
        if (menu_ != nullptr)
        {
            if (auto e = menu_->take_event())
                change_now_ = InfoChange { menu_->view().ids[std::to_underlying(e->action)] + static_cast<i32>(e->index), e->value, 0, std::move(e->text) };
        }
        for (usize i = 0; i < controls_.size(); ++i)
        {
            auto& [c, w] = controls_[i];
            switch (c.kind)
            {
                case InfoControlKind::Number:
                    if (auto* n = static_cast<widgets::Spinner*>(w); n->take_change())
                        change_now_ = InfoChange { c.id, n->value(), 0, { } };
                    break;
                case InfoControlKind::Choice:
                    if (auto* d = static_cast<widgets::Dropdown*>(w); d->take_change() && d->selected())
                        change_now_ = InfoChange { c.id, static_cast<i32>(*d->selected()), 0, { } };
                    break;
                case InfoControlKind::Tick:
                    if (!c.icon.empty())
                    {
                        if (auto* b = static_cast<widgets::Button*>(w); b->take_click())
                            change_now_ = InfoChange { c.id, b->on ? 1 : 0, 0, { } };
                    }
                    else if (auto* t = static_cast<widgets::Tickbox*>(w); t->take_change())
                        change_now_ = InfoChange { c.id, t->ticked ? 1 : 0, 0, { } };
                    break;
                case InfoControlKind::Button:
                    if (static_cast<widgets::Button*>(w)->take_click())
                        change_now_ = InfoChange { c.id, 0, 0, { } };
                    break;
                case InfoControlKind::Text:
                    if (auto* e = static_cast<widgets::EditBox*>(w); e->take_commit())
                        change_now_ = InfoChange { c.id, 0, 0, e->text };
                    break;
                case InfoControlKind::Words:
                    break;
                case InfoControlKind::Bar:
                    if (auto* b = static_cast<widgets::Slider*>(w); b->take_change())
                        change_now_ = InfoChange { c.id, static_cast<i32>(std::lround(b->value())), 0, { } };
                    break;
                case InfoControlKind::Paint:
                    if (const auto pot = static_cast<widgets::PaintButton*>(w)->take_pot())
                    {
                        // Pressing the pot again puts the colours away.
                        if (painting_page_ == i)
                            close_palette();
                        else
                            open_page_palette(i, *pot);
                    }
                    break;
            }
        }
    }

    Rect InfoPanel::disc() const
    {
        const Rect r = rect();
        const f32 right = style_.left ? r.x0 + style_.margin.x + info_panel::kDisc : r.x1 - style_.margin.x;
        const f32 bottom = r.y1 - style_.margin.y - style_.raise;
        return { right - info_panel::kDisc, bottom - info_panel::kDisc, right, bottom };
    }

    Rect InfoPanel::view() const
    {
        const Rect d = disc();
        const f32 inset = (info_panel::kDisc - info_panel::kView) / 2;
        return { d.x0 + inset, d.y0 + inset, d.x1 - inset, d.y1 - inset };
    }

    Rect InfoPanel::strip() const
    {
        const f32 width = std::max(body_width_ + info_panel::kStripExtra, info_panel::kStripNarrowest);
        // Always full height, so it stands behind the whole disc however short its content.
        const f32 height = info_panel::kStripHeight;
        // Level with the disc's top, so the band along its top runs on into the disc's.
        const Rect d = disc();
        if (style_.left)
            return { d.x1 - info_panel::kStripOverlap, d.y0, d.x1 - info_panel::kStripOverlap + width, d.y0 + height };
        const f32 right = d.x0 + info_panel::kStripOverlap;
        return { right - width, d.y0, right, d.y0 + height };
    }

    void InfoPanel::show_view_text(std::u16string text)
    {
        view_text_->text = std::move(text);
    }

    void InfoPanel::place()
    {
        const Rect r = rect();
        const Rect d = disc();
        const Rect v = view();
        view_text_->placement = top_left(v.x0 - r.x0, v.y0 - r.y0, v.width(), v.height());
        const Point middle { (d.x0 + d.x1) / 2 - r.x0, (d.y0 + d.y1) / 2 - r.y0 };
        const auto tab_offset = [&](i32 slot) {
            const Point at = info_tab_offset(slot);
            return style_.left ? Point { -at.x, at.y } : at;
        };
        for (usize i = 0; i < tabs_.size(); ++i)
        {
            const Point at = tab_offset(slots_[i]);
            tabs_[i]->placement = top_left(middle.x + at.x - info_panel::kTabSize / 2, middle.y + at.y - info_panel::kTabSize / 2, info_panel::kTabSize, info_panel::kTabSize);
        }
        if (choosing_)
        {
            const Point tab = tab_offset(slots_[*choosing_]);
            for (usize i = 0; i < choices_.size(); ++i)
            {
                Point at = info_choice_offset(slots_[*choosing_], i, choices_.size());
                if (style_.left)
                    at.x = -at.x;
                choices_[i]->placement = top_left(middle.x + tab.x + at.x - info_panel::kChoiceSize / 2, middle.y + tab.y + at.y - info_panel::kChoiceSize / 2, info_panel::kChoiceSize, info_panel::kChoiceSize);
            }
        }
        if (painting_ && palette_ != nullptr)
        {
            // Above its tab, as near the tab's middle as the screen allows.
            const Point size = widgets::ColourPalette::size(&style_.palette, palette_->count(), style_.palette_columns);
            const Point tab = tab_offset(slots_[*painting_]);
            const f32 m = info_panel::kScreenMargin;
            const f32 x = std::clamp(middle.x + tab.x - size.x / 2, m, std::max(m, r.width() - m - size.x));
            const f32 y = std::clamp(middle.y + tab.y - info_panel::kTabSize / 2 - info_panel::kPaletteGap - size.y, m, std::max(m, r.height() - m - size.y));
            palette_->placement = top_left(std::round(x), std::round(y), size.x, size.y);
        }
        if (painting_page_ && palette_ != nullptr)
        {
            // Above the strip, over its pots.
            const Point size = widgets::ColourPalette::size(&style_.palette, palette_->count(), style_.palette_columns);
            const Rect pots = controls_[*painting_page_].widget->rect();
            const f32 m = info_panel::kScreenMargin;
            const f32 x = std::clamp((pots.x0 + pots.x1) / 2 - r.x0 - size.x / 2, m, std::max(m, r.width() - m - size.x));
            const f32 y = std::clamp(strip().y0 - r.y0 - info_panel::kPaletteGap - size.y, m, std::max(m, r.height() - m - size.y));
            palette_->placement = top_left(std::round(x), std::round(y), size.x, size.y);
        }
        const Rect s = strip();
        body_->placement = top_left(s.x0 - r.x0 + info_panel::kBodyLeft, s.y0 - r.y0 + info_panel::kBodyTop, body_width_, std::min(body_height_, info_panel::kStripHeight - info_panel::kBodyTop - info_panel::kBodyBottom));
        title_->placement = top_left(s.x0 - r.x0 + info_panel::kTitleLeft, s.y0 - r.y0, body_width_, std::min(style_.coded.band_height, info_panel::kBodyTop));
        const f32 hide_x = style_.left ? s.x1 - style_.coded.strip_shadow - info_panel::kHideInset - info_panel::kHideSize : s.x0 + info_panel::kHideInset;
        hide_->placement = top_left(hide_x - r.x0, s.y0 - r.y0 + (style_.coded.band_height - info_panel::kHideSize) / 2, info_panel::kHideSize, info_panel::kHideSize);
        title_->visible = body_->visible = hide_->visible = strip_shown();
        // Inside the paper's end, beside what is in sight.
        const f32 paper_end = s.x0 - r.x0 + info_panel::kBodyLeft + body_width_ - info_panel::kRingReach;
        bar_->placement = top_left(paper_end - info_panel::kScrollGap - bar_->style().thickness, s.y0 - r.y0 + info_panel::kBodyTop, bar_->style().thickness, info_panel::kBodyView);
        if (!strip_shown())
            static_cast<Widget&>(*bar_).visible = false;
    }

    void InfoPanel::scroll_by(f32 by)
    {
        for (const auto& child : body_->children())
        {
            child->placement.offsets.y0 -= by;
            child->placement.offsets.y1 -= by;
        }
        scroll_ += by;
    }

    bool InfoPanel::on_wheel(Point notches)
    {
        if (bar_->range() <= 0 || notches.y == 0)
            return false;
        bar_->scroll_by(-notches.y * info_panel::kScrollStep);
        return true;
    }

    void InfoPanel::mark_picked()
    {
        for (usize i = 0; i < tabs_.size(); ++i)
            tabs_[i]->on = i == picked_;
    }

    bool InfoPanel::covers(Point p) const
    {
        const Rect d = disc();
        const f32 dx = p.x - (d.x0 + d.x1) / 2;
        const f32 dy = p.y - (d.y0 + d.y1) / 2;
        const f32 radius = info_panel::kDisc / 2;
        return dx * dx + dy * dy <= radius * radius || (strip_shown() && contains(strip(), p));
    }

    void InfoPanel::on_press(Point p)
    {
        const Rect v = view();
        const f32 dx = p.x - (v.x0 + v.x1) / 2;
        const f32 dy = p.y - (v.y0 + v.y1) / 2;
        if (dx * dx + dy * dy > info_panel::kView * info_panel::kView / 4)
            return;
        view_double_ = since_view_press_ && *since_view_press_ < info_panel::kDoubleClick;
        since_view_press_ = view_double_ ? std::nullopt : std::optional { units::Seconds { } };
    }

    void InfoPanel::update(const UpdateContext& context)
    {
        if (since_view_press_)
            *since_view_press_ += context.elapsed;
        // The page follows its bar, moved by its arrows, its rider or the wheel.
        if (bar_->position != scroll_)
        {
            scroll_by(bar_->position - scroll_);
            place_page(std::nullopt);
            measured_ = false;
        }
        // The parts follow the screen's corner.
        place();
        if (const auto f = context.fonts && !measured_ ? context.fonts->get(font::FontRole::Small) : std::nullopt)
        {
            place_page(f);
            measured_ = true;
        }
        if (close_->take_click())
        {
            hide();
            closed_ = true;
            return;
        }
        if (hide_->take_click())
        {
            tucked_ = true;
            place();
        }
        for (usize i = 0; i < choices_.size(); ++i)
        {
            if (choices_[i]->take_click() && choosing_)
            {
                choice_now_ = TabChoice { *choosing_, i };
                close_choices();
                break;
            }
        }
        if (palette_ != nullptr && painting_page_)
        {
            if (const auto colour = palette_->take_pick())
            {
                auto& pots = *static_cast<widgets::PaintButton*>(controls_[*painting_page_].widget);
                pots.colours.at(painting_pot_) = *colour;
                change_now_ = InfoChange { controls_[*painting_page_].control.id, static_cast<i32>(*colour), painting_pot_, { } };
                close_palette();
            }
        }
        read_controls();
        if (palette_ != nullptr && painting_)
        {
            if (const auto colour = palette_->take_pick())
            {
                paint_now_ = { *painting_, painting_pot_, *colour };
                paints_[*painting_]->colours.at(painting_pot_) = *colour;
                close_palette();
            }
        }
        for (usize i = 0; i < tabs_.size(); ++i)
        {
            if (paints_[i] != nullptr)
            {
                if (const auto pot = paints_[i]->take_pot())
                {
                    close_choices();
                    // Pressing it again puts the colours away.
                    if (painting_ == i)
                        close_palette();
                    else
                        open_palette(i, *pot);
                }
                continue;
            }
            if (!tabs_[i]->take_click())
                continue;
            close_palette();
            if (std::exchange(tucked_, false))
                place();
            if (!tab_choices_[i].empty())
            {
                if (choosing_ == i)
                    close_choices();
                else
                    open_choices(i);
                continue;
            }
            close_choices();
            if (actions_[i])
                action_now_ = i;
            else if (i != picked_)
            {
                picked_ = i;
                picked_now_ = i;
                bar_->position = 0; // Another tab's page starts at its top
            }
        }
        for (usize i = 0; i < sections_.size(); ++i)
        {
            if (sections_[i]->take_click())
                section_now_ = i;
        }
        if (section_list_ != nullptr && section_list_->take_change() && section_list_->selected())
            section_now_ = *section_list_->selected();
        mark_picked();
    }

    void InfoPanel::draw(DrawContext& context) const
    {
        if (style_.look == PanelLook::Coded || style_.left)
            draw_coded(&context.list);
        else
            draw_skins(&context);
    }

    void InfoPanel::draw_coded(DrawList* list) const
    {
        const CodedInfoPanel& c = style_.coded;
        const auto shifted = [](Rect r, f32 by) { return Rect { r.x0 + by, r.y0 + by, r.x1 + by, r.y1 + by }; };
        const auto shape = [](Rect r, Corners corners, Color top, Color bottom) {
            Shape out;
            out.rect = r;
            out.corners = corners;
            out.top = top;
            out.bottom = bottom;
            return out;
        };
        const auto plain = [&](Rect r, Corners corners, Color colour) {
            const Shape filled = shape(r, corners, colour, colour);
            list->shape(&filled);
        };

        if (strip_shown())
        {
            const Rect s = strip();
            const Rect slab { s.x0, s.y0, s.x1 - c.strip_shadow, s.y1 - c.strip_shadow };
            const Corners top { c.corner, c.corner, 0, 0 };
            plain(shifted(slab, info_panel::kShadowOffset), top, c.shadow);
            plain(slab, top, c.body);
            plain({ slab.x0, slab.y0, slab.x1, slab.y0 + c.band_height }, top, c.band);
            if (paper_)
            {
                // On the right, it stops short of the ring's tabs and rounds its corner there; turned the other way, it
                // runs on under the disc.
                const f32 top = slab.y0 + c.band_height + 1;
                const f32 bottom = slab.y1 - c.paper_bottom;
                const f32 tabs = s.x0 + info_panel::kBodyLeft + body_width_ - info_panel::kRingReach;
                const Rect paper = style_.left ? Rect { slab.x0, top, slab.x1, bottom } : Rect { slab.x0, top, tabs, bottom };
                plain(paper, style_.left ? Corners { 0, 0, 0, c.paper_corner } : Corners { 0, 0, c.paper_corner, 0 }, c.paper);
                // The margin, and the box's two lines beside it and its line under the page's lines.
                const f32 m = c.paper_margin;
                const auto across = [&](f32 from, f32 width) { return style_.left ? Rect { paper.x1 - from - width, paper.y0, paper.x1 - from, paper.y1 } : Rect { paper.x0 + from, paper.y0, paper.x0 + from + width, paper.y1 }; };
                plain(across(0, m), { }, c.margin);
                const f32 box = striped_ ? std::min(s.y0 + info_panel::kBodyTop + body_height_ - scroll_, paper.y1 - 1) : paper.y1 - info_panel::kLineHeight;
                Rect inside = across(m + 4, paper.width() - m - 4);
                inside.y1 = box;
                // Every other line, the first included, short of the round corner, scrolled with the page.
                const f32 first = s.y0 + info_panel::kBodyTop;
                for (f32 y = first - std::fmod(scroll_, 2 * info_panel::kLineHeight); striped_ && y < box; y += 2 * info_panel::kLineHeight)
                {
                    const f32 y1 = std::min(y + info_panel::kLineHeight, box);
                    if (y1 <= first)
                        continue;
                    const bool corner = y1 > paper.y1 - c.paper_corner;
                    plain({ inside.x0 + (style_.left && corner ? c.paper_corner : 0), y <= first ? paper.y0 : y, inside.x1 - (!style_.left && corner ? c.paper_corner : 0), y1 }, { }, c.stripe);
                }
                for (const f32 from : { m + 1, m + 3 })
                {
                    Rect line = across(from, 1);
                    line.y1 = box;
                    plain(line, { }, c.rule);
                }
                plain(style_.left ? Rect { inside.x0 + c.paper_corner, box, inside.x1 + 3, box + 1 } : Rect { inside.x0 - 3, box, inside.x1 - c.paper_corner, box + 1 }, { }, c.rule);
            }
            else if (plain_paper_)
            {
                constexpr f32 kLead = 6; // Paper showing before the body's content
                const Rect b = body_->rect();
                const f32 top = slab.y0 + c.band_height + 1;
                const f32 bottom = slab.y1 - c.paper_bottom;
                if (style_.left)
                    plain({ b.x0 - kLead, top, slab.x1 - kLead, bottom }, { c.paper_corner, 0, 0, c.paper_corner }, c.paper);
                else
                    plain({ slab.x0 + kLead, top, b.x1 + kLead, bottom }, { 0, c.paper_corner, c.paper_corner, 0 }, c.paper);
            }
        }

        // The disc: while the strip shows, flat where it meets it with the strip's band running on into it;
        // round all over otherwise.
        const Rect d = disc();
        const f32 half = d.width() / 2;
        const bool joined = strip_shown();
        const Corners flat = !joined ? round_corners(half) : style_.left ? Corners { half, 0, 0, half } : Corners { 0, half, half, 0 };
        plain(shifted(d, info_panel::kShadowOffset), flat, c.shadow);
        plain(shifted(d, info_panel::kShadowOffset), round_corners(half), c.shadow);
        plain(d, flat, c.disc);
        if (joined)
            plain(style_.left ? Rect { d.x0 + half, d.y0, d.x1, d.y0 + c.band_height } : Rect { d.x0, d.y0, d.x0 + half, d.y0 + c.band_height }, { }, c.band);
        Shape rim = shape(d, round_corners(half), c.disc, c.disc);
        rim.ring = c.rim;
        list->shape(&rim);
        const Rect back { d.x0 + c.rim, d.y0 + c.rim, d.x1 - c.rim, d.y1 - c.rim };
        plain(back, round_corners(back.width() / 2), c.view_back);
        if (view_ != 0)
            list->disc_image(view(), view_, { 0, 0, 1, 1 });
    }

    void InfoPanel::draw_skins(DrawContext* context) const
    {
        const auto skin = [&](const std::string& name) { return name.empty() ? std::nullopt : context->skins.find(name); };
        if (strip_shown())
            skin::draw_skin(&context->list, skin(style_.strip), strip());
        const Rect d = disc();
        const Rect shade { d.x0 + info_panel::kShadowOffset, d.y0 + info_panel::kShadowOffset, d.x1 + info_panel::kShadowOffset, d.y1 + info_panel::kShadowOffset };
        skin::draw_skin(&context->list, skin(style_.shadow), shade);
        skin::draw_skin(&context->list, skin(style_.rim_shadow), shade);
        skin::draw_skin(&context->list, skin(style_.disc), d);
        if (view_ != 0)
            context->list.disc_image(view(), view_, { 0, 0, 1, 1 });
        skin::draw_skin(&context->list, skin(style_.glass), d, { 255, 255, 255, static_cast<u8>(std::lround(style_.glass_alpha * 255)) });
        skin::draw_skin(&context->list, skin(style_.rim), d);
    }

} // namespace rct3::ui::screens::info
