// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/widgets/menu.hpp"

#include "core/types.hpp"
#include "ui/text_layout.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace rct3::ui::widgets
{

    Menu::Menu(std::string name, MenuStyle style, std::vector<MenuItem> items)
        : Widget(std::move(name))
        , style(std::move(style))
        , items(std::move(items))
    {
        popup = true;
        keep_inside = true;
        place_at({ 0, 0 });
    }

    void Menu::place_at(Point at, f32 min_width)
    {
        at_ = at;
        min_width_ = std::max(min_width, style.min_width);
        placement = top_left(at.x, at.y, min_width_, content_height());
    }

    f32 Menu::content_height() const
    {
        f32 h = 0;
        f32 column = 0;
        for (usize i = 0; i < items.size(); ++i)
        {
            if (per_column_ > 0 && i % per_column_ == 0)
                column = 0;
            column += items[i].separator ? style.separator_height : style.row_height;
            h = std::max(h, column);
        }
        return h + style.padding.y0 + style.padding.y1;
    }

    Rect Menu::row_rect(usize index) const
    {
        const usize first = per_column_ > 0 ? index / per_column_ * per_column_ : 0;
        f32 y = rect().y0 + style.padding.y0;
        for (usize i = first; i < index && i < items.size(); ++i)
            y += items[i].separator ? style.separator_height : style.row_height;
        const f32 h = index < items.size() && items[index].separator ? style.separator_height : style.row_height;
        if (per_column_ == 0)
            return { rect().x0 + style.padding.x0, y, rect().x1 - style.padding.x1, y + h };
        const f32 x = rect().x0 + style.padding.x0 + static_cast<f32>(index / per_column_) * column_width_;
        return { x, y, x + column_width_, y + h };
    }

    std::optional<usize> Menu::row_at(Point p) const
    {
        for (usize i = 0; i < items.size(); ++i)
        {
            if (contains(row_rect(i), p))
                return i;
        }
        return std::nullopt;
    }

    bool Menu::choosable(usize index) const
    {
        return index < items.size() && items[index].enabled && !items[index].separator;
    }

    void Menu::highlight(std::optional<usize> index)
    {
        highlighted_ = index && choosable(*index) ? index : std::nullopt;
    }

    void Menu::move_highlight(i32 direction, usize from)
    {
        const auto n = static_cast<std::ptrdiff_t>(items.size());
        for (std::ptrdiff_t i = static_cast<std::ptrdiff_t>(from); i >= 0 && i < n; i += direction)
        {
            if (choosable(static_cast<usize>(i)))
            {
                highlighted_ = static_cast<usize>(i);
                return;
            }
        }
    }

    void Menu::choose(usize index)
    {
        if (!choosable(index))
            return;
        choice_ = index;
        close();
    }

    void Menu::on_hover(Point p)
    {
        highlight(row_at(p));
    }

    void Menu::on_drag(Point p)
    {
        highlight(row_at(p));
    }

    void Menu::on_release(Point p, bool inside)
    {
        if (!inside)
            return;
        if (const auto row = row_at(p))
            choose(*row);
    }

    bool Menu::on_key(const KeyPress& key)
    {
        const usize last = items.empty() ? 0 : items.size() - 1;
        switch (key.key)
        {
            case Key::Up:
                if (highlighted_ && *highlighted_ > 0)
                    move_highlight(-1, *highlighted_ - 1);
                else if (!highlighted_)
                    move_highlight(-1, last);
                return true;
            case Key::Down:
                move_highlight(1, highlighted_ ? *highlighted_ + 1 : 0);
                return true;
            case Key::Home:
                move_highlight(1, 0);
                return true;
            case Key::End:
                move_highlight(-1, last);
                return true;
            case Key::Enter:
            case Key::Space:
                if (highlighted_)
                    choose(*highlighted_);
                return true;
            case Key::Escape:
                close();
                return true;
            case Key::Left:
            case Key::Right:
                sideways_ += key.key == Key::Right ? 1 : -1;
                return true;
            case Key::Character:
                return true; // Space arrives as one too; nothing else types here
            default:
                return false;
        }
    }

    void Menu::update(const UpdateContext& context)
    {
        const auto f = context.fonts ? context.fonts->get(style.font) : std::nullopt;
        f32 width = min_width_;
        if (f)
        {
            f32 text = 0;
            f32 shortcut = 0;
            for (const MenuItem& item : items)
            {
                text = std::max(text, text_width(&*f, item.text));
                shortcut = std::max(shortcut, text_width(&*f, item.shortcut));
            }
            const f32 inner = style.tick_room + text + (shortcut > 0 ? style.shortcut_gap + shortcut : 0) + style.text_end_room;
            width = std::max(width, std::ceil(inner + style.padding.x0 + style.padding.x1));
        }
        // Too tall for the desktop, the rows go on in the next column.
        const f32 room = parent() != nullptr ? parent()->rect().height() - style.padding.y0 - style.padding.y1 : 0;
        const auto fits = static_cast<usize>(std::max(room / style.row_height, 1.0f));
        per_column_ = room > 0 && std::cmp_greater(items.size(), fits) ? fits : 0;
        column_width_ = width - style.padding.x0 - style.padding.x1;
        if (per_column_ > 0)
            width = style.padding.x0 + style.padding.x1 + static_cast<f32>((items.size() + per_column_ - 1) / per_column_) * column_width_;
        // Keep the top-left corner where it was put; layout keeps the menu on the desktop.
        const Rect& o = placement.offsets;
        placement = top_left(o.x0, o.y0, width, content_height());
    }

    void Menu::draw(DrawContext& context) const
    {
        if (!style.background.empty())
            skin::draw_skin(&context.list, context.skins.find(style.background), rect());
        const auto f = context.fonts.get(style.font);
        for (usize i = 0; i < items.size(); ++i)
        {
            const MenuItem& item = items[i];
            const Rect row = row_rect(i);
            if (item.separator)
            {
                const f32 y = std::round((row.y0 + row.y1) / 2);
                context.list.fill({ row.x0 + 2, y, row.x1 - 2, y + 1 }, style.separator_colour);
                continue;
            }
            if (highlighted_ == i)
            {
                if (const auto s = style.highlight_skin.empty() ? std::nullopt : context.skins.find(style.highlight_skin))
                    skin::draw_skin(&context.list, s, row);
                else
                    context.list.fill(row, style.highlight_colour);
            }
            if (item.checked)
            {
                const f32 size = std::min(style.tick_room - 4, row.height() - 4);
                const f32 x = row.x0 + std::round((style.tick_room - size) / 2);
                const f32 y = row.y0 + std::round((row.height() - size) / 2);
                const Rect box { x, y, x + size, y + size };
                if (const auto tick = style.tick.empty() ? std::nullopt : context.skins.find(style.tick))
                    skin::draw_skin(&context.list, tick, box);
                else
                    context.list.fill(box, style.text_colour);
            }
            if (!f)
                continue;
            const Color colour = item.enabled && enabled ? style.text_colour : style.disabled_text_colour;
            draw_text(&context.list, &*f, item.text, { row.x0 + style.tick_room, row.y0, row.x1, row.y1 }, { colour, Align::Start, Align::Centre, false });
            if (!item.shortcut.empty())
                draw_text(&context.list, &*f, item.shortcut, { row.x0, row.y0, row.x1 - style.text_end_room / 2, row.y1 }, { colour, Align::End, Align::Centre, false });
        }
    }

} // namespace rct3::ui::widgets
