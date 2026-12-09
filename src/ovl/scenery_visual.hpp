// SPDX-License-Identifier: GPL-3.0-or-later
//
// Scenery item visuals: how a scenery item looks, as a list of levels of detail that each draw a static
// shape, a bone shape or a billboard.
#pragma once

#include "core/types.hpp"
#include "ovl/overlay.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace rct3::ovl
{

    /// Values of `SceneryVisualLod::mesh_type` seen in files.
    enum class LodMeshType : u32
    {
        StaticShape = 0,
        BoneShape = 3,
        Billboard = 4,
    };

    struct SceneryVisualLod
    {
        u32 mesh_type = 0;             ///< A `LodMeshType` value, other values are kept as read
        std::string_view name;         ///< Name of this level, a string in the file
        std::string_view static_shape; ///< "shs" item, for static shapes
        std::string_view bone_shape;   ///< "bsh" item, for bone shapes
        std::string_view texture;      ///< "ftx" item, for billboards
        std::string_view style;        ///< "txs" item, for billboards (always the standard billboard style)
        /// Billboard size. 1 x 1 for the other types.
        f32 width = 0;
        f32 height = 0;
        /// Texture rectangle as {u0, u1, v0, v1}, {0, 1, 0, 1} for the other types.
        std::array<f32, 4> texcoords { };
        /// Farthest view distance at which this level is still drawn, in world units. How the
        /// value combines with the object's size and the view setting is not confirmed. Levels are listed from
        /// the most to the least detailed and the values grow along the list in all but a few items; the last
        /// level of a multi-level item is usually a large value (hundreds to thousands) so it covers the rest.
        f32 distance = 0;
        std::vector<std::string_view> animations; ///< "ban" items, for bone shapes
    };

    struct SceneryVisual
    {
        /// Bit mask. What carries each bit in a full install:
        ///
        ///   bit           seen on                                     notes
        ///   0x1           bushes, trees, light glows                  217 items, about half also sway
        ///   0x2           litter, track data pieces, vomit and such   58 items, none sway
        ///   0x4           trees and bushes                            70 items, 60 of them swaying
        ///   0x10..0x40    stalls, buildings, crates                   together, as 0x70 or 0x60
        ///   0x800         trains and carriage parts                   25 items
        ///   0x1000        one item, a giant ferris wheel              handled apart when the level of detail is chosen
        ///   1 << 24       every item of version-4 files               the first expansion
        ///   1 << 25       every item of version-5 files               the second expansion
        ///
        /// The plant bits (0x1, 0x4) go with a non-zero `sway`, a brightness below 1 and a scale variation. The
        /// groups 0x2, 0x4 and 0x70 fit what the objects are, but the engine's use of them was not confirmed
        /// beyond 0x1000, so they describe the data, not behaviour.
        u32 flags = 0;
        f32 sway = 0;            ///< 0 for static items, 0.1 to 0.2 for plants
        f32 brightness = 0;      ///< 1, or 0.6 to 0.8 for plants
        f32 scale_variation = 0; ///< 0, or 0.35 to 0.4 for plants
        std::vector<SceneryVisualLod> lods;
    };

    struct SceneryVisualItem
    {
        std::string_view name;               ///< Symbol name without the tag
        std::optional<SceneryVisual> visual; ///< Nothing when any part of the structure is unreadable
    };

    /// Scenery item visuals of one part of an overlay: pointer symbols tagged "svd". Views in the result
    /// point into the overlay's bytes.
    [[nodiscard]] std::vector<SceneryVisualItem> read_scenery_visuals(const Overlay* overlay, const Part* part);

} // namespace rct3::ovl
