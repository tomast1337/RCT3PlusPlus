// SPDX-License-Identifier: GPL-3.0-or-later
//
// GUI skin items: which part of a texture draws a piece of the interface, as one rectangle or as a
// stretchable grid of rectangles. The record is a u32 kind, a pointer to the texture item the pixels come from
// and a pointer to the list of i32 coordinates (null for the whole-texture kind).
#pragma once

#include "core/types.hpp"
#include "ovl/overlay.hpp"

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace rct3::ovl
{

    /// How a skin item cuts up its texture. Values of `GuiSkin::kind` seen in files.
    enum class GuiSkinKind : u32
    {
        Rect = 0, ///< One rectangle: x0, y0, x1, y1
        /// Not a special fill mode: the rectangle covering the whole texture, so no coordinates are stored. The
        /// engine treats it as Rect with the corners at the origin and the texture size. A single item in a full
        /// install uses it, over a plain colour texture, so it draws a solid fill.
        WholeTexture = 1,
        NinePatch = 2,       ///< Four x lines then four y lines: a 3 x 3 grid
        Frame = 3,           ///< Same lines as NinePatch, the centre cell is not drawn
        HorizontalThree = 4, ///< Four x lines then two y lines: three cells side by side
        VerticalThree = 5,   ///< Two x lines then four y lines: three cells stacked
    };

    struct GuiSkin
    {
        u32 kind = 0;             ///< A `GuiSkinKind` value
        std::string_view texture; ///< "tex" item the coordinates refer to. Empty when not referenced.
        /// Texture coordinates in pixels, in the order the kind lists them: 4, 0, 8, 8, 6 or 6 values. Pixels
        /// count from the top left of the image, which is stored bottom row first: texture coordinates are
        /// u = x / width and v = 1 - y / height. A rectangle whose y values are swapped mirrors the piece in that
        /// direction.
        std::vector<i32> coordinates;
    };

    struct GuiSkinItem
    {
        std::string_view name;       ///< Symbol name without the tag
        std::optional<GuiSkin> skin; ///< Nothing when the kind is unknown or the coordinates are unreadable
    };

    /// GUI skin items of one part of an overlay: pointer symbols tagged "gsi". Views in the result point
    /// into the overlay's bytes.
    [[nodiscard]] std::vector<GuiSkinItem> read_gui_skins(const Overlay& overlay, const Part& part);

} // namespace rct3::ovl
