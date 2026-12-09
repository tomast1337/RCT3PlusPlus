// SPDX-License-Identifier: GPL-3.0-or-later
//
// The panel shown while the view rides along in a car, the only one on screen then: in the bottom-right
// corner, a line naming the ride, the train, the car and the kind of camera, and under it buttons to pin the
// panel, to leave, to change to the next kind of camera, and to step to the previous or next camera of that
// kind on the train and to the previous or next train. A step there is
// nowhere to go to is greyed out.
//
// Once the pointer has been still a while the panel slides down out of sight, unless it is pinned or the
// pointer is over it, and it slides back up as soon as the pointer moves. The owner tells it how far the
// pointer moved each frame, and takes what the player asked for with take_action().
//
// The DartCam's sights cover the whole view behind the panel: a round scope, square in the middle, in four quarters,
// and the screen dark on either side of it. They let the pointer through to the view, which aims and fires.
#pragma once

#include "core/types.hpp"
#include "ui/string_table.hpp"
#include "ui/widgets/button.hpp"
#include "ui/widgets/label.hpp"
#include "ui/widgets/panel.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace rct3::ui::screens::park_view
{

    struct RideCameraPanelStyle
    {
        std::string back;   ///< Behind the whole panel
        std::string button; ///< Each button's face
        std::string pin;    ///< To pin it
        std::string unpin;  ///< Pinned, to let it hide again
        std::string leave;
        /// By park::object::RideEye the nose, front seat and rear seat cameras, then a flat ride's seats and its fixed
        /// cameras (kFlatSeatType, kFlatFixedType).
        std::array<std::string, 5> types;
        /// Previous camera, next camera, previous train, next train; and the same with nowhere to go.
        std::array<std::string, 4> steps;
        std::array<std::string, 4> no_steps;
        Color text_colour = hex("#ffffff");
    };

    inline constexpr usize kFlatSeatType = 3;  ///< Of RideCameraPanelStyle::types, a flat ride's seats
    inline constexpr usize kFlatFixedType = 4; ///< And its fixed cameras

    enum class RideCameraAction : u8
    {
        Leave,
        PreviousCamera,
        NextCamera,
        PreviousTrain,
        NextTrain,
        ChangeType, ///< To the next kind of camera
    };

    namespace ride_camera_panel
    {
        inline constexpr units::Seconds kStill { 3 };       ///< The pointer still this long, it hides
        inline constexpr units::Seconds kSlide { 0.3f };    ///< To slide fully in or out
        inline constexpr units::Pixels kWakeDistance { 2 }; ///< The pointer moves in a frame to bring it back
    } // namespace ride_camera_panel

    /// Whether the ride camera's step buttons have anywhere to go.
    struct RideCameraSteps
    {
        bool cameras = false; ///< Other cameras on the train
        bool trains = false;  ///< Other trains
    };

    struct DartCamSightsStyle
    {
        /// The scope's top left, top right, bottom left and bottom right quarters.
        std::array<std::string, 4> quarters;
        std::string back; ///< Either side of the scope
    };

    /// The DartCam's sights over the whole of its rect.
    class DartCamSights : public Widget
    {
    public:
        DartCamSights(std::string name, DartCamSightsStyle style);

        [[nodiscard]] bool takes_pointer() const override
        {
            return false;
        }
        void draw(DrawContext& context) const override;

    private:
        DartCamSightsStyle style_;
    };

    class RideCameraPanel : public Widget
    {
    public:
        RideCameraPanel(std::string name, RideCameraPanelStyle style, const StringTable* strings);

        /// What its line says, and where its buttons can `step`; the train buttons name what they step to as
        /// `noun` (a train, or on a flat ride a ride). `next_type` is the
        /// kind of camera the type button changes to, by park::object::RideEye, named `next_name`; nothing when the train
        /// has one kind.
        void show(std::u16string info, RideCameraSteps steps, std::u16string_view noun, std::optional<usize> next_type = std::nullopt, std::u16string_view next_name = { });
        /// The pointer moved `distance` units since the last update.
        void pointer_moved(f32 distance);
        /// What a button asked for since the last call.
        [[nodiscard]] std::optional<RideCameraAction> take_action()
        {
            return std::exchange(asked_, std::nullopt);
        }
        /// 1 fully in sight, 0 out of it.
        [[nodiscard]] f32 shown() const
        {
            return shown_;
        }
        [[nodiscard]] bool pinned() const
        {
            return pin_->on;
        }
        [[nodiscard]] const widgets::Label& info() const
        {
            return *info_;
        }
        [[nodiscard]] widgets::Button& button(RideCameraAction action) const
        {
            return *buttons_.at(static_cast<usize>(action));
        }
        [[nodiscard]] widgets::Button& pin() const
        {
            return *pin_;
        }

        [[nodiscard]] bool takes_pointer() const override
        {
            return true;
        }
        void update(const UpdateContext& context) override;

    private:
        RideCameraPanelStyle style_;
        const StringTable& strings_;
        widgets::Label* info_ = nullptr;
        widgets::Button* pin_ = nullptr;
        std::array<widgets::Button*, 6> buttons_ { }; ///< By RideCameraAction
        std::optional<RideCameraAction> asked_;
        f32 shown_ = 1;
        units::Seconds still_; ///< How long the pointer has been still
    };

} // namespace rct3::ui::screens::park_view
