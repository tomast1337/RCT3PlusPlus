// SPDX-License-Identifier: GPL-3.0-or-later
//
// Static shapes: fixed 3D models made of meshes, plus named attachment points (effects). Bone shapes
// (ovl/bone_shape.hpp) use the same per-mesh fields, described here.
#pragma once

#include "core/types.hpp"
#include "ovl/overlay.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace rct3::ovl
{

    /// Bytes of one vertex: position, normal, a packed colour and a texture coordinate pair.
    inline constexpr usize kShapeVertexSize = 36;

    struct ShapeVertex
    {
        std::array<f32, 3> position { };
        std::array<f32, 3> normal { }; ///< Unit length in every file seen
        /// Vertex colour, four bytes in file order (blue, green, red, alpha), in the same place in bone shapes.
        /// Alpha is 255 in every file seen and almost all vertices are white (99.95 percent of the 1.4 million
        /// bone-shape vertices of a full install); the rest are a few tints (black, grey, a handful of saturated
        /// colours). Whether the engine multiplies it into lighting for bone shapes was not confirmed, so draw
        /// white-tinted and treat other values as optional.
        std::array<u8, 4> colour { };
        std::array<f32, 2> texcoord { }; ///< u, v. Origin at the top left of the image, values beyond 0..1 occur
    };

    /// Confirmed bits of `ShapeMesh::texture_flags` (shared with bone shapes). With the terrain bit set, the
    /// surface or cliff bit chooses which terrain texture the engine draws instead of the part's own.
    inline constexpr u32 kMeshFlagTerrainTexture = 0x1000;
    inline constexpr u32 kMeshFlagTerrainSurface = 0x2000;
    inline constexpr u32 kMeshFlagTerrainCliff = 0x4000;
    /// The part shows an advertisement texture chosen at run time.
    inline constexpr u32 kMeshFlagAdvertisement = 0x8000;
    /// A sign's or entrance's board, where words are shown. On queue signs it is the only such part, drawn
    /// unlit, its texture coordinates running along the board.
    inline constexpr u32 kMeshFlagBoard = 0x8;
    /// On a lift piece, the chain, whose picture repeats along the track; on a water ride's piece, the water.
    inline constexpr u32 kMeshFlagChain = 0x10;

    struct ShapeMesh
    {
        /// 0xFFFFFFFF for an ordinary part. Parts of path, queue and track pieces that belong to one kind of
        /// support carry a single bit (1, 2, 4 or 8) instead. Used only by those piece types; the exact
        /// selection rule is not confirmed.
        u32 support_type = 0;
        std::string_view texture; ///< Flexi texture name without the tag. Empty when not referenced.
        std::string_view style;   ///< Texture style name without the tag. Empty when not referenced.
        /// How the part is blended: 0 opaque, 1 alpha tested (cut-out), 2 alpha blended (drawn in a later,
        /// sorted pass). Always agrees with the texture style's name in files seen.
        u32 transparency = 0;
        /// Bit mask that selects special handling, 0 for almost all parts. Terrain and advertisement bits are
        /// the `kMeshFlag*` constants. Building a part's draw call, the engine checks the advertisement and
        /// terrain bits first, then 0x4, and with 0x4 set 0x8, each choosing a different way to prepare the part.
        /// What the two 0x4 paths differ in was not followed, so the low bits are described by which pieces
        /// carry them: 0x4 is present in every nonzero value below 0x1000. With 0x8 it marks sign and entrance
        /// boards (unlit, words shown on them), which all use the unlit opaque styles and are drawn with the
        /// texture style alone. With 0x10 it marks chain lifts, chain-like ride pieces and flowing water, whose
        /// texture scrolls; with 0x20 or 0x40 wheels, for which the engine's handling was not found. Bit 0x1 is
        /// never stored and 0x2 does not appear below 0x1000.
        u32 texture_flags = 0;
        /// Face culling, a Direct3D cull mode: 1 draws both sides of every triangle, 3 draws only the front
        /// (triangles wound clockwise as seen from outside in the game's left-handed space). 2 does not occur.
        u32 sides = 0;
        u32 vertex_count = 0;
        u32 index_count = 0;

        /// vertex_count * kShapeVertexSize bytes.
        std::span<const std::byte> vertices;
        /// index_count 32-bit indices into the vertices, three per triangle. Some meshes store further
        /// per-index data after these, which is not exposed.
        std::span<const std::byte> indices;

        [[nodiscard]] ShapeVertex vertex(usize i) const;
        [[nodiscard]] u32 index(usize i) const;
    };

    /// A named attachment point: a row-major 4x4 transform.
    struct ShapeEffect
    {
        std::string_view name;
        std::array<f32, 16> transform { };
    };

    struct StaticShape
    {
        std::array<f32, 3> bounds_min { };
        std::array<f32, 3> bounds_max { };
        u32 vertex_total = 0; ///< Sum of the meshes' vertex counts
        u32 index_total = 0;  ///< Sum of the meshes' index counts
        /// Stored next to the mesh count and never larger than it. Purpose unknown.
        u32 secondary_count = 0;
        std::vector<ShapeMesh> meshes;
        std::vector<ShapeEffect> effects;
    };

    struct StaticShapeItem
    {
        std::string_view name;            ///< Symbol name without the tag
        std::optional<StaticShape> shape; ///< Nothing when any part of the structure is unreadable
    };

    /// Static shapes of one part of an overlay: pointer symbols tagged "shs". Views and spans in the result
    /// point into the overlay's bytes.
    [[nodiscard]] std::vector<StaticShapeItem> read_static_shapes(const Overlay& overlay, const Part& part);

} // namespace rct3::ovl
