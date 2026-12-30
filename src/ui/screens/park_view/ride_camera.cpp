// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/park_view/ride_camera.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "ui/placement.hpp"
#include "ui/skin/library.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace rct3::ui::screens::park_view
{

    namespace
    {
        /// The buttons' names in the part, and their help, by RideCameraAction.
        constexpr std::array<std::string_view, 6> kHelp { "RidecamGUI_Exit", "RidecamGUI_PrevCam", "RidecamGUI_NextCam", "RidecamGUI_PrevTrain", "RidecamGUI_NextTrain", "RidecamGUI_Type" };
    } // namespace

    DartCamSights::DartCamSights(std::string name, DartCamSightsStyle style)
        : Widget(std::move(name))
        , style_(std::move(style))
    {
        placement = { { 0, 0, 1, 1 }, { 0, 0, 0, 0 } };
    }

    void DartCamSights::draw(DrawContext& context) const
    {
        const Rect r = rect();
        const f32 side = std::min(r.width(), r.height());
        const f32 x0 = std::round(r.x0 + (r.width() - side) / 2);
        const f32 y0 = std::round(r.y0 + (r.height() - side) / 2);
        const f32 half = std::round(side / 2);
        for (usize i = 0; i < style_.quarters.size(); ++i)
        {
            const f32 x = x0 + (i % 2 == 0 ? 0 : half);
            const f32 y = y0 + (i < 2 ? 0 : half);
            skin::draw_skin(&context.list, context.skins.find(style_.quarters[i]), { x, y, x + half, y + half });
        }
        const auto back = context.skins.find(style_.back);
        if (x0 > r.x0)
        {
            skin::draw_skin(&context.list, back, { r.x0, r.y0, x0, r.y1 });
            skin::draw_skin(&context.list, back, { x0 + 2 * half, r.y0, r.x1, r.y1 });
        }
        if (y0 > r.y0)
        {
            skin::draw_skin(&context.list, back, { r.x0, r.y0, r.x1, y0 });
            skin::draw_skin(&context.list, back, { r.x0, y0 + 2 * half, r.x1, r.y1 });
        }
    }

    std::expected<std::unique_ptr<Widget>, std::string> build_ride_camera_panel(const InterfaceLayout* layout, const StringTable* strings)
    {
        const BuildContext context { .strings = strings };
        auto held = build_part(layout, kRideCameraPart, &context);
        if (!held)
            return held;
        if ((*held)->placement.offsets.width() <= 0 || (*held)->placement.offsets.height() <= 0)
            return std::unexpected(std::format("{} needs a size", kRideCameraPart));
        if (!(*held)->find("info") || dynamic_cast<const widgets::Label*>(&*(*held)->find("info")) == nullptr)
            return std::unexpected(std::format("{} needs a label named info", kRideCameraPart));
        if (!(*held)->find("pin") || dynamic_cast<const widgets::Button*>(&*(*held)->find("pin")) == nullptr)
            return std::unexpected(std::format("{} needs a button named pin", kRideCameraPart));
        for (const std::string_view button : kHelp)
        {
            if (!(*held)->find(button) || dynamic_cast<const widgets::Button*>(&*(*held)->find(button)) == nullptr)
                return std::unexpected(std::format("{} needs a button named {}", kRideCameraPart, button));
        }
        return held;
    }

    RideCameraPanel::RideCameraPanel(std::string name, RideCameraPanelStyle style, std::unique_ptr<Widget> held, const StringTable* strings)
        : Widget(std::move(name))
        , style_(std::move(style))
        , strings_(*strings)
        , home_(held->placement)
    {
        placement = home_;
        while (!held->children().empty())
            adopt(held->remove(held->children().front().get()));
        info_ = core::as_pointer(find_as<widgets::Label>("info"));
        info_->style.colour = style_.text_colour;
        pin_ = core::as_pointer(find_as<widgets::Button>("pin"));
        for (usize i = 0; i < buttons_.size(); ++i)
            buttons_[i] = core::as_pointer(find_as<widgets::Button>(kHelp[i]));
        buttons_[5]->enabled = false;
    }

    void RideCameraPanel::show(std::u16string info, RideCameraSteps steps, std::u16string_view noun, std::optional<usize> next_type, std::u16string_view next_name)
    {
        // The text of `key` with `with` in place of its mark, as in "Change to # camera".
        const auto marked = [&](std::string_view key, std::u16string_view with) {
            std::u16string help(strings_.get(key));
            if (const auto mark = help.find(u'#'); mark != std::u16string::npos)
                help.replace(mark, 1, with);
            return help;
        };
        info_->text = std::move(info);
        widgets::Button& type = *buttons_[5];
        type.enabled = next_type && *next_type < style_.types.size();
        if (type.enabled)
        {
            type.icon = style_.types[*next_type];
            type.tooltip = marked(kHelp[5], next_name);
        }
        for (usize step = 0; step < style_.steps.size(); ++step)
        {
            widgets::Button& b = *buttons_[step + 1];
            b.enabled = step < 2 ? steps.cameras : steps.trains;
            b.icon = b.enabled ? style_.steps[step] : style_.no_steps[step];
            if (step < 2)
                b.tooltip = strings_.get(b.enabled ? kHelp[step + 1] : "RidecamGUI_DisabledCamera");
            else
                b.tooltip = marked(b.enabled ? (step == 2 ? "RidecamGUI_PrevRide" : "RidecamGUI_NextRide") : "RidecamGUI_DisabledTrain", noun);
        }
    }

    void RideCameraPanel::pointer_moved(f32 distance)
    {
        if (distance > ride_camera_panel::kWakeDistance.value)
            still_ = { };
    }

    void RideCameraPanel::update(const UpdateContext& context)
    {
        for (usize i = 0; i < buttons_.size(); ++i)
            if (buttons_[i]->take_click())
                asked_ = static_cast<RideCameraAction>(i);
        if (pin_->take_click())
            pin_->tooltip = strings_.get(pin_->on ? "RidecamGUI_UnStick" : "RidecamGUI_Stick");
        pin_->icon = pin_->on ? style_.unpin : style_.pin;

        still_ += context.elapsed;
        const bool wanted = pin_->on || hovered() || still_ < ride_camera_panel::kStill;
        const f32 step = context.elapsed.value / ride_camera_panel::kSlide.value;
        shown_ = std::clamp(shown_ + (wanted ? step : -step), 0.0f, 1.0f);
        // Eased, so it slows as it comes to rest at either end.
        const f32 eased = shown_ * (2 - shown_);
        // Down out of sight by its own height, wherever it rests.
        const f32 down = (1 - eased) * home_.offsets.height();
        placement = home_;
        placement.offsets.y0 += down;
        placement.offsets.y1 += down;
    }

} // namespace rct3::ui::screens::park_view
