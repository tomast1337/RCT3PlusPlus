// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/desktop.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "ui/inspect.hpp"
#include "ui/keyboard_focus.hpp"
#include "ui/shape.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>

namespace rct3::ui
{

    struct DesktopAccess
    {
        static void set_rect(Widget* w, Rect r)
        {
            w->rect_ = r;
        }
        static void set_flags(Widget* w, bool hovered, bool pressed, bool focused, bool keyboard_focus)
        {
            w->hovered_ = hovered;
            w->pressed_ = pressed;
            w->focused_ = focused;
            w->keyboard_focus_ = keyboard_focus;
        }
    };

    namespace
    {

        void place_tree(Widget* w, Rect parent)
        {
            Rect r = place(&w->placement, parent);
            if (w->keep_inside)
            {
                // Move the placement too, so the widget stays where it was put back.
                const Rect inside = moved_inside(r, parent);
                const f32 dx = inside.x0 - r.x0;
                const f32 dy = inside.y0 - r.y0;
                Rect& o = w->placement.offsets;
                o = { o.x0 + dx, o.y0 + dy, o.x1 + dx, o.y1 + dy };
                r = inside;
            }
            DesktopAccess::set_rect(w, r);
            for (const auto& c : w->children())
                place_tree(&*c, r);
        }

        Widget* hit_tree(const Widget* w, Point p)
        {
            if (!w->visible)
                return nullptr;
            const bool inside = contains(w->rect(), p);
            if (!inside && w->clip_children)
                return nullptr;
            for (auto it = w->children().rbegin(); it != w->children().rend(); ++it)
            {
                if (Widget* found = hit_tree(&(**it), p))
                    return found;
            }
            return inside && w->takes_pointer() && w->covers(p) ? const_cast<Widget*>(w) : nullptr;
        }

        Widget* deepest_tree(const Widget* w, Point p)
        {
            if (!w->visible || !contains(w->rect(), p))
                return nullptr;
            for (auto it = w->children().rbegin(); it != w->children().rend(); ++it)
            {
                if (Widget* found = deepest_tree(&(**it), p))
                    return found;
            }
            // A bare drawing laid over its siblings (a dragged row) would hide them from the wheel.
            if (w->children().empty() && !w->takes_pointer())
                return nullptr;
            return const_cast<Widget*>(w);
        }

        // Whether a top-level widget's own frame counts as usable: pressing it only raises or drags it, but a key
        // it takes may press one of its buttons.
        enum class Frames : u8
        {
            Usable,
            Shut,
        };

        // Whether a limit leaves `w` usable: it, or a widget holding it, is let through.
        bool within_limit(const Widget* root, const Widget* w, Frames frames = Frames::Usable)
        {
            if (frames == Frames::Usable && w->parent() == root)
                return true;
            for (const Widget* p = w; p != nullptr; p = p->parent())
            {
                if (p->guidance.usable || p->beyond_limits || p->modal || p->popup)
                    return true;
            }
            return false;
        }

        // The direct child of `root` that holds `w`.
        Widget* top_level(const Widget* root, Widget* w)
        {
            while (w && w->parent() != root)
                w = w->parent();
            return w;
        }

        void set_flags_tree(Widget* w, const Widget* under, const Widget* held, bool focused, const Widget* focus)
        {
            const auto& children = w->children();
            const bool hovered = w == under && (held == nullptr || held == w);
            DesktopAccess::set_flags(w, hovered, w == held && held == under, focused, w == focus);
            for (const auto& c : children)
                set_flags_tree(&*c, under, held, focused, focus);
        }

        void update_tree(Widget* w, UpdateContext context)
        {
            w->update(context);
            // By index: an update may add widgets here, e.g. a window opening another beside it.
            for (usize i = 0; i < w->children().size(); ++i)
                update_tree(&(*w->children()[i]), context);
        }

        void detach_closing(Widget* w)
        {
            std::vector<const Widget*> closing;
            for (const auto& c : w->children())
            {
                if (c->closing())
                    closing.push_back(c.get());
                else
                    detach_closing(&*c);
            }
            for (const Widget* c : closing)
                w->remove(c);
        }

        // `squeeze`: how big a flashing widget is drawn, a share of its size about its middle.
        void draw_tree(const Widget* w, DrawContext* context, f32 squeeze = 1)
        {
            if (!w->visible)
                return;
            const DrawList::Mark from = context->list.mark();
            w->draw(*context);
            if (!w->children().empty())
            {
                const bool visible = !w->clip_children || context->list.push_clip(w->rect());
                if (visible)
                {
                    for (const auto& c : w->children())
                        draw_tree(&*c, context, squeeze);
                }
                if (w->clip_children)
                    context->list.pop_clip();
            }
            if (w->guidance.flashing)
                context->list.squeeze_since(from, w->rect(), squeeze);
        }

        // A flash's pulses a second, and the smallest share of its size a flashing widget shrinks to.
        constexpr f32 kFlashRate = 1.5f;
        constexpr f32 kFlashSmallest = 2.0f / 3;
        // Round a widget's light: round buttons (about square and small) are ringed by a light this much wider.
        constexpr f32 kRing = 3;
        constexpr f32 kRoundMost = 72;

        bool usable_here(const Widget* w)
        {
            return w->guidance.usable || w->beyond_limits || w->modal || w->popup;
        }

        bool holds_usable(const Widget* w)
        {
            return std::ranges::any_of(w->children(), [](const auto& c) { return c->visible && (usable_here(&*c) || holds_usable(&*c)); });
        }

        // A light round `r`, `grow` wider each side; a disc for a small, about square widget.
        void glow(DrawList* list, Rect r, f32 grow, Color colour)
        {
            const f32 w = r.x1 - r.x0;
            const f32 h = r.y1 - r.y0;
            const bool round = std::max(w, h) <= kRoundMost && std::abs(w - h) <= 0.2f * std::max(w, h);
            const Rect grown { r.x0 - grow, r.y0 - grow, r.x1 + grow, r.y1 + grow };
            const f32 radius = round ? std::min(w, h) / 2 + grow : grow + 4;
            const Shape box { .rect = grown, .corners = round_corners(radius), .top = colour, .bottom = colour, .softness = round ? 1.0f : 2.0f };
            list->shape(&box);
        }

        struct LimitLook
        {
            Color shade;
            Color light;
            f32 squeeze = 1; ///< See draw_tree
        };

        // Draws `w` under a limit: what is usable as usual over a light, what is shut under the shade, whole
        // where it holds nothing usable, else its children one by one.
        void draw_limited(const Widget* w, DrawContext* context, LimitLook look)
        {
            if (!w->visible)
                return;
            const DrawList::Mark from = context->list.mark();
            if (usable_here(w))
            {
                // Not under a top-level widget: some cover the whole desktop and draw only parts of it.
                const bool top_level = w->parent() == nullptr || w->parent()->parent() == nullptr;
                if (w->guidance.usable && !top_level)
                    glow(&context->list, w->rect(), kRing, look.light);
                // The light pulses with what it is under; the widget's own drawing squeezes itself.
                if (w->guidance.flashing)
                    context->list.squeeze_since(from, w->rect(), look.squeeze);
                draw_tree(w, context, look.squeeze);
                return;
            }
            if (!holds_usable(w))
            {
                // Shaded where it draws only, so a panel spanning the desktop does not darken what lies under it.
                draw_tree(w, context, look.squeeze);
                context->list.recolour_since(from, look.shade);
                return;
            }
            w->draw(*context);
            const bool visible = !w->clip_children || context->list.push_clip(w->rect());
            if (visible)
            {
                for (const auto& c : w->children())
                    draw_limited(&*c, context, look);
            }
            if (w->clip_children)
                context->list.pop_clip();
            if (w->guidance.flashing)
                context->list.squeeze_since(from, w->rect(), look.squeeze);
        }

    } // namespace

    void Desktop::layout(Rect view)
    {
        view_ = view;
        root_->placement = { { 0, 0, 0, 0 }, view };
        place_tree(&*root_, view);
    }

    std::optional<usize> Desktop::top_modal() const
    {
        const auto& tops = root_->children();
        for (usize i = tops.size(); i-- > 0;)
        {
            if (tops[i]->modal && tops[i]->visible && !tops[i]->closing())
                return i;
        }
        return std::nullopt;
    }

    void Desktop::drop_shut_out_focus()
    {
        const usize from = top_modal().value_or(0);
        if (focus_ == nullptr || from == 0)
            return;
        const Widget* top = top_level(&*root_, focus_);
        const auto& tops = root_->children();
        for (usize i = 0; i < from; ++i)
        {
            if (tops[i].get() == top)
            {
                focus_ = nullptr;
                focus_shown_ = false;
                return;
            }
        }
    }

    std::optional<Widget&> Desktop::keyboard_focus() const
    {
        return focus_ != nullptr && in_tree(&*root_, focus_) ? core::maybe(focus_) : std::nullopt;
    }

    std::optional<Widget&> Desktop::hit(Point p) const
    {
        if (!root_->visible || (root_->clip_children && !contains(root_->rect(), p)))
            return std::nullopt;
        const auto& tops = root_->children();
        const usize from = top_modal().value_or(0);
        for (usize i = tops.size(); i-- > from;)
        {
            if (Widget* w = hit_tree(&(*tops[i]), p))
                return *w;
        }
        return std::nullopt;
    }

    std::optional<Widget&> Desktop::deepest(Point p) const
    {
        const auto& tops = root_->children();
        const usize from = top_modal().value_or(0);
        for (usize i = tops.size(); i-- > from;)
        {
            if (Widget* w = deepest_tree(&(*tops[i]), p))
                return *w;
        }
        return *root_;
    }

    bool Desktop::update(PointerState pointer, UpdateContext context)
    {
        const KeyboardState keyboard_state;
        return update(pointer, &keyboard_state, context);
    }

    bool Desktop::update(PointerState pointer, const KeyboardState* keyboard, UpdateContext context)
    {
        if (held_ != nullptr && !in_tree(&*root_, held_))
            held_ = nullptr;
        if (focus_ != nullptr && !in_tree(&*root_, focus_))
            focus_ = nullptr;
        drop_shut_out_focus();

        Widget* under = pointer.present ? core::as_pointer(hit(pointer.position)) : nullptr;
        const bool down = pointer.present && pointer.down;
        pressed_now_ = nullptr;
        if (down && !was_down_ && limit)
            shut_out_ = under != nullptr ? !within_limit(&*root_, under) : !limit->park_view;
        else if (!down)
            shut_out_ = false;
        // Any press, even on the 3D view, takes the focus from where it was, and closes the popups it
        // misses.
        if (down && !was_down_)
        {
            focus_ = nullptr;
            focus_shown_ = false;
            const Widget* pressed_top = pointer.present ? top_level(&*root_, core::as_pointer(deepest(pointer.position))) : nullptr;
            bool closed = false;
            for (const auto& top : root_->children())
            {
                if (top->popup && top.get() != pressed_top)
                {
                    closed = closed || (top->visible && !top->closing());
                    top->close();
                }
            }
            if (closed)
                sounds_.push_back(InterfaceSound::Release);
        }
        if (down && !was_down_ && under && under->enabled && !shut_out_)
        {
            held_ = under;
            pressed_now_ = under;
            if (const Widget* window = top_level(&*root_, under); window && !window->stays_behind)
                root_->raise(window);
            for (Widget* w = under; w && !focus_; w = w->parent())
            {
                if (w->takes_focus() && usable(w))
                    focus_ = w;
            }
            if (held_->clicks())
                sounds_.push_back(InterfaceSound::Press);
            held_->on_press(pointer.position);
        }
        else if (down && held_ != nullptr)
        {
            held_->on_drag(pointer.position);
        }
        else if (!down && held_ != nullptr)
        {
            Widget* released = held_;
            held_ = nullptr;
            if (released->clicks() && under == released)
                sounds_.push_back(InterfaceSound::Release);
            released->on_release(pointer.position, under == released);
        }
        was_down_ = down;

        // The wheel goes to the deepest widget under the pointer that wants it, then up through its parents.
        if (pointer.present && (pointer.wheel.x != 0 || pointer.wheel.y != 0) && held_ == nullptr)
        {
            for (Widget* w = core::as_pointer(deepest(pointer.position)); w; w = w->parent())
            {
                if (w->enabled && w->on_wheel(pointer.wheel))
                    break;
            }
        }

        // Keys after the pointer, so a press that moves the focus counts for keys in the same frame.
        for (const KeyPress& key : keyboard->presses)
        {
            // Checked for each key: one may hide the focused widget, e.g. by turning a page. Keys then
            // start at its nearest parent still in use, so the rest still reach the widget that hid it.
            if (focus_ != nullptr && !usable(focus_))
            {
                while (focus_ != nullptr && focus_ != root_.get() && !usable(focus_))
                    focus_ = focus_->parent();
                if (focus_ == root_.get())
                    focus_ = nullptr;
                focus_shown_ = false;
            }
            Widget* top = root_->children().empty() ? nullptr : root_->children().back().get();
            Widget* start = focus_ != nullptr ? focus_ : top;
            bool used = false;
            for (Widget* w = start; w && !used; w = w->parent())
            {
                used = w->enabled && (!limit || within_limit(&*root_, w, Frames::Shut)) && w->on_key(key);
                if (used)
                {
                    if (auto copied = w->take_copied())
                        clipboard_ = std::move(copied);
                }
            }
            // Tab nobody used moves the focus within its window.
            if (!used && key.key == Key::Tab && !key.control)
            {
                const Widget* scope = focus_ != nullptr ? top_level(&*root_, focus_) : top;
                if (scope != nullptr)
                {
                    if (auto next = next_focus(scope, core::maybe(focus_), key.shift))
                    {
                        focus_ = &*next;
                        focus_shown_ = true;
                    }
                }
            }
        }

        if (focus_ != nullptr && usable(focus_))
            focus_->on_composition(keyboard->composition);

        // Input may have moved or raised things: lay out and look again so the flags match what is drawn.
        layout(view_);
        under = pointer.present ? core::as_pointer(hit(pointer.position)) : nullptr;
        const auto& tops = root_->children();
        for (usize i = 0; i < tops.size(); ++i)
            set_flags_tree(&(*tops[i]), under, held_, i + 1 == tops.size(), focus_);
        if (under && (!held_ || held_ == under))
            under->on_hover(pointer.position);
        // Only compared, never followed: it may be gone.
        if (!held_ && under != last_under_ && under && under->enabled && under->clicks_on_hover())
            sounds_.push_back(InterfaceSound::Press);
        if (held_ == nullptr)
            last_under_ = under;

        update_tree(&*root_, context);
        detach_closing(&*root_);
        if (held_ != nullptr && !in_tree(&*root_, held_))
            held_ = nullptr;
        if (focus_ != nullptr && !in_tree(&*root_, focus_))
            focus_ = nullptr;
        follow_popups();
        drop_shut_out_focus();
        layout(view_);
        under = pointer.present ? core::as_pointer(hit(pointer.position)) : nullptr;
        tooltip_.update(under, pointer.position, down, context.elapsed, &tooltip_style);
        clock_ += context.elapsed;
        cursor_ = pointer_cursor(pointer, under);
        return under || held_ || shut_out_ || (pointer.present && top_modal());
    }

    std::optional<Widget&> Desktop::pressed_now() const
    {
        return pressed_now_ != nullptr && in_tree(&*root_, pressed_now_) ? core::maybe(pressed_now_) : std::nullopt;
    }

    std::optional<CursorKind> Desktop::pointer_cursor(PointerState pointer, const Widget* under) const
    {
        if (!pointer.present)
            return std::nullopt;
        if (held_ != nullptr)
            return held_->held_cursor(pointer.position);
        if (under != nullptr)
        {
            const CursorKind wanted = under->cursor(pointer.position);
            return wanted != CursorKind::Arrow && (!usable(under) || (limit && !within_limit(&*root_, under))) ? CursorKind::NotAllowed : wanted;
        }
        if (top_modal())
            return CursorKind::Arrow;
        return std::nullopt;
    }

    void Desktop::follow_popups()
    {
        Widget* top = root_->children().empty() ? nullptr : root_->children().back().get();
        if (top != nullptr && top->popup && !top->closing())
        {
            // A popup on top takes the keys; where they went before gets them back when it goes.
            if (focus_ == nullptr || top_level(&*root_, focus_) != top)
            {
                if (before_popup_ == nullptr)
                    before_popup_ = focus_;
                focus_ = top;
                focus_shown_ = false;
            }
            return;
        }
        if (before_popup_ != nullptr)
        {
            const bool in_popup = focus_ != nullptr && top_level(&*root_, focus_) != nullptr && top_level(&*root_, focus_)->popup;
            if ((focus_ == nullptr || in_popup) && in_tree(&*root_, before_popup_) && usable(before_popup_))
                focus_ = before_popup_;
            before_popup_ = nullptr;
        }
    }

    void Desktop::draw(DrawContext* context) const
    {
        const auto shaded = top_modal();
        if (limit && root_->visible)
        {
            // The park stays bright: shut or not, it is the scene the guide talks about.
            root_->draw(*context);
            // A flashing widget pulses in size, from whole down to its smallest and back.
            const f32 pulse = 0.5f + 0.5f * std::cos(2 * std::numbers::pi_v<f32> * kFlashRate * clock_.value);
            const LimitLook look { .shade = context->palette.limit_shade, .light = context->palette.usable_light, .squeeze = kFlashSmallest + (1 - kFlashSmallest) * pulse };
            const auto& tops = root_->children();
            for (usize i = 0; i < tops.size(); ++i)
            {
                if (shaded && i == *shaded)
                    context->list.fill(view_, context->palette.modal_shade);
                draw_limited(&(*tops[i]), context, look);
            }
        }
        else if (!shaded)
        {
            draw_tree(&*root_, context);
        }
        else if (root_->visible)
        {
            // The root draws nothing of its own and does not clip; the shade goes between its children.
            root_->draw(*context);
            const auto& tops = root_->children();
            for (usize i = 0; i < tops.size(); ++i)
            {
                if (i == *shaded)
                    context->list.fill(view_, context->palette.modal_shade);
                draw_tree(&(*tops[i]), context);
            }
        }
        if (focus_shown_ && focus_ != nullptr && usable(focus_))
        {
            FocusMarkStyle mark = focus_mark_style;
            mark.colour = context->palette.focus_mark;
            draw_focus_mark(&context->list, focus_, mark);
        }
        tooltip_.draw(context, &tooltip_style, view_);
    }

} // namespace rct3::ui
