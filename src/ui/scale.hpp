// SPDX-License-Identifier: GPL-3.0-or-later
//
// Choosing how big the interface is drawn. The art is pixel art made for screens around 1024 x 768, so
// whole-number scales keep it sharp: a 1080p window draws it at 1, 1440p at 2, 4K at 3. The user may
// choose a scale instead (interface_scale in the settings file).
#pragma once

#include "core/types.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace rct3::ui
{

    /// Height in pixels that one step of automatic scale covers.
    inline constexpr f32 kScaleStepHeight = 720;

    /// Whole-number scale for a window `height` pixels tall; at least 1.
    [[nodiscard]] inline f32 auto_scale(f32 height)
    {
        return std::max(1.0f, std::floor(height / kScaleStepHeight));
    }

    /// The scale the user chose, else the automatic one for a screen `height` pixels tall, drawn at `render`
    /// times the window's pixels: the interface keeps its size in the window whatever the render scale.
    [[nodiscard]] inline f32 interface_scale(f32 height, std::optional<f32> chosen, f32 render = 1)
    {
        return chosen.value_or(auto_scale(height / render)) * render;
    }

    /// The 3D render scale the player chose (a share of the window's pixels), split between the screen and the
    /// park's 3D view on it. The screen, which the interface draws on, never has fewer pixels than the window, so
    /// the interface stays sharp; above 1 the whole picture draws at more pixels and is shrunk to the window.
    /// Below 1 the 3D view draws at `world` of the screen's sides and is stretched over it.
    struct RenderScales
    {
        f32 screen = 1;
        f32 world = 1;
    };

    [[nodiscard]] inline RenderScales split_render_scale(f32 chosen)
    {
        return { std::max(1.0f, chosen), std::min(1.0f, chosen) };
    }

    /// The 3D view's share of the screen's sides at each Upscaling preset after off: native, quality, balanced and
    /// performance. The ratios AMD gives its FidelityFX Super Resolution 1 presets (1, 1.5, 1.7 and 2 times).
    inline constexpr std::array<f32, 4> kUpscaleShares { 1.0f, 1 / 1.5f, 1 / 1.7f, 0.5f };

    /// The scales for the Upscaling option's `preset` (0 off), else for the 3D render scale `chosen`: a preset draws
    /// the screen at the window's pixels and the 3D view at its share of them.
    [[nodiscard]] inline RenderScales render_scales(usize preset, f32 chosen)
    {
        if (preset > 0 && preset <= kUpscaleShares.size())
            return { 1, kUpscaleShares[preset - 1] };
        return split_render_scale(chosen);
    }

    /// `pixels` at `scale` of them, rounded, at least 1.
    [[nodiscard]] inline u32 scaled_pixels(u32 pixels, f32 scale)
    {
        return std::max(1u, static_cast<u32>(std::lround(static_cast<f32>(pixels) * scale)));
    }

} // namespace rct3::ui
