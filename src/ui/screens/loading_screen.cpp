// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/loading_screen.hpp"

#include "core/types.hpp"
#include "strings/unicode.hpp"
#include "ui/shape.hpp"
#include "ui/text_layout.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>

namespace rct3::ui::screens::loading_screen
{

    namespace
    {

        constexpr f32 kReference = 720; ///< The screen height the measures are for
        constexpr f32 kSmallest = 0.6f;
        constexpr f32 kLargest = 2;

        Shape plain(Rect r, f32 radius, Color top, Color bottom)
        {
            Shape s;
            s.rect = r;
            s.corners = round_corners(radius);
            s.top = top;
            s.bottom = bottom;
            return s;
        }

        void draw_line(DrawList* list, const font::Font* font, std::u16string_view text, Rect box, Color colour, Align horizontal)
        {
            if (font && !text.empty())
                draw_text(list, font, text, box, { .colour = colour, .horizontal = horizontal, .vertical = Align::Centre });
        }

        void draw_marker(DrawList* list, const Palette* p, Rect row, f32 size, f32 scale, StageState state)
        {
            const f32 y = (row.y0 + row.y1) / 2;
            const Rect disc { row.x0, y - size / 2, row.x0 + size, y + size / 2 };
            Shape s = plain(disc, size / 2, p->progress_edge, p->progress_edge);
            switch (state)
            {
                case StageState::Done:
                    break;
                case StageState::Current:
                {
                    // A ring with a dot in it.
                    Shape ring = s;
                    ring.ring = std::max(1.5f * scale, 1.0f);
                    list->shape(&ring);
                    const f32 dot = size / 4;
                    s = plain({ disc.x0 + dot, disc.y0 + dot, disc.x1 - dot, disc.y1 - dot }, size / 4, p->progress_edge, p->progress_edge);
                    break;
                }
                case StageState::Waiting:
                    s.top = s.bottom = p->text_faint;
                    s.ring = std::max(1.0f * scale, 1.0f);
                    break;
            }
            list->shape(&s);
        }

    } // namespace

    Layout layout_for(Rect screen, const Parts* parts, const Measures* m)
    {
        Layout l;
        l.scale = std::clamp(screen.height() / kReference, kSmallest, kLargest);
        const f32 s = l.scale;
        const f32 width = std::max(0.0f, std::min(m->column * s, screen.width() - 2 * m->margin * s));
        const f32 x0 = std::round((screen.x0 + screen.x1 - width) / 2);
        const f32 x1 = x0 + width;

        // The logo fits the column and its height cap without changing shape.
        f32 logo_w = 0;
        f32 logo_h = 0;
        if (parts->logo_width > 0 && parts->logo_height > 0)
        {
            const f32 fit = std::min(width / parts->logo_width, m->logo_height * s / parts->logo_height);
            logo_w = std::round(parts->logo_width * fit);
            logo_h = std::round(parts->logo_height * fit);
        }

        // Heights of the parts shown, top to bottom, with a gap between each two.
        const f32 heading = parts->heading ? std::round(m->heading_height * s) : 0;
        const f32 bar = parts->bar ? std::round(m->bar_height * s) : 0;
        l.row = std::round(m->row_height * s);
        const f32 stages = static_cast<f32>(parts->stages) * l.row;
        const f32 detail = static_cast<f32>(parts->detail_lines) * std::round(m->detail_height * s);
        const f32 gap = std::round(m->gap * s);
        f32 total = 0;
        i32 shown = 0;
        for (const f32 h : { logo_h, heading, bar, stages, detail })
        {
            if (h > 0)
            {
                total += h;
                ++shown;
            }
        }
        total += gap * static_cast<f32>(std::max(shown - 1, 0));

        f32 y = std::round((screen.y0 + screen.y1 - total) / 2);
        const auto next = [&](f32 h) {
            if (h <= 0)
                return Rect { };
            const Rect r { x0, y, x1, y + h };
            y += h + gap;
            return r;
        };
        const Rect logo_row = next(logo_h);
        if (!logo_row.empty())
        {
            const f32 lx = std::round((x0 + x1 - logo_w) / 2);
            l.logo = { lx, logo_row.y0, lx + logo_w, logo_row.y1 };
        }
        l.heading = next(heading);
        l.bar = next(bar);
        l.stages = next(stages);
        l.detail = next(detail);

        // The split runs through the logo's middle, else the screen's.
        const f32 split = std::round(l.logo.empty() ? (screen.y0 + screen.y1) / 2 : (l.logo.y0 + l.logo.y1) / 2);
        l.dark = { screen.x0, screen.y0, screen.x1, split };
        l.light = { screen.x0, split, screen.x1, screen.y1 };
        if (!l.logo.empty())
            l.band = { screen.x0, l.logo.y0, screen.x1, l.logo.y1 };
        const f32 line_bottom = (l.band.empty() ? split : l.band.y0) - std::round(m->line_above * s);
        l.line = { screen.x0, line_bottom - std::max(1.0f, std::round(m->line_height * s)), screen.x1, line_bottom };
        return l;
    }

    Rect bar_fill(Rect bar, f32 progress)
    {
        const f32 p = std::clamp(progress, 0.0f, 1.0f);
        if (p <= 0 || bar.empty())
            return { };
        const f32 reach = std::max(bar.width() * p, bar.height());
        return { bar.x0, bar.y0, std::min(bar.x0 + reach, bar.x1), bar.y1 };
    }

    f32 stage_progress(usize done, usize total)
    {
        if (total == 0)
            return 1;
        return static_cast<f32>(std::min(done, total)) / static_cast<f32>(total);
    }

    std::u16string percent_text(f32 progress)
    {
        using units::kPercent;
        return strings::to_utf16(std::format("{}%", std::lround(std::clamp(progress, 0.0f, 1.0f) * kPercent)));
    }

    void draw(DrawList* list, Rect screen, const Look* look, const Content* content)
    {
        const bool heading = look->heading_font && (!content->heading.empty() || content->progress);
        const usize stages = look->stage_font ? content->stages.size() : 0;
        const usize detail_lines = look->detail_font ? static_cast<usize>(!content->detail.empty()) + static_cast<usize>(!content->warning.empty()) : 0;
        const Parts parts {
            .logo_width = look->logo ? look->logo->width : 0,
            .logo_height = look->logo ? look->logo->height : 0,
            .heading = heading,
            .bar = content->progress.has_value(),
            .stages = stages,
            .detail_lines = detail_lines,
        };
        const Layout l = layout_for(screen, &parts, look->measures);
        const Palette* p = look->palette;

        list->fill(l.dark, p->backdrop);
        list->fill(l.light, p->line);
        list->fill(l.band, p->paper);
        list->fill(l.line, p->line);
        if (look->logo && !l.logo.empty())
            list->image(l.logo, look->logo->texture, { 0, 0, 1, 1 });

        if (heading)
        {
            draw_line(list, look->heading_font, content->heading, l.heading, p->text, Align::Start);
            if (content->progress)
                draw_line(list, look->heading_font, percent_text(*content->progress), l.heading, p->text, Align::End);
        }

        if (content->progress && !l.bar.empty())
        {
            const f32 round = l.bar.height() / 2;
            Shape track = plain(l.bar, round, p->progress_track, p->progress_track);
            track.outline = p->progress_edge;
            track.outline_width = std::max(1.0f, std::floor(l.scale));
            list->shape(&track);
            const Rect fill = bar_fill(l.bar, *content->progress);
            if (!fill.empty())
            {
                Shape filled = plain(fill, round, p->progress_fill, p->progress_fill);
                filled.outline = p->progress_edge;
                filled.outline_width = track.outline_width;
                list->shape(&filled);
            }
        }

        const f32 marker = std::round(look->measures->marker * l.scale);
        for (usize i = 0; i < stages; ++i)
        {
            const Stage& stage = content->stages[i];
            const f32 y = l.stages.y0 + static_cast<f32>(i) * l.row;
            const Rect row { l.stages.x0, y, l.stages.x1, y + l.row };
            draw_marker(list, p, row, marker, l.scale, stage.state);
            const Rect text { row.x0 + marker * 2, row.y0, row.x1, row.y1 };
            draw_line(list, look->stage_font, stage.name, text, stage.state == StageState::Waiting ? p->text_faint : p->text, Align::Start);
        }

        if (detail_lines > 0)
        {
            const f32 h = l.detail.height() / static_cast<f32>(detail_lines);
            Rect line { l.detail.x0, l.detail.y0, l.detail.x1, l.detail.y0 + h };
            // Long details are cut at the column's edge.
            if (list->push_clip(l.detail))
            {
                if (!content->detail.empty())
                {
                    draw_line(list, look->detail_font, content->detail, line, p->text_faint, Align::Start);
                    line = { line.x0, line.y1, line.x1, line.y1 + h };
                }
                draw_line(list, look->detail_font, content->warning, line, p->text_warning, Align::Start);
            }
            list->pop_clip();
        }
    }

} // namespace rct3::ui::screens::loading_screen
