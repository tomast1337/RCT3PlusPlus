// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/loading_screen.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "strings/unicode.hpp"
#include "ui/layout.hpp"
#include "ui/shape.hpp"
#include "ui/skin/library.hpp"
#include "ui/text_layout.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <utility>

namespace rct3::ui::screens::loading_screen
{

    namespace
    {
        constexpr f32 kReference = 720; ///< The screen height the column's measures are for
        constexpr f32 kSmallest = 0.6f;
        constexpr f32 kLargest = 2;
        constexpr f32 kLineHeight = 2;    ///< Of the pale line above the logo's band
        constexpr f32 kLineAbove = 5;     ///< From that line's bottom to the band
        constexpr f32 kOutlineEvery = 16; ///< The bar's outline is a unit wide for each this much of its height

        Shape plain(Rect r, f32 radius, Color top, Color bottom)
        {
            Shape s;
            s.rect = r;
            s.corners = round_corners(radius);
            s.top = top;
            s.bottom = bottom;
            return s;
        }
    } // namespace

    Image::Image(std::string name, std::string image)
        : Widget(std::move(name))
        , image(std::move(image))
    {
    }

    Point Image::fitted(Point room) const
    {
        if (!picture || picture->width <= 0 || picture->height <= 0)
            return { };
        const f32 fit = std::min(room.x / picture->width, room.y / picture->height);
        return { std::round(picture->width * fit), std::round(picture->height * fit) };
    }

    void Image::draw(DrawContext& context) const
    {
        if (picture && !rect().empty())
            context.list.image(rect(), picture->texture, { 0, 0, 1, 1 });
    }

    ProgressBar::ProgressBar(std::string name)
        : Widget(std::move(name))
    {
    }

    std::optional<f32> ProgressBar::progress() const
    {
        if (!values || values->numbers[slot] < 0)
            return std::nullopt;
        return values->numbers[slot];
    }

    Point ProgressBar::fitted(Point room) const
    {
        return progress() ? room : Point { };
    }

    void ProgressBar::draw(DrawContext& context) const
    {
        const auto done = progress();
        const Rect& bar = rect();
        if (!done || bar.empty())
            return;
        const Palette& p = context.palette;
        const f32 round = bar.height() / 2;
        Shape track = plain(bar, round, p.progress_track, p.progress_track);
        track.outline = p.progress_edge;
        track.outline_width = std::max(1.0f, std::floor(bar.height() / kOutlineEvery));
        context.list.shape(&track);
        const Rect fill = bar_fill(bar, *done);
        if (!fill.empty())
        {
            Shape filled = plain(fill, round, p.progress_fill, p.progress_fill);
            filled.outline = p.progress_edge;
            filled.outline_width = track.outline_width;
            context.list.shape(&filled);
        }
    }

    StageList::StageList(std::string name)
        : Widget(std::move(name))
    {
    }

    Point StageList::fitted(Point room) const
    {
        return { room.x, room.y * static_cast<f32>(stages.size()) };
    }

    void StageList::draw(DrawContext& context) const
    {
        if (stages.empty() || rect().empty())
            return;
        const Palette& p = context.palette;
        const auto text_font = context.fonts.get(font);
        const f32 row_height = rect().height() / static_cast<f32>(stages.size());
        const f32 size = std::round(marker * scale);
        for (usize i = 0; i < stages.size(); ++i)
        {
            const Stage& stage = stages[i];
            const f32 y0 = rect().y0 + static_cast<f32>(i) * row_height;
            const Rect row { rect().x0, y0, rect().x1, y0 + row_height };
            const f32 y = (row.y0 + row.y1) / 2;
            const Rect disc { row.x0, y - size / 2, row.x0 + size, y + size / 2 };
            Shape s = plain(disc, size / 2, p.progress_edge, p.progress_edge);
            switch (stage.state)
            {
                case StageState::Done:
                    break;
                case StageState::Current:
                {
                    // A ring with a dot in it.
                    Shape ring = s;
                    ring.ring = std::max(1.5f * scale, 1.0f);
                    context.list.shape(&ring);
                    const f32 dot = size / 4;
                    s = plain({ disc.x0 + dot, disc.y0 + dot, disc.x1 - dot, disc.y1 - dot }, size / 4, p.progress_edge, p.progress_edge);
                    break;
                }
                case StageState::Waiting:
                    s.top = s.bottom = p.text_faint;
                    s.ring = std::max(1.0f * scale, 1.0f);
                    break;
            }
            context.list.shape(&s);
            if (text_font && !stage.name.empty())
            {
                Color colour = p.text;
                if (stage.state == StageState::Waiting)
                    colour = p.text_faint;
                draw_text(&context.list, &*text_font, stage.name, { row.x0 + size * 2, row.y0, row.x1, row.y1 }, { .colour = colour, .horizontal = Align::Start, .vertical = Align::Centre });
            }
        }
    }

    std::expected<View, std::string> build_view(const InterfaceLayout* layout, const Palette* palette)
    {
        View view;
        view.values = std::make_unique<ValueTable>();
        view.heading = view.values->add(std::string(kHeadingValue));
        view.percent = view.values->add(std::string(kPercentValue));
        view.progress = view.values->add(std::string(kProgressValue));
        view.detail = view.values->add(std::string(kDetailValue));
        view.warning = view.values->add(std::string(kWarningValue));
        view.values->numbers[view.progress] = -1;

        const BuildContext context { .values = view.values.get(), .palette = palette };
        auto built = build_part(layout, kLoadingPart, &context);
        if (!built)
            return std::unexpected(built.error());
        view.column = dynamic_cast<widgets::Stack*>(built->get());
        if (view.column == nullptr)
            return std::unexpected(std::format("{} is not a stack", kLoadingPart));
        view.logo = dynamic_cast<Image*>(core::as_pointer(view.column->find("logo")));
        view.stages = dynamic_cast<StageList*>(core::as_pointer(view.column->find("stages")));
        view.desktop = std::make_unique<Desktop>();
        view.desktop->root().adopt(std::move(*built));
        return view;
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

    void draw(DrawList* list, Rect screen, View* view, const Palette* palette, const font::FontSet* fonts, const Content* content)
    {
        // ── 1. What the column shows ──
        ValueTable& values = *view->values;
        values.texts[view->heading].assign(content->heading);
        values.texts[view->percent].clear();
        if (content->progress)
            values.texts[view->percent] = percent_text(*content->progress);
        values.numbers[view->progress] = content->progress.value_or(-1);
        values.texts[view->detail].assign(content->detail);
        values.texts[view->warning].assign(content->warning);
        const f32 scale = std::clamp(screen.height() / kReference, kSmallest, kLargest);
        view->column->set_scale(scale);
        if (view->stages)
        {
            view->stages->stages = content->stages;
            view->stages->scale = scale;
        }

        // ── 2. Where it stands ──
        view->desktop->layout(screen);
        view->column->arrange({ screen.width(), screen.height() });
        view->desktop->layout(screen);

        // ── 3. The backdrop: the split runs through the logo's middle, else the screen's ──
        Rect logo;
        if (view->logo && !view->logo->rect().empty())
            logo = view->logo->rect();
        f32 split = std::round((screen.y0 + screen.y1) / 2);
        Rect band;
        if (!logo.empty())
        {
            split = std::round((logo.y0 + logo.y1) / 2);
            band = { screen.x0, logo.y0, screen.x1, logo.y1 };
        }
        f32 line_bottom = split;
        if (!band.empty())
            line_bottom = band.y0;
        line_bottom -= std::round(kLineAbove * scale);
        list->fill({ screen.x0, screen.y0, screen.x1, split }, palette->backdrop);
        list->fill({ screen.x0, split, screen.x1, screen.y1 }, palette->line);
        list->fill(band, palette->paper);
        list->fill({ screen.x0, line_bottom - std::max(1.0f, std::round(kLineHeight * scale)), screen.x1, line_bottom }, palette->line);

        // ── 4. The column ──
        static const skin::SkinLibrary no_skins;
        DrawContext context { *list, no_skins, *fonts, *palette };
        view->desktop->draw(&context);
        if (view->stages)
            view->stages->stages = { };
    }

} // namespace rct3::ui::screens::loading_screen
