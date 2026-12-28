// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/camera_path.hpp"

#include "core/types.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace rct3::park
{

    namespace
    {
        /// Short of a quarter turn: the most `posed` tilts, so the view keeps an up.
        constexpr f32 kMostPosedPitch = glm::half_pi<f32>() - 0.01f;

        /// One curve the keys carry: the eye, the point looked at, or the width and roll as x and y.
        enum class Curve : u8
        {
            From,
            At,
            Lens,
        };

        glm::vec3 point(const CameraKey* key, Curve curve)
        {
            return curve == Curve::From ? key->from : curve == Curve::At ? key->at : glm::vec3(key->fov, key->roll, 0);
        }

        /// A key's side a handle is on.
        enum class Side : u8
        {
            In,  ///< Coming from the key before
            Out, ///< Going on to the next key
        };

        PathHandles handles(const CameraKey* key, Curve curve)
        {
            return curve == Curve::From ? key->from_handles : curve == Curve::At ? key->at_handles : PathHandles { };
        }

        /// Seconds from key `i` to the next.
        f32 span(std::span<const CameraKey> keys, usize i)
        {
            return keys[i + 1].time.value - keys[i].time.value;
        }

        /// How fast `curve` goes from key `i` to the next, a second; nothing over a segment of no time.
        glm::vec3 slope(std::span<const CameraKey> keys, usize i, Curve curve)
        {
            const f32 seconds = span(keys, i);
            return seconds > 0 ? (point(&keys[i + 1], curve) - point(&keys[i], curve)) / seconds : glm::vec3(0.0f);
        }

        /// The speed an automatic handle gives `curve` through key `i`: the slopes either side weighed so the
        /// nearer key in time counts more (the parabola through the three keys); one slope at the ends.
        glm::vec3 auto_velocity(std::span<const CameraKey> keys, usize i, Curve curve)
        {
            const usize last = keys.size() - 1;
            if (i == 0)
                return slope(keys, 0, curve);
            if (i == last)
                return slope(keys, last - 1, curve);
            const f32 before = span(keys, i - 1);
            const f32 after = span(keys, i);
            if (before + after <= 0)
                return glm::vec3(0.0f);
            return (slope(keys, i - 1, curve) * after + slope(keys, i, curve) * before) / (before + after);
        }

        /// Key `i`'s handle for `curve` on `side`.
        glm::vec3 handle(std::span<const CameraKey> keys, usize i, Curve curve, Side side)
        {
            const bool ahead = side == Side::Out;
            const PathHandles given = handles(&keys[i], curve);
            const glm::vec3 p = point(&keys[i], curve);
            const std::optional<glm::vec3> own = ahead ? given.out : given.in;
            const std::optional<glm::vec3> other = ahead ? given.in : given.out;
            const f32 mine = ahead ? span(keys, i) : span(keys, i - 1);
            if (own)
                return *own;
            // Mirrored, its length scaled by the segments' times, so the speed through the key stays the same.
            const bool has_other_side = ahead ? i > 0 : i + 1 < keys.size();
            const f32 theirs = !has_other_side ? 0 : ahead ? span(keys, i - 1) : span(keys, i);
            if (other && theirs > 0)
                return p - (*other - p) * (mine / theirs);
            return p + auto_velocity(keys, i, curve) * ((ahead ? mine : -mine) / 3);
        }

        glm::vec3 bezier(glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d, f32 u)
        {
            const f32 v = 1 - u;
            return a * (v * v * v) + b * (3 * v * v * u) + c * (3 * v * u * u) + d * (u * u * u);
        }
    } // namespace

    CameraPose sample_path(std::span<const CameraKey> keys, units::Seconds time)
    {
        const auto pose_of = [](const CameraKey& k) { return CameraPose { .from = k.from, .at = k.at, .fov = k.fov, .roll = k.roll }; };
        if (keys.empty())
            return { };
        if (time <= keys.front().time)
            return pose_of(keys.front());
        if (time >= keys.back().time)
            return pose_of(keys.back());
        // The segment holding `time`: the last key not after it.
        const auto next = std::ranges::upper_bound(keys, time, { }, &CameraKey::time);
        const auto i = static_cast<usize>(next - keys.begin()) - 1;
        const f32 s = (time.value - keys[i].time.value) / span(keys, i);
        const Easing easing = keys[i].easing;
        if (easing == Easing::Constant)
            return pose_of(keys[i]);
        const f32 u = easing == Easing::EaseIn ? s * s : easing == Easing::EaseOut ? 1 - (1 - s) * (1 - s) : easing == Easing::EaseInOut ? s * s * (3 - 2 * s) : s;
        const auto along = [&](Curve curve) {
            const glm::vec3 a = point(&keys[i], curve);
            const glm::vec3 d = point(&keys[i + 1], curve);
            return easing == Easing::Linear ? glm::mix(a, d, s) : bezier(a, handle(keys, i, curve, Side::Out), handle(keys, i + 1, curve, Side::In), d, u);
        };
        const glm::vec3 lens = along(Curve::Lens);
        return { .from = along(Curve::From), .at = along(Curve::At), .fov = lens.x, .roll = lens.y };
    }

    ParkCamera posed(CameraPose pose)
    {
        ParkCamera c { .target = pose.at, .fov = pose.fov, .roll = pose.roll };
        const glm::vec3 d = pose.at - pose.from;
        const f32 length = glm::length(d);
        if (length <= 0)
            return c;
        c.yaw = std::atan2(d.x, d.z);
        c.pitch = std::clamp(std::asin(std::clamp(-d.y / length, -1.0f, 1.0f)), -kMostPosedPitch, kMostPosedPitch);
        c.distance = length;
        return c;
    }

} // namespace rct3::park
