// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/mixmaster/sequencer.hpp"

#include "core/types.hpp"
#include "ui/text_layout.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <utility>

namespace rct3::ui::screens::mixmaster
{

    namespace timeline
    {
        f32 x_at(Rect lanes, View view, f32 seconds)
        {
            return lanes.x0 + (seconds - view.first) / view.seconds_per_unit;
        }

        f32 seconds_at(Rect lanes, View view, f32 x)
        {
            return view.first + (x - lanes.x0) * view.seconds_per_unit;
        }

        std::optional<i32> lane_at(Rect lanes, f32 lane_height, usize count, f32 y)
        {
            if (y < lanes.y0 || lane_height <= 0)
                return std::nullopt;
            const auto lane = static_cast<usize>((y - lanes.y0) / lane_height);
            if (lane >= count)
                return std::nullopt;
            return static_cast<i32>(lane);
        }

        View zoomed(View view, f32 factor)
        {
            view.seconds_per_unit = std::clamp(view.seconds_per_unit * factor, kLeastSecondsPerUnit, kMostSecondsPerUnit);
            return view;
        }

        usize lanes_for(std::span<const TimelineShot> shots, usize least)
        {
            usize lanes = least;
            for (const TimelineShot& shot : shots)
                lanes = std::max(lanes, static_cast<usize>(std::max(shot.lane, 0)) + 2);
            return lanes;
        }
    } // namespace timeline

    Timeline::Timeline(std::string name, const SequencerStyle* style)
        : Widget(std::move(name))
        , style_(*style)
    {
        clip_children = true;
    }

    Rect Timeline::lanes() const
    {
        const Rect& r = rect();
        return { r.x0, r.y0 + style_.ruler, r.x1, r.y1 };
    }

    Rect Timeline::bar(usize i) const
    {
        const Rect area = lanes();
        const TimelineShot& shot = shots[i];
        const bool dragged = dragging_ && picked == i;
        const f32 seconds = dragged ? dragging_->seconds : shot.seconds;
        const i32 lane = dragged ? dragging_->lane : shot.lane;
        const f32 x0 = timeline::x_at(area, view, seconds);
        const f32 x1 = std::max(timeline::x_at(area, view, seconds + shot.length), x0 + style_.bar_shortest);
        const f32 y0 = area.y0 + static_cast<f32>(lane) * style_.lane_height;
        return { x0, y0 + 1, x1, y0 + style_.lane_height - 1 };
    }

    void Timeline::on_press(Point p)
    {
        const Rect area = lanes();
        if (p.y < area.y0)
        {
            seeking_ = true;
            seek_ = std::max(timeline::seconds_at(area, view, p.x), 0.0f);
            return;
        }
        // The bar drawn last is on top, so it is the one pressed.
        for (usize i = shots.size(); i-- > 0;)
            if (contains(bar(i), p))
            {
                picked = i;
                pick_changed_ = true;
                grab_ = timeline::seconds_at(area, view, p.x) - shots[i].seconds;
                dragging_ = TimelinePlace { .shot = i, .seconds = shots[i].seconds, .lane = shots[i].lane };
                return;
            }
        pick_changed_ = picked.has_value();
        picked.reset();
        if (const auto lane = timeline::lane_at(area, style_.lane_height, timeline::lanes_for(shots, style_.least_lanes), p.y))
            add_ = TimelinePlace { .seconds = std::max(timeline::seconds_at(area, view, p.x), 0.0f), .lane = *lane };
    }

    void Timeline::on_drag(Point p)
    {
        const Rect area = lanes();
        if (seeking_)
            seek_ = std::max(timeline::seconds_at(area, view, p.x), 0.0f);
        if (!dragging_)
            return;
        dragging_->seconds = std::max(timeline::seconds_at(area, view, p.x) - grab_, 0.0f);
        const usize count = timeline::lanes_for(shots, style_.least_lanes);
        dragging_->lane = timeline::lane_at(area, style_.lane_height, count, std::max(p.y, area.y0)).value_or(static_cast<i32>(count) - 1);
    }

    void Timeline::on_release(Point, bool)
    {
        seeking_ = false;
        if (dragging_ && dragging_->shot < shots.size())
        {
            const TimelineShot& shot = shots[dragging_->shot];
            if (dragging_->seconds != shot.seconds || dragging_->lane != shot.lane)
                move_ = dragging_;
        }
        dragging_.reset();
    }

    bool Timeline::on_wheel(Point notches)
    {
        const f32 notch = notches.x != 0 ? notches.x : notches.y;
        view.first = std::max(view.first - notch * timeline::kScrollUnits * view.seconds_per_unit, 0.0f);
        return true;
    }

    bool Timeline::on_key(const KeyPress& key)
    {
        if (key.key != Key::Delete || !picked)
            return false;
        remove_ = true;
        return true;
    }

    void Timeline::draw(DrawContext& context) const
    {
        const Rect& r = rect();
        const Rect area = lanes();
        context.list.fill(r, style_.back);
        if (!context.list.push_clip(r))
            return;
        // 1. The lanes, every other one striped.
        const usize count = timeline::lanes_for(shots, style_.least_lanes);
        for (usize lane = 1; lane < count; lane += 2)
        {
            const f32 y = area.y0 + static_cast<f32>(lane) * style_.lane_height;
            context.list.fill({ area.x0, y, area.x1, y + style_.lane_height }, style_.stripe);
        }
        // 2. The music's waveform, round the middle of the lanes, a column a unit wide.
        if (show_wave && !wave.empty() && wave_step > 0)
        {
            const f32 middle = (area.y0 + area.y1) / 2;
            const f32 half = area.height() / 2;
            for (f32 x = area.x0; x < area.x1; x += 1)
            {
                const f32 seconds = timeline::seconds_at(area, view, x);
                const auto from = static_cast<usize>(std::max(seconds, 0.0f) / wave_step);
                const auto to = std::max(from + 1, static_cast<usize>(std::max(seconds + view.seconds_per_unit, 0.0f) / wave_step));
                if (from >= wave.size())
                    break;
                const f32 peak = *std::max_element(wave.begin() + static_cast<std::ptrdiff_t>(from), wave.begin() + static_cast<std::ptrdiff_t>(std::min(to, wave.size())));
                context.list.fill({ x, middle - peak * half, x + 1, middle + peak * half }, style_.wave);
            }
        }
        // 3. The ruler: a mark each second, a longer one with the time at a step that leaves room for it.
        const auto font = context.fonts.get(style_.font);
        constexpr std::array kLabelSteps { 1.0f, 2.0f, 5.0f, 10.0f, 30.0f, 60.0f, 120.0f, 300.0f };
        constexpr f32 kLabelRoom = 50; ///< Units between labelled marks, at the least
        const f32 label_step = *std::ranges::find_if(kLabelSteps, [&](f32 s) { return s / view.seconds_per_unit >= kLabelRoom || s == kLabelSteps.back(); });
        const f32 mark_step = view.seconds_per_unit > 0.2f ? label_step / 5 : 1.0f;
        for (f32 s = std::floor(view.first / mark_step) * mark_step; timeline::x_at(area, view, s) < r.x1; s += mark_step)
        {
            const f32 x = timeline::x_at(area, view, s);
            const bool labelled = std::fmod(s + 0.001f, label_step) < 0.01f;
            context.list.fill({ x, area.y0 - (labelled ? style_.ruler / 2 : style_.ruler / 4), x + 1, area.y0 }, style_.rule);
            if (labelled && font)
            {
                const auto whole = static_cast<i32>(std::lround(s));
                const std::string time = std::format("{}:{:02}", whole / 60, whole % 60);
                draw_text(&context.list, &*font, std::u16string(time.begin(), time.end()), { x + 2, r.y0, x + kLabelRoom, area.y0 - 2 }, { .colour = style_.rule_text, .vertical = Align::Centre });
            }
        }
        context.list.fill({ r.x0, area.y0 - 1, r.x1, area.y0 }, style_.rule);
        // 4. The shots' bars, the picked one outlined, with their names where they fit.
        for (usize i = 0; i < shots.size(); ++i)
        {
            const Rect b = bar(i);
            if (b.x1 < area.x0 || b.x0 > area.x1)
                continue;
            const Color fill = shots[i].tied ? style_.kinds.at(std::to_underlying(shots[i].kind)) : style_.untied;
            context.list.fill(b, fill);
            if (picked == i)
            {
                context.list.fill({ b.x0, b.y0, b.x1, b.y0 + 1 }, style_.picked);
                context.list.fill({ b.x0, b.y1 - 1, b.x1, b.y1 }, style_.picked);
                context.list.fill({ b.x0, b.y0, b.x0 + 1, b.y1 }, style_.picked);
                context.list.fill({ b.x1 - 1, b.y0, b.x1, b.y1 }, style_.picked);
            }
            if (font && b.width() >= style_.label_room)
                draw_text(&context.list, &*font, shots[i].label, { b.x0 + 3, b.y0, b.x1 - 2, b.y1 }, { .colour = style_.label, .vertical = Align::Centre });
        }
        // 5. The marker, where the show stands.
        const f32 x = timeline::x_at(area, view, marker);
        context.list.fill({ x - 1, r.y0, x + 1, r.y1 }, style_.marker);
        context.list.pop_clip();
    }

    SequencerWindow::SequencerWindow(std::string name, const SequencerStyle* style, std::u16string window_title, std::array<std::u16string, 6> help)
        : widgets::Window(std::move(name), style->window, style->size.x, style->size.y)
        , style_(*style)
    {
        title = std::move(window_title);
        resizable = true;
        min_size = style->min_size;
        // The buttons along the top, left to right, as the game's sequencer has them: the show's, then the view's.
        const f32 size = style_.button_size;
        const auto button = [&](std::string_view key, std::string icon, usize at, std::u16string tip) -> widgets::Button& {
            widgets::Button& b = content().add<widgets::Button>(std::string(key), style_.button, std::move(icon));
            b.tooltip = std::move(tip);
            b.icon_fit = size - 6;
            b.placement = { { 0, 0, 0, 0 }, { static_cast<f32>(at) * (size + style_.gap), 0, static_cast<f32>(at) * (size + style_.gap) + size, size } };
            return b;
        };
        play_ = &button("TT_GUI2_FireworkDisplayDialog_Play", "Fireworks_Small_Play", 0, std::move(help[0]));
        pause_ = &button("TT_GUI2_FireworkDisplayDialog_Pause", "Fireworks_Small_Pause", 1, std::move(help[1]));
        stop_ = &button("TT_GUI2_FireworkDisplayDialog_Stop", "Fireworks_Small_Stop", 2, std::move(help[2]));
        zoom_in_ = &button("TT_GUI2_FireworkDisplayDialog_IncreaseTimeScale", "Firework_Small_Plus", 4, std::move(help[3]));
        zoom_out_ = &button("TT_GUI2_FireworkDisplayDialog_DecreaseTimeScale", "Firework_Small_Minus", 5, std::move(help[4]));
        wave_ = &button("FireworkMaster_Wave_TT", "Firework_Wave_Icon", 7, std::move(help[5]));
        wave_->toggle = true;
        wave_->on = true;
        timeline_ = &content().add<Timeline>("FireworkMaster_Timeline_TT", &style_);
        timeline_->placement = { { 0, 0, 1, 1 }, { 0, size + style_.gap, 0, 0 } };
    }

    std::optional<SequencerWindow::Command> SequencerWindow::take_command()
    {
        if (play_->take_click())
            return Command::Play;
        if (pause_->take_click())
            return Command::Pause;
        if (stop_->take_click())
            return Command::Stop;
        return std::nullopt;
    }

    void SequencerWindow::set_playing(bool playing)
    {
        play_->kept_down = playing;
    }

    void SequencerWindow::update(const UpdateContext& context)
    {
        widgets::Window::update(context);
        if (zoom_in_->take_click())
            timeline_->view = timeline::zoomed(timeline_->view, 1 / timeline::kZoomStep);
        if (zoom_out_->take_click())
            timeline_->view = timeline::zoomed(timeline_->view, timeline::kZoomStep);
        if (wave_->take_click())
            timeline_->show_wave = wave_->on;
    }

    EffectPalette::EffectPalette(std::string name, const SequencerStyle* style, std::u16string window_title, std::array<std::u16string, 3> kinds, std::array<std::vector<std::u16string>, 3> effects, std::u16string ok)
        : widgets::Window(std::move(name), style->window, style->palette_size.x, style->palette_size.y)
    {
        title = std::move(window_title);
        constexpr std::array<std::string_view, 3> kPages { "Mixmaster_EffectType0", "Mixmaster_EffectType1", "Mixmaster_EffectType2" };
        constexpr f32 kOkHeight = 22;
        constexpr f32 kOkWidth = 70;
        tabs_ = &content().add<widgets::Tabs>("kinds", style->tabs);
        tabs_->placement = { { 0, 0, 1, 1 }, { 0, 0, 0, -(kOkHeight + style->gap) } };
        for (usize k = 0; k < kinds.size(); ++k)
        {
            widgets::ListBox& list = tabs_->add_page(std::string(kPages[k]), std::move(kinds[k])).add<widgets::ListBox>("FireworkMaster_ClickToAdd_TT", style->list, style->list_bar);
            list.items = std::move(effects[k]);
            lists_[k] = &list;
        }
        ok_ = &content().add<widgets::Button>("ok", style->button);
        ok_->text = std::move(ok);
        ok_->placement = { { 1, 1, 1, 1 }, { -kOkWidth, -kOkHeight, 0, 0 } };
        default_button = ok_;
    }

    void EffectPalette::update(const UpdateContext& context)
    {
        widgets::Window::update(context);
        widgets::ListBox& list = *lists_[tabs_->current()];
        const bool activated = list.take_activate();
        ok_->enabled = list.selected().has_value();
        if ((ok_->take_click() || activated) && list.selected())
            pick_ = Pick { .kind = static_cast<particles::ShotKind>(tabs_->current()), .effect = *list.selected() };
    }

    DisplaysWindow::DisplaysWindow(std::string name, const SequencerStyle* style, std::u16string window_title, std::array<std::u16string, 3> help, std::u16string music_help, std::vector<std::u16string> tunes)
        : widgets::Window(std::move(name), style->window, style->displays_size.x, style->displays_size.y)
    {
        title = std::move(window_title);
        const f32 size = style->button_size;
        const f32 gap = style->gap;
        displays_ = &content().add<widgets::ListBox>("displays", style->list, style->list_bar);
        displays_->placement = { { 0, 0, 0.5f, 1 }, { 0, 0, -gap / 2, -(size + gap) } };
        music_ = &content().add<widgets::ListBox>("FireworkMaster_SelectMusic_TT", style->list, style->list_bar);
        music_->placement = { { 0.5f, 0, 1, 1 }, { gap / 2, 0, 0, -(size + gap) } };
        music_->items = std::move(tunes);
        music_->tooltip = std::move(music_help);
        const auto button = [&](std::string_view key, std::string icon, usize at, std::u16string tip) -> widgets::Button* {
            widgets::Button& b = content().add<widgets::Button>(std::string(key), style->button, std::move(icon));
            b.tooltip = std::move(tip);
            b.icon_fit = size - 6;
            b.placement = { { 0, 1, 0, 1 }, { static_cast<f32>(at) * (size + gap), -size, static_cast<f32>(at) * (size + gap) + size, 0 } };
            return &b;
        };
        add_ = button("TT_FireworkDisplaysWindow_AddDisplay", "Box_Plus", 0, std::move(help[0]));
        remove_ = button("TT_FireworkDisplaysWindow_RemoveDisplay", "Box_Minus", 1, std::move(help[1]));
        edit_ = button("TT_FireworkDisplaysWindow_EditDisplay", "Firework_Icon", 2, std::move(help[2]));
    }

    void DisplaysWindow::set_displays(std::vector<std::u16string> names)
    {
        if (names == displays_->items)
            return;
        const auto kept = displays_->selected();
        displays_->items = std::move(names);
        displays_->select(kept && *kept < displays_->items.size() ? kept : std::nullopt);
    }

    void DisplaysWindow::set_music(std::optional<usize> tune)
    {
        if (tune != music_->selected())
            music_->select(tune);
    }

    std::optional<DisplaysWindow::Command> DisplaysWindow::take_command()
    {
        if (add_->take_click())
            return Command::Add;
        if (remove_->take_click())
            return Command::Remove;
        if (edit_->take_click() || displays_->take_activate())
            return Command::Edit;
        return std::nullopt;
    }

    std::optional<usize> DisplaysWindow::take_music()
    {
        if (!music_->take_change())
            return std::nullopt;
        return music_->selected();
    }

    void DisplaysWindow::update(const UpdateContext& context)
    {
        widgets::Window::update(context);
        remove_->enabled = displays_->selected().has_value();
        edit_->enabled = displays_->selected().has_value();
        music_->enabled = displays_->selected().has_value();
    }

} // namespace rct3::ui::screens::mixmaster
