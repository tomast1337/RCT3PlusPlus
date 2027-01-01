// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/tutorial/guide.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "logging/log.hpp"
#include "strings/unicode.hpp"
#include "ui/text_layout.hpp"
#include "ui/widgets/button.hpp"

#include <algorithm>
#include <format>
#include <utility>

namespace rct3::ui::screens::tutorial
{

    namespace
    {
        constexpr std::string_view kKeyStart = "TutorialText_";
        constexpr std::string_view kStep = "_Step";
        constexpr std::string_view kTitleEnd = "_StepTitle";
        constexpr std::string_view kTextEnd = "_Text";
        constexpr std::string_view kTutorialTitleEnd = "_Title";
        constexpr std::string_view kContinue = "TutorialWindow_Continue";
        constexpr std::string_view kQuit = "TutorialWindow_Quit";

        // The numbers a step stores for its window's place.
        constexpr i32 kStoredTopRight = 1;
        constexpr i32 kStoredBottomRight = 2;

        using save::model::TutorialTriggerKind;

        // Where a trigger's target is ours: a widget for all but anything placed, which names none.
        std::optional<std::string_view> watched_key(const save::model::TutorialTrigger* t)
        {
            if (t->kind == TutorialTriggerKind::Placed)
                return std::string_view { };
            if (t->kind == TutorialTriggerKind::Unknown)
                return std::nullopt;
            const auto place = control_place(t->target);
            return place && !place->key.empty() ? std::optional(place->key) : std::nullopt;
        }

        // Shown: it and all that hold it are visible and none is closing.
        bool shown(const Widget* root, const Widget* w)
        {
            for (const Widget* p = w; p != nullptr; p = p->parent())
            {
                if (!p->visible || p->closing())
                    return false;
                if (p == root)
                    return true;
            }
            return false;
        }

        std::vector<const Widget*> all_shown(const Widget* root, std::string_view key)
        {
            std::vector<const Widget*> found;
            if (!key.empty())
                each_control(*root, key, [&](const Widget& w) {
                    if (shown(root, &w))
                        found.push_back(&w);
                });
            return found;
        }

        // Whether `now` holds a widget `before` does not.
        bool holds_new(const std::vector<const Widget*>* now, const std::vector<const Widget*>* before)
        {
            return std::ranges::any_of(*now, [&](const Widget* w) { return std::ranges::find(*before, w) == before->end(); });
        }

        void clear_guidance(Widget* w)
        {
            w->guidance = { };
            for (const auto& c : w->children())
                clear_guidance(&*c);
        }

        std::u16string in_language(const StringTable* strings, std::string_view key, const std::string* stored)
        {
            const std::u16string_view text = strings->get(key);
            return text.empty() ? strings::to_utf16(*stored) : std::u16string(text);
        }
    } // namespace

    TutorialStepText tutorial_step_text(const StringTable* strings, const save::model::TutorialScript* script, usize index)
    {
        if (index >= script->steps.size())
            return { };
        const save::model::TutorialStep& step = script->steps[index];
        const std::string key = std::string(kKeyStart) + script->name + std::string(kStep) + std::to_string(index + 1);
        return { in_language(strings, key + std::string(kTitleEnd), &step.title), in_language(strings, key + std::string(kTextEnd), &step.text) };
    }

    std::u16string tutorial_title(const StringTable* strings, const save::model::TutorialScript* script)
    {
        return in_language(strings, std::string(kKeyStart) + script->name + std::string(kTutorialTitleEnd), &script->title);
    }

    TutorialGuidePlace tutorial_guide_place(i32 stored)
    {
        switch (stored)
        {
            case kStoredTopRight:
                return TutorialGuidePlace::TopRight;
            case kStoredBottomRight:
                return TutorialGuidePlace::BottomRight;
            default:
                return TutorialGuidePlace::Centre;
        }
    }

    TutorialGuideSize tutorial_guide_size(const TutorialGuideStyle* style, f32 stored_width, f32 text_height, f32 buttons_height)
    {
        const Rect& in = style->window.content_inset;
        const f32 page_width = std::max(style->min_page_width, stored_width);
        const f32 page_height = std::max(style->min_page_height, style->text_top + text_height + style->text_gap + buttons_height);
        return { { page_width, page_height }, { std::max(style->min_width, page_width + in.x0 + in.x1), page_height + in.y0 + in.y1 } };
    }

    f32 tutorial_guide_text_width(const TutorialGuideStyle* style, f32 page_width)
    {
        return std::max(0.0f, page_width - 2 * style->text_side);
    }

    Placement tutorial_guide_placement(const TutorialGuideStyle* style, TutorialGuidePlace place, Point size)
    {
        const f32 m = style->screen_margin;
        switch (place)
        {
            case TutorialGuidePlace::TopRight:
                return top_right(m, m, size.x, size.y);
            case TutorialGuidePlace::BottomRight:
                return bottom_right(m, m, size.x, size.y);
            case TutorialGuidePlace::Centre:
                break;
        }
        return centred(size.x, size.y);
    }

    std::expected<std::unique_ptr<Widget>, std::string> build_tutorial_guide(const InterfaceLayout* layout, const Palette* palette)
    {
        const BuildContext context { .palette = palette };
        auto held = build_part(layout, kTutorialGuidePart, &context);
        if (!held)
            return held;
        if (!(*held)->find("text") || dynamic_cast<const widgets::Label*>(&*(*held)->find("text")) == nullptr)
            return std::unexpected(std::format("{} needs a label named text", kTutorialGuidePart));
        for (const std::string_view button : { "quit", "continue" })
        {
            if (!(*held)->find(button) || dynamic_cast<const widgets::Button*>(&*(*held)->find(button)) == nullptr)
                return std::unexpected(std::format("{} needs a button named {}", kTutorialGuidePart, button));
        }
        return held;
    }

    TutorialGuide::TutorialGuide(std::string name, const TutorialGuideStyle* style, std::unique_ptr<Widget> held, const StringTable* strings, save::model::TutorialScript script)
        : widgets::Window(std::move(name), style->window, style->min_width, 0)
        , style_(*style)
        , strings_(*strings)
        , script_(std::move(script))
    {
        title = tutorial_title(strings, &script_);
        icon = style->portrait;
        // The game's guide has no close button; Escape asks to quit instead.
        close_button().visible = false;

        const Rect& line = style->step_line;
        step_line_ = &add<widgets::Label>("step", std::u16string { }, style->font);
        step_line_->placement = { { 0, 0, 1, 0 }, { line.x0, line.y0, -line.x1, line.y0 + line.y1 } };
        step_line_->style.colour = style->text_colour;
        step_line_->style.vertical = Align::Centre;

        while (!held->children().empty())
            content().adopt(held->remove(held->children().front().get()));
        text_ = core::as_pointer(content().find_as<widgets::Label>("text"));
        text_->style.wrap = true;
        text_->style.vertical = Align::Start;
        text_->style.colour = style->text_colour;
        const auto text_button = [&](std::string_view widget, std::string_view key) {
            widgets::Button& b = *core::as_pointer(content().find_as<widgets::Button>(widget));
            b.font = style->font;
            b.text = strings->get(key);
            b.text_inset = style->button_inset;
            return &b;
        };
        quit_ = text_button("quit", kQuit);
        continue_ = text_button("continue", kContinue);
        default_button = continue_;
        cancel_button = quit_;
        beyond_limits = true;

        // Logged once, so a tutorial's missing controls show up in one place.
        std::vector<std::string_view> missing;
        const auto note = [&](std::string_view game_path, bool found) {
            if (!found && !game_path.empty() && !std::ranges::contains(missing, game_path))
                missing.push_back(game_path);
        };
        for (const save::model::TutorialAllowed& a : script_.allowed)
            note(a.target, control_place(a.target).has_value());
        for (const save::model::TutorialStep& step : script_.steps)
        {
            for (const save::model::TutorialTrigger& t : step.triggers)
                note(t.target, watched_key(&t).has_value());
            for (const save::model::TutorialAllowed& a : step.allowed)
                note(a.target, control_place(a.target).has_value());
            note(step.flashing, control_place(step.flashing).has_value());
        }
        for (const std::string_view m : missing)
            logging::logger("tutorial").info("{}: no control yet for {}", script_.name, m);
        show(0);
    }

    void TutorialGuide::show(usize index)
    {
        step_ = index;
        TutorialStepText t = tutorial_step_text(&strings_, &script_, index);
        step_line_->text = std::move(t.title);
        text_->text = std::move(t.text);
        watched_.clear();
        fired_ = 0;
        starting_ = true;
        bool all_watched = index < script_.steps.size();
        if (all_watched)
        {
            for (const save::model::TutorialTrigger& trigger : script_.steps[index].triggers)
            {
                const auto key = watched_key(&trigger);
                all_watched = all_watched && key.has_value();
                watched_.push_back({ .kind = trigger.kind, .key = key.value_or(std::string_view { }) });
            }
        }
        // Continue stands in for a trigger we cannot watch yet.
        if (!all_watched)
            watched_.clear();
        continue_->visible = index + 1 < script_.steps.size() && watched_.empty();
        place_ = index < script_.steps.size() ? tutorial_guide_place(script_.steps[index].window_position) : TutorialGuidePlace::Centre;
        to_place_ = true;
        fit(0, false);
    }

    void TutorialGuide::fit(f32 text_height, bool measured)
    {
        const f32 stored = step_ < script_.steps.size() ? static_cast<f32>(script_.steps[step_].window_width) : 0;
        const f32 buttons_height = quit_->placement.offsets.height();
        const TutorialGuideSize size = tutorial_guide_size(&style_, stored, text_height, buttons_height);
        text_->placement = top_left(style_.text_side, style_.text_top, tutorial_guide_text_width(&style_, size.page.x), size.page.y - style_.text_top - buttons_height);
        if (to_place_)
        {
            placement = tutorial_guide_placement(&style_, place_, size.window);
            // Until the text has been measured the size is a guess; the step goes to its place again then.
            to_place_ = !measured;
        }
        else if (size.window.x != size_.x || size.window.y != size_.y)
        {
            // Both edges of each axis hang from the same fraction of the desktop, so this keeps the top-left.
            Rect& o = placement.offsets;
            o.x1 = o.x0 + size.window.x;
            o.y1 = o.y0 + size.window.y;
        }
        size_ = size.window;
    }

    bool TutorialGuide::take_normal_camera()
    {
        return std::exchange(normal_camera_out_, false);
    }

    bool TutorialGuide::take_quit()
    {
        return std::exchange(quit_out_, false);
    }

    void TutorialGuide::lead(Desktop* desktop, usize placed)
    {
        const Widget& root = desktop->root();
        if (starting_)
        {
            starting_ = false;
            placed_seen_ = placed;
            normal_camera_out_ = normal_camera_out_ || (step_ < script_.steps.size() && script_.steps[step_].normal_camera);
            bool already = false;
            for (Watched& w : watched_)
            {
                w.shown = all_shown(&root, w.key);
                already = already || (w.kind == TutorialTriggerKind::AlreadyShown && !w.shown.empty());
            }
            if (already && step_ + 1 < script_.steps.size())
                show(step_ + 1);
        }
        else
        {
            bool fired = false;
            for (Watched& w : watched_)
            {
                // Widget by widget, as a key may name several: one opening as another closes counts.
                std::vector<const Widget*> shown_now = all_shown(&root, w.key);
                const bool now = !shown_now.empty();
                switch (w.kind)
                {
                    case TutorialTriggerKind::Closed:
                        fired = fired || holds_new(&w.shown, &shown_now);
                        break;
                    case TutorialTriggerKind::Opened:
                        fired = fired || holds_new(&shown_now, &w.shown);
                        // Some name a control shown already, such as a brush beside the one in use: picking it
                        // counts, as the step's text asks for no more.
                        [[fallthrough]];
                    case TutorialTriggerKind::Pressed:
                        if (const auto pressed = desktop->pressed_now(); pressed && now)
                        {
                            each_control(root, w.key, [&](const Widget& target) {
                                for (const Widget* p = &*pressed; p != nullptr && !fired; p = p->parent())
                                    fired = p == &target;
                            });
                        }
                        break;
                    case TutorialTriggerKind::Placed:
                        fired = fired || placed > placed_seen_;
                        break;
                    case TutorialTriggerKind::AlreadyShown:
                    case TutorialTriggerKind::Unknown:
                        break;
                }
                w.shown = std::move(shown_now);
            }
            // A step marking where to build waits on what the park shows once it is built: building counts.
            fired = fired || (script_.steps[step_].track_tiles && placed > placed_seen_);
            placed_seen_ = placed;
            if (fired && ++fired_ > script_.steps[step_].repeats && step_ + 1 < script_.steps.size())
                show(step_ + 1);
        }

        // What the step leaves usable, marked and flashing, set again on the whole tree.
        clear_guidance(&desktop->root());
        if (step_ >= script_.steps.size())
        {
            desktop->limit.reset();
            return;
        }
        const save::model::TutorialStep& step = script_.steps[step_];
        // Above what the step opens, though not above a question or an open menu, which must stay on top; and
        // while it offers Continue, which a window opened over it would hide.
        const bool held_above = std::ranges::any_of(desktop->root().children(), [](const auto& w) { return w->visible && (w->modal || w->popup); });
        if ((step.on_top || continue_->visible) && !held_above)
            desktop->root().raise(this);
        Desktop::Limit limit;
        bool all_found = true;
        bool any_usable = false;   // Shown and enabled, so the player can act on it
        bool any_fresh = false;    // Usable, and not a toggle already on, which opens nothing new
        bool park_usable = false;  // The park takes clicks for the step: alone, or with its panel shown
        bool hides_usable = false; // This window lies over a window holding a control the step leaves usable
        const auto allow = [&](const save::model::TutorialAllowed& a) {
            const auto place = control_place(a.target);
            all_found = all_found && place.has_value();
            if (!place)
                return;
            limit.park_view = limit.park_view || place->park_view;
            park_usable = park_usable || (place->park_view && (place->key.empty() || !all_shown(&desktop->root(), place->key).empty()));
            if (!place->key.empty() && !place->frame_only)
                each_control(desktop->root(), place->key, [&](Widget& w) {
                    w.guidance = { .usable = true, .marked = a.marked, .flashing = w.guidance.flashing };
                    const bool usable = w.enabled && shown(&desktop->root(), &w);
                    const auto* button = dynamic_cast<const widgets::Button*>(&w);
                    any_usable = any_usable || usable;
                    any_fresh = any_fresh || (usable && !(button && button->toggle && button->on));
                    const Widget* top = &w;
                    while (top->parent() != nullptr && top->parent() != &desktop->root())
                        top = top->parent();
                    const Rect& a = rect();
                    const Rect& b = top->rect();
                    hides_usable = hides_usable || (usable && top != this && a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1);
                    // A tool row item shows once its group's button, the group's first, opens it.
                    if (place->key.starts_with("tools/") && std::ranges::count(place->key, '/') == 2 && w.parent()->children().front().get() != &w)
                    {
                        Widget& opener = *w.parent()->children().front();
                        opener.guidance.usable = true;
                        const bool usable = opener.enabled && shown(&desktop->root(), &opener);
                        any_usable = any_usable || usable;
                        any_fresh = any_fresh || usable;
                    }
                });
        };
        for (const save::model::TutorialAllowed& a : script_.allowed)
            allow(a);
        for (const save::model::TutorialAllowed& a : step.allowed)
            allow(a);
        if (const auto place = step.flashing.empty() ? std::nullopt : control_place(step.flashing); place && !place->key.empty())
        {
            each_control(desktop->root(), place->key, [](Widget& w) { w.guidance.flashing = true; });
        }
        // Our build lists open in the middle, above the tool bar, where a step placed in the middle would hide
        // the row it asks for: the step goes to the top-right corner then, where most steps sit.
        if (hides_usable && place_ == TutorialGuidePlace::Centre)
        {
            place_ = TutorialGuidePlace::TopRight;
            to_place_ = true;
        }
        // A control the step leaves usable that we lack could be the one it needs: nothing is shut then.
        desktop->limit = all_found ? std::optional(limit) : std::nullopt;
        // A step that shuts all the player could act on leaves only Quit: Continue then, as for a control we
        // lack. A window to close counts, as Escape closes it, and the park while what works in it shows. A step
        // leaving usable a control we lack may need it to go on: Continue too.
        const bool closable = std::ranges::any_of(watched_, [&](const Watched& w) { return w.kind == save::model::TutorialTriggerKind::Closed && !all_shown(&desktop->root(), w.key).empty(); });
        // So does one whose every control it waits on shows only greyed out, such as a choice the ride does not
        // offer yet.
        const bool greyed = std::ranges::all_of(watched_, [&](const Watched& w) {
            const std::vector<const Widget*> found = all_shown(&desktop->root(), w.key);
            return !found.empty() && std::ranges::none_of(found, &Widget::enabled);
        });
        // While nothing it waits on shows, a tab already open cannot bring it: only fresh controls count then.
        const bool awaited_shown = std::ranges::any_of(watched_, [&](const Watched& w) { return !all_shown(&desktop->root(), w.key).empty(); });
        const bool usable = awaited_shown ? any_usable : any_fresh;
        if (!watched_.empty() && step_ + 1 < script_.steps.size())
            continue_->visible = !all_found || (!park_usable && !usable && !closable) || greyed;
    }

    void TutorialGuide::update(const UpdateContext& context)
    {
        // Not Window::update: the close button is hidden, and here leaving only asks.
        if (continue_->take_click() && step_ + 1 < script_.steps.size())
            show(step_ + 1);
        if (quit_->take_click())
            quit_out_ = true;
        const auto f = context.fonts ? context.fonts->get(style_.font) : std::nullopt;
        if (!f)
        {
            fit(0, false);
            return;
        }
        const f32 stored = step_ < script_.steps.size() ? static_cast<f32>(script_.steps[step_].window_width) : 0;
        const f32 page_width = tutorial_guide_size(&style_, stored, 0, 0).page.x;
        const auto lines = break_lines(&*f, text_->text, tutorial_guide_text_width(&style_, page_width));
        fit(static_cast<f32>(lines.size()) * f->line_height(), true);
    }

} // namespace rct3::ui::screens::tutorial
