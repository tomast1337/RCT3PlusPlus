// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/widgets/button.hpp"

#include "core/types.hpp"
#include "ui/text_layout.hpp"

#include <algorithm>
#include <cmath>

namespace rct3::ui::widgets
{

    Button::Button(std::string name, std::string skin, std::string icon)
        : Widget(std::move(name))
        , skin(std::move(skin))
        , icon(std::move(icon))
    {
    }

    bool Button::take_click()
    {
        if (clicks_ == 0)
            return false;
        --clicks_;
        return true;
    }

    skin::SkinState Button::state() const
    {
        if (!enabled)
            return skin::SkinState::Disabled;
        if (pressed() || kept_down)
            return skin::SkinState::Pressed;
        if (toggle && on)
            return hovered() ? skin::SkinState::DownOver : skin::SkinState::Down;
        return hovered() ? skin::SkinState::UpOver : skin::SkinState::Up;
    }

    void Button::on_release(Point, bool inside)
    {
        if (inside)
            click();
    }

    bool Button::on_key(const KeyPress& key)
    {
        if (key.key != Key::Space && key.key != Key::Enter)
            return false;
        click();
        return true;
    }

    void Button::click()
    {
        ++clicks_;
        if (on_press.run && on_press.table)
            on_press.table->pressed.push_back(&on_press);
        if (toggle)
            on = !on;
    }

    Rect Button::face() const
    {
        // Eased in and out, and whole units so the skin's edges stay sharp.
        const f32 t = grown_ * grown_ * (3 - 2 * grown_);
        const f32 by = std::round(swell.value * t);
        const Rect& r = rect();
        return { r.x0 - by, r.y0 - by, r.x1 + by, r.y1 + by };
    }

    void Button::update(const UpdateContext& context)
    {
        const f32 target = hovered() && enabled && swell.value > 0 ? 1.0f : 0.0f;
        const f32 swell_seconds = swell_time.value;
        const f32 step = swell_seconds > 0 ? context.elapsed.value / swell_seconds : 1.0f;
        grown_ = grown_ < target ? std::min(target, grown_ + step) : std::max(target, grown_ - step);
    }

    void Button::draw(DrawContext& context) const
    {
        const skin::SkinState s = state();
        const Rect r = face();
        // A toggle on a face with one picture for every state would look held down, so dimmed, while on: it
        // shows lit while on and dimmed while off instead.
        skin::SkinState look = s;
        if (toggle && s != skin::SkinState::Pressed && s != skin::SkinState::Disabled && core::as_pointer(context.skins.find(skin, skin::SkinState::Down)) == core::as_pointer(context.skins.find(skin, skin::SkinState::Up)))
            look = on ? (hovered() ? skin::SkinState::UpOver : skin::SkinState::Up) : skin::SkinState::Down;
        skin::draw_skin_state(&context.list, &context.skins, skin, look, r);

        // The face looks pushed in while held: what is on it moves by one unit.
        const f32 nudge = s == skin::SkinState::Pressed ? 1.0f : 0.0f;
        if (const auto glyph = icon.empty() ? std::nullopt : context.skins.find(icon))
        {
            // The icon grows with the face.
            const f32 own = icon_fit > 0 ? icon_fit / std::max({ glyph->size()[0], glyph->size()[1], 1.0f }) : icon_scale;
            const f32 grow = (rect().width() > 0 ? r.width() / rect().width() : 1.0f) * own;
            const f32 w = std::round(glyph->size()[0] * grow);
            const f32 h = std::round(glyph->size()[1] * grow);
            const f32 x = std::round(r.x0 + (r.width() - w) / 2) + nudge;
            const f32 y = std::round(r.y0 + (r.height() - h) / 2) + nudge;
            skin::draw_skin(&context.list, glyph, { x, y, x + w, y + h }, s == skin::SkinState::Disabled ? hex("#ffffff80") : icon_colour);
        }

        const auto f = text.empty() ? std::nullopt : context.fonts.get(font);
        if (!f)
            return;
        if (context.list.push_clip(r))
        {
            const Rect box { r.x0 + text_inset.x0 + nudge, r.y0 + text_inset.y0 + nudge, r.x1 - text_inset.x1 + nudge, r.y1 - text_inset.y1 + nudge };
            draw_text(&context.list, &*f, text, box, { enabled ? text_colour.value_or(context.palette.text) : disabled_text_colour.value_or(context.palette.text_disabled), Align::Centre, Align::Centre, false });
        }
        context.list.pop_clip();
    }

} // namespace rct3::ui::widgets
