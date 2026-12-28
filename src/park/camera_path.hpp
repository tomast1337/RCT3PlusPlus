// SPDX-License-Identifier: GPL-3.0-or-later
//
// A flight of the overhead camera through keyed views, as an animation tool keys one. Each key says when it
// is reached (seconds from the start), where the eye is, what it looks at, how wide the view is and how far it
// is rolled. Between keys the eye and the point looked at follow cubic Bezier curves that pass through every
// key. A handle left out is automatic: it points along the way from the key before to the key after, a third
// of its segment long, weighed by the keys' times, so the motion goes on through each key without a jolt in
// its speed. A handle given on one side only is mirrored to the other, keeping that smoothness. The width and
// the roll follow the same automatic curves. Each key's easing says how the time to the next key is spent.
#pragma once

#include "core/types.hpp"
#include "math/glm.hpp"
#include "park/camera.hpp"
#include "units/units.hpp"

#include <cstdint>
#include <optional>
#include <span>

namespace rct3::park
{

    /// How the time from a key to the next is spent.
    enum class Easing : u8
    {
        Bezier,    ///< Along the curve at the pace the automatic handles give, going on smoothly through the keys
        Linear,    ///< Straight to the next key at an even speed
        Constant,  ///< Held until the next key, then a cut
        EaseIn,    ///< Along the curve, starting slowly
        EaseOut,   ///< Along the curve, ending slowly
        EaseInOut, ///< Along the curve, starting and ending slowly
    };

    /// A key's Bezier handles for one curve, as points in the park; none for an automatic one.
    struct PathHandles
    {
        std::optional<glm::vec3> in { };  ///< Coming from the key before
        std::optional<glm::vec3> out { }; ///< Going on to the next key
    };

    struct CameraKey
    {
        units::Seconds time { }; ///< From the flight's start; keys come in time order
        glm::vec3 from { 0.0f }; ///< The eye
        glm::vec3 at { 0.0f };   ///< The point looked at
        f32 fov = kFieldOfView;  ///< Radians, vertical
        f32 roll = 0;            ///< Radians round the way it looks
        Easing easing = Easing::Bezier;
        PathHandles from_handles { };
        PathHandles at_handles { };
    };

    /// What a flight shows at one moment.
    struct CameraPose
    {
        glm::vec3 from { 0.0f };
        glm::vec3 at { 0.0f };
        f32 fov = kFieldOfView;
        f32 roll = 0;
    };

    /// The view `keys` (at least one) show `time` into the flight: the first key's before it, the last key's after.
    [[nodiscard]] CameraPose sample_path(std::span<const CameraKey> keys, units::Seconds time);
    /// The overhead camera showing `pose`, free of the tilt's and distance's limits. It stops just short of
    /// looking straight up or down, where the view has no up.
    [[nodiscard]] ParkCamera posed(CameraPose pose);

} // namespace rct3::park
