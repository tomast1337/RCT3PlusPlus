// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/park_view/camera_recorder.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"

#include <format>
#include <utility>

namespace rct3::ui::screens::park_view
{

    std::expected<std::unique_ptr<Widget>, std::string> build_camera_recorder(const InterfaceLayout* layout, const StringTable* strings)
    {
        const BuildContext context { .strings = strings };
        auto held = build_part(layout, kCameraRecorderPart, &context);
        if (!held)
            return held;
        if ((*held)->placement.offsets.width() <= 0 || (*held)->placement.offsets.height() <= 0)
            return std::unexpected(std::format("{} needs a size", kCameraRecorderPart));
        for (const std::string_view button : kRecorderButtons)
            if (!(*held)->find_as<widgets::Button>(button))
                return std::unexpected(std::format("{} needs a button named {}", kCameraRecorderPart, button));
        if (!(*held)->find_as<widgets::ListBox>(kRecorderFlights))
            return std::unexpected(std::format("{} needs a list named {}", kCameraRecorderPart, kRecorderFlights));
        if (!(*held)->find_as<widgets::EditBox>(kRecorderName))
            return std::unexpected(std::format("{} needs a text_input named {}", kCameraRecorderPart, kRecorderName));
        if (const auto smoothing = (*held)->find_as<widgets::Button>(kRecorderSmoothing); !smoothing || !smoothing->toggle)
            return std::unexpected(std::format("{} needs a toggle button named {}", kCameraRecorderPart, kRecorderSmoothing));
        return held;
    }

    CameraRecorderWindow::CameraRecorderWindow(std::string name, const widgets::WindowStyle* style, std::unique_ptr<Widget> held, std::u16string window_title, std::array<std::u16string, static_cast<usize>(RecorderCommand::Count_)> texts, std::u16string smoothing_text)
        : widgets::Window(std::move(name), *style, held->placement.offsets.width() + style->content_inset.x0 + style->content_inset.x1, held->placement.offsets.height() + style->content_inset.y0 + style->content_inset.y1)
    {
        title = std::move(window_title);
        Widget& body = content();
        while (!held->children().empty())
            body.adopt(held->remove(held->children().front().get()));
        for (usize i = 0; i < buttons_.size(); ++i)
        {
            buttons_[i] = core::as_pointer(body.find_as<widgets::Button>(kRecorderButtons[i]));
            // Buttons with a picture keep it; the rest show their word.
            if (buttons_[i]->icon.empty())
                buttons_[i]->text = std::move(texts[i]);
        }
        buttons_[static_cast<usize>(RecorderCommand::Record)]->toggle = true;
        flights_ = core::as_pointer(body.find_as<widgets::ListBox>(kRecorderFlights));
        name_box_ = core::as_pointer(body.find_as<widgets::EditBox>(kRecorderName));
        smoothing_ = core::as_pointer(body.find_as<widgets::Button>(kRecorderSmoothing));
        smoothing_->text = std::move(smoothing_text);
        smoothing_->on = true;
    }

    void CameraRecorderWindow::set_flights(std::vector<std::u16string> names)
    {
        if (names == flights_->items)
            return;
        const auto kept = flights_->selected();
        flights_->items = std::move(names);
        flights_->select(kept && *kept < flights_->items.size() ? kept : std::nullopt);
    }

    void CameraRecorderWindow::pick(std::optional<usize> flight)
    {
        if (flight != flights_->selected())
            flights_->select(flight);
    }

    void CameraRecorderWindow::show_name(const std::u16string& name)
    {
        if (!name_box_->has_keyboard_focus() && name_box_->text != name)
            name_box_->text = name;
    }

    bool CameraRecorderWindow::smoothing() const
    {
        return smoothing_->on;
    }

    void CameraRecorderWindow::show(RecorderState state)
    {
        buttons_[static_cast<usize>(RecorderCommand::Record)]->on = state.recording;
        buttons_[static_cast<usize>(RecorderCommand::Play)]->kept_down = state.playing && !state.paused;
        buttons_[static_cast<usize>(RecorderCommand::Pause)]->kept_down = state.paused;
    }

    std::optional<RecorderCommand> CameraRecorderWindow::take_command()
    {
        for (usize i = 0; i < buttons_.size(); ++i)
            if (buttons_[i]->take_click())
                return static_cast<RecorderCommand>(i);
        return std::nullopt;
    }

    void CameraRecorderWindow::update(const UpdateContext& context)
    {
        widgets::Window::update(context);
        const bool picked = flights_->selected().has_value();
        for (const RecorderCommand c : { RecorderCommand::Play, RecorderCommand::Pause, RecorderCommand::Stop, RecorderCommand::Delete, RecorderCommand::Save })
            buttons_[static_cast<usize>(c)]->enabled = picked;
        buttons_[static_cast<usize>(RecorderCommand::Load)]->enabled = !name_box_->text.empty();
    }

} // namespace rct3::ui::screens::park_view
