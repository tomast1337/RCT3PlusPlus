// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/widgets/edit_box.hpp"

#include "core/types.hpp"
#include "strings/unicode.hpp"
#include "ui/text_layout.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace rct3::ui::widgets
{

    namespace
    {

        using strings::is_high_surrogate;
        using strings::is_low_surrogate;

        constexpr units::Seconds kBlinkPeriod { 1.0f }; ///< The caret shows for the first half
        constexpr f32 kCaretHalfWidth = 1.0f;
        constexpr units::Seconds kMultiPress { 0.4f };     ///< A press this soon after the last adds to it
        constexpr units::Pixels kMultiPressReach { 4.0f }; ///< The pointer may move between them

        // The position `at` moved back to the start of the character it falls in.
        usize boundary(const std::u16string* s, usize at)
        {
            at = std::min(at, s->size());
            if (at > 0 && at < s->size() && is_low_surrogate((*s)[at]) && is_high_surrogate((*s)[at - 1]))
                --at;
            return at;
        }

        usize next_char(const std::u16string* s, usize at)
        {
            if (at >= s->size())
                return s->size();
            return boundary(s, at + (is_high_surrogate((*s)[at]) ? 2 : 1));
        }

        usize previous_char(const std::u16string* s, usize at)
        {
            return at == 0 ? 0 : boundary(s, at - 1);
        }

        bool is_space(char16_t c)
        {
            return c == u' ' || c == u'\t';
        }

        // Past the spaces, then past the word: where Control+Right stops.
        usize next_word(const std::u16string* s, usize at)
        {
            while (at < s->size() && is_space((*s)[at]))
                ++at;
            while (at < s->size() && !is_space((*s)[at]))
                at = next_char(s, at);
            return at;
        }

        usize previous_word(const std::u16string* s, usize at)
        {
            while (at > 0 && is_space((*s)[at - 1]))
                --at;
            while (at > 0 && !is_space((*s)[at - 1]))
                at = previous_char(s, at);
            return at;
        }

        usize count_chars(const std::u16string* s)
        {
            usize n = 0;
            for (usize i = 0; i < s->size(); i = next_char(s, i))
                ++n;
            return n;
        }

        // The character position nearest to `x` units from the start of the text.
        usize position_at(const font::Font* font, const std::u16string* s, f32 x)
        {
            f32 left = 0;
            for (usize i = 0; i < s->size();)
            {
                const usize next = next_char(s, i);
                const f32 right = text_width(font, std::u16string_view(*s).substr(0, next));
                if (x < (left + right) / 2)
                    return i;
                left = right;
                i = next;
            }
            return s->size();
        }

    } // namespace

    EditBox::EditBox(std::string name, std::u16string text)
        : Widget(std::move(name))
        , text(std::move(text))
    {
        caret_ = anchor_ = this->text.size();
    }

    void EditBox::set_caret(usize position, bool extend)
    {
        caret_ = boundary(&text, position);
        if (!extend)
            anchor_ = caret_;
        blink_time_ = { };
    }

    void EditBox::select_all()
    {
        anchor_ = 0;
        caret_ = text.size();
        blink_time_ = { };
    }

    bool EditBox::take_commit()
    {
        if (commits_ == 0)
            return false;
        --commits_;
        return true;
    }

    bool EditBox::take_change()
    {
        if (changes_ == 0)
            return false;
        --changes_;
        return true;
    }

    void EditBox::on_press(Point p)
    {
        const bool again = since_press_ <= kMultiPress && std::abs(p.x - last_press_.x) <= kMultiPressReach.value && std::abs(p.y - last_press_.y) <= kMultiPressReach.value;
        presses_ = again ? presses_ + 1 : 1;
        since_press_ = { };
        last_press_ = p;
        pointer_ = p;
        pointer_pending_ = true;
        pointer_extends_ = false;
    }

    void EditBox::on_drag(Point p)
    {
        pointer_ = p;
        // A press not yet placed stays a press, so the selection starts where it went down.
        pointer_extends_ = !pointer_pending_ || pointer_extends_;
        pointer_pending_ = true;
    }

    void EditBox::erase_selection()
    {
        const usize from = std::min(caret_, anchor_);
        const usize to = std::max(caret_, anchor_);
        text.erase(from, to - from);
        caret_ = anchor_ = from;
    }

    void EditBox::changed()
    {
        ++changes_;
        blink_time_ = { };
    }

    std::u16string EditBox::accepted(std::u16string_view typed) const
    {
        std::u16string out;
        for (usize i = 0; i < typed.size(); ++i)
        {
            char32_t c = typed[i];
            if (is_high_surrogate(c) && i + 1 < typed.size() && is_low_surrogate(typed[i + 1]))
                c = strings::from_surrogates(c, typed[++i]);
            if (c < 0x20 || c == 0x7F || c > 0x10FFFF || is_high_surrogate(c) || is_low_surrogate(c))
                continue;
            if (upper_case && c >= U'a' && c <= U'z')
                c = c - U'a' + U'A';
            std::u16string piece;
            strings::append_utf16(&piece, c);
            if (allowed.empty() || allowed.find(piece) != std::u16string::npos)
                out += piece;
        }
        return out;
    }

    void EditBox::insert(std::u16string_view typed)
    {
        std::u16string piece = accepted(typed);
        const bool replacing = has_selection();
        if (piece.empty() && !replacing)
            return;
        if (replacing)
            erase_selection();
        if (max_length != 0)
        {
            // Keep as many whole characters as there is room for.
            usize room = max_length - std::min(max_length, count_chars(&text));
            usize end = 0;
            while (end < piece.size() && room > 0)
            {
                end = next_char(&piece, end);
                --room;
            }
            piece.resize(end);
        }
        text.insert(caret_, piece);
        caret_ = anchor_ = caret_ + piece.size();
        if (replacing || !piece.empty())
            changed();
    }

    std::u16string EditBox::selected_text() const
    {
        const usize from = std::min(caret_, anchor_);
        return text.substr(from, std::max(caret_, anchor_) - from);
    }

    std::optional<std::u16string> EditBox::take_copied()
    {
        return std::exchange(copied_, std::nullopt);
    }

    bool EditBox::on_key(const KeyPress& key)
    {
        caret_ = boundary(&text, caret_);
        anchor_ = boundary(&text, anchor_);
        switch (key.key)
        {
            case Key::Character:
            {
                std::u16string typed;
                if (key.character <= 0x10FFFF)
                    strings::append_utf16(&typed, key.character);
                insert(typed);
                return true;
            }
            case Key::Paste:
                // Lines are joined with spaces: this box holds one.
                {
                    std::u16string pasted = key.text;
                    std::ranges::replace(pasted, u'\n', u' ');
                    std::erase(pasted, u'\r');
                    insert(pasted);
                }
                return true;
            case Key::Copy:
            case Key::Cut:
                if (has_selection())
                {
                    copied_ = selected_text();
                    if (key.key == Key::Cut)
                    {
                        erase_selection();
                        changed();
                    }
                }
                return true;
            case Key::Space:
                return true; // Typed as a character too
            case Key::Left:
                if (has_selection() && !key.shift && !key.control)
                    set_caret(std::min(caret_, anchor_));
                else
                    set_caret(key.control ? previous_word(&text, caret_) : previous_char(&text, caret_), key.shift);
                return true;
            case Key::Right:
                if (has_selection() && !key.shift && !key.control)
                    set_caret(std::max(caret_, anchor_));
                else
                    set_caret(key.control ? next_word(&text, caret_) : next_char(&text, caret_), key.shift);
                return true;
            case Key::Home:
                set_caret(0, key.shift);
                return true;
            case Key::End:
                set_caret(text.size(), key.shift);
                return true;
            case Key::Backspace:
            case Key::Delete:
            {
                if (!has_selection())
                {
                    const bool back = key.key == Key::Backspace;
                    if (back)
                        anchor_ = key.control ? previous_word(&text, caret_) : previous_char(&text, caret_);
                    else
                        anchor_ = key.control ? next_word(&text, caret_) : next_char(&text, caret_);
                }
                if (has_selection())
                {
                    erase_selection();
                    changed();
                }
                return true;
            }
            case Key::Enter:
                ++commits_;
                return true;
            case Key::Shortcut:
                if (key.character != U'a')
                    return false;
                select_all();
                return true;
            default:
                return false;
        }
    }

    Rect EditBox::text_box() const
    {
        const Rect& r = rect();
        return { r.x0 + padding.x0, r.y0 + padding.y0, r.x1 - padding.x1, r.y1 - padding.y1 };
    }

    void EditBox::on_composition(const Composition& composition)
    {
        if (composition != composition_)
            blink_time_ = { };
        composition_ = composition;
        composition_.caret = boundary(&composition_.text, std::min(composition_.caret, composition_.text.size()));
    }

    void EditBox::update(const UpdateContext& context)
    {
        if (!has_keyboard_focus())
            composition_ = { };
        blink_time_ = units::Seconds { std::fmod((blink_time_ + context.elapsed).value, kBlinkPeriod.value) };
        since_press_ += context.elapsed;
        caret_ = boundary(&text, caret_);
        anchor_ = boundary(&text, anchor_);
        const auto f = context.fonts ? context.fonts->get(font) : std::nullopt;
        if (!f)
            return;
        const Rect box = text_box();
        if (pointer_pending_)
        {
            set_caret(position_at(&*f, &text, pointer_.x - box.x0 + scroll_), pointer_extends_);
            pointer_pending_ = false;
            if (!pointer_extends_ && presses_ == 2)
            {
                // The word or the run of spaces the press is in, as Control+arrows step over them.
                const bool space = caret_ < text.size() && is_space(text[caret_]);
                usize from = caret_;
                while (from > 0 && is_space(text[from - 1]) == space)
                    from = previous_char(&text, from);
                usize to = caret_;
                while (to < text.size() && is_space(text[to]) == space)
                    to = next_char(&text, to);
                anchor_ = from;
                caret_ = to;
            }
            else if (!pointer_extends_ && presses_ >= 3)
            {
                select_all();
            }
        }

        // Keep the caret in view, and no empty room on the right while the text is wider than the box.
        const f32 caret_x = text_width(&*f, std::u16string_view(text).substr(0, caret_)) + text_width(&*f, std::u16string_view(composition_.text).substr(0, composition_.caret));
        const f32 room = std::max(0.0f, box.width() - 2 * kCaretHalfWidth);
        scroll_ = std::clamp(scroll_, caret_x - room, caret_x);
        scroll_ = std::clamp(scroll_, 0.0f, std::max(0.0f, text_width(&*f, text) - room));
    }

    void EditBox::draw(DrawContext& context) const
    {
        const std::string& back = has_keyboard_focus() && !focused_skin.empty() ? focused_skin : skin;
        if (!back.empty())
        {
            // The frame's middle is see-through; the game fills it white, as it does a closed drop-down.
            context.list.fill(rect(), context.palette.paper);
            skin::draw_skin(&context.list, context.skins.find(back), rect());
        }
        const auto f = context.fonts.get(font);
        if (!f)
            return;
        const Rect box = text_box();
        const Palette& p = context.palette;
        const Color ink = text_colour.value_or(p.text);
        if (context.list.push_clip(box))
        {
            // Text being composed is shown in place at the caret, as if typed.
            const bool composing = !composition_.text.empty();
            const std::u16string shown = composing ? text.substr(0, caret_) + composition_.text + text.substr(caret_) : text;
            const f32 top = std::round(box.y0 + (box.height() - f->line_height()) / 2);
            const f32 bottom = top + f->line_height();
            const f32 origin = box.x0 + kCaretHalfWidth - scroll_;
            const auto x_of = [&](usize at) { return std::round(origin + text_width(&*f, std::u16string_view(shown).substr(0, at))); };
            if (composing)
            {
                const f32 x0 = x_of(caret_);
                const f32 x1 = x_of(caret_ + composition_.text.size());
                context.list.fill({ x0, top, x1, bottom }, composition_colour.value_or(p.text_composition));
                context.list.fill({ x0, bottom - 1, x1, bottom }, ink);
            }
            else if (has_selection() && has_keyboard_focus()) // As other programs do, only where keys go
            {
                context.list.fill({ x_of(std::min(caret_, anchor_)), top, x_of(std::max(caret_, anchor_)), bottom }, selection_colour.value_or(p.text_selection));
            }
            const Rect line { origin, top, origin + text_width(&*f, shown) + 1, bottom };
            draw_text(&context.list, &*f, shown, line, { enabled ? ink : disabled_text_colour.value_or(p.text_disabled), Align::Start, Align::Start, false });
            if (has_keyboard_focus() && blink_time_.value < kBlinkPeriod.value / 2)
            {
                const f32 x = x_of(caret_ + composition_.caret);
                context.list.fill({ x - kCaretHalfWidth, top, x + kCaretHalfWidth, bottom }, caret_colour.value_or(p.text));
            }
        }
        context.list.pop_clip();
    }

} // namespace rct3::ui::widgets
