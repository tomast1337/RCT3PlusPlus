// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/camera_path.hpp"

#include "core/types.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::park;

namespace
{
    /// Four keys at uneven times going round a corner and climbing, the view widening and rolling.
    std::array<CameraKey, 4> corner(Easing easing)
    {
        return { {
            { .time = { 0 }, .from = { 0, 10, 0 }, .at = { 0, 0, 20 }, .fov = 0.9f, .roll = 0, .easing = easing },
            { .time = { 1 }, .from = { 10, 12, 0 }, .at = { 10, 0, 20 }, .fov = 1.2f, .roll = 0.1f, .easing = easing },
            { .time = { 3 }, .from = { 20, 20, 10 }, .at = { 0, 0, 10 }, .fov = 0.6f, .roll = -0.2f, .easing = easing },
            { .time = { 4 }, .from = { 20, 30, 30 }, .at = { 5, 2, 0 }, .fov = 0.9f, .roll = 0, .easing = easing },
        } };
    }

    f32 apart(glm::vec3 a, glm::vec3 b)
    {
        return glm::length(a - b);
    }

    /// The eye's speed `time` into the flight, from either side, by small differences.
    glm::vec3 velocity(std::span<const CameraKey> keys, f32 time, f32 side)
    {
        constexpr f32 kStep = 1e-3f;
        const glm::vec3 a = sample_path(keys, { time + side * kStep }).from;
        const glm::vec3 b = sample_path(keys, { time + side * 2 * kStep }).from;
        return (b - a) / (side * kStep);
    }
} // namespace

TEST_CASE("a camera path passes through every key")
{
    for (const Easing easing : { Easing::Bezier, Easing::Linear, Easing::Constant, Easing::EaseIn, Easing::EaseOut, Easing::EaseInOut })
    {
        const auto keys = corner(easing);
        for (const CameraKey& k : keys)
        {
            const CameraPose p = sample_path(keys, k.time);
            CHECK(apart(p.from, k.from) < 1e-4f);
            CHECK(apart(p.at, k.at) < 1e-4f);
            CHECK(p.fov == doctest::Approx(k.fov));
            CHECK(p.roll == doctest::Approx(k.roll));
        }
    }
}

TEST_CASE("a camera path holds its ends before and after it")
{
    const auto keys = corner(Easing::Bezier);
    CHECK(apart(sample_path(keys, { -5 }).from, keys.front().from) < 1e-5f);
    CHECK(apart(sample_path(keys, { 50 }).at, keys.back().at) < 1e-5f);
    const std::array one { CameraKey { .time = { 2 }, .from = { 1, 2, 3 } } };
    CHECK(apart(sample_path(one, { 7 }).from, one[0].from) < 1e-5f);
}

TEST_CASE("automatic handles carry the speed through each key without a jolt")
{
    const auto keys = corner(Easing::Bezier);
    for (const f32 time : { 1.0f, 3.0f })
    {
        const glm::vec3 before = velocity(keys, time, -1);
        const glm::vec3 after = velocity(keys, time, 1);
        CHECK(apart(before, after) < 0.05f * glm::length(after) + 0.05f);
    }
    // Linear keys turn the corner sharply.
    const auto sharp = corner(Easing::Linear);
    CHECK(apart(velocity(sharp, 1, -1), velocity(sharp, 1, 1)) > 1);
}

TEST_CASE("a handle given on one side is mirrored to the other")
{
    auto keys = corner(Easing::Bezier);
    keys[1].from_handles.out = keys[1].from + glm::vec3(0, 5, 0);
    const glm::vec3 before = velocity(keys, 1, -1);
    const glm::vec3 after = velocity(keys, 1, 1);
    // Straight up on both sides, the same speed.
    CHECK(apart(glm::normalize(after), glm::vec3(0, 1, 0)) < 0.01f);
    CHECK(apart(before, after) < 0.05f * glm::length(after));
    // A handle on the curve leaving the key shapes it: the path bulges up past key 1.
    CHECK(sample_path(keys, { 1.5f }).from.y > sample_path(corner(Easing::Bezier), { 1.5f }).from.y);
}

TEST_CASE("easing starts and ends slowly where asked, and constant holds")
{
    const std::array<CameraKey, 2> line { {
        { .time = { 0 }, .from = { 0, 0, 0 } },
        { .time = { 2 }, .from = { 10, 0, 0 } },
    } };
    const auto with = [&](Easing e) {
        auto keys = line;
        keys[0].easing = e;
        return keys;
    };
    const auto ease_in_out = with(Easing::EaseInOut);
    // Next to nothing moved in the first and last hundredth of the time.
    CHECK(sample_path(ease_in_out, { 0.02f }).from.x < 0.01f);
    CHECK(sample_path(ease_in_out, { 1.98f }).from.x > 9.99f);
    CHECK(sample_path(ease_in_out, { 1 }).from.x == doctest::Approx(5));
    CHECK(sample_path(with(Easing::EaseIn), { 0.02f }).from.x < 0.01f);
    CHECK(sample_path(with(Easing::EaseIn), { 1.98f }).from.x < 9.9f);
    CHECK(sample_path(with(Easing::EaseOut), { 1.98f }).from.x > 9.99f);
    CHECK(sample_path(with(Easing::Linear), { 0.5f }).from.x == doctest::Approx(2.5f));
    CHECK(sample_path(with(Easing::Constant), { 1.99f }).from.x == doctest::Approx(0));
}

TEST_CASE("a pose becomes a camera whose eye and target are the pose's")
{
    const CameraPose pose { .from = { 3, 20, -4 }, .at = { 10, 1, 12 }, .fov = 0.5f, .roll = 0.2f };
    const ParkCamera c = posed(pose);
    CHECK(apart(eye(&c), pose.from) < 1e-3f);
    CHECK(apart(c.target, pose.at) < 1e-6f);
    CHECK(c.fov == doctest::Approx(0.5f));
    // Looking up is allowed too.
    const ParkCamera up = posed({ .from = { 0, 0, 0 }, .at = { 0, 5, 5 } });
    CHECK(up.pitch < 0);
    CHECK(apart(eye(&up), glm::vec3(0)) < 1e-3f);
}

TEST_CASE("a narrower field of view shows things larger, and roll turns the view")
{
    ParkCamera c { .target = { 0, 0, 0 }, .pitch = 0, .distance = 10 };
    const glm::vec4 side { 1, 0, 0, 1 };
    const auto across = [&](const ParkCamera& cam) {
        const glm::vec4 clip = view_projection(&cam, 1) * side;
        return glm::vec2(clip) / clip.w;
    };
    const f32 wide = std::abs(across(c).x);
    c.fov = 0.3f;
    CHECK(std::abs(across(c).x) > 2 * wide);
    c.roll = glm::half_pi<f32>();
    // Rolled a quarter turn, what was beside the target is above or below it.
    CHECK(std::abs(across(c).x) < 1e-4f);
    CHECK(std::abs(across(c).y) > 0);
}
