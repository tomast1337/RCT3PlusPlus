// SPDX-License-Identifier: GPL-3.0-or-later
//
// Turning texture pixel data into plain 8-bit RGBA images. These are pure functions of the structures the
// readers produce, they do not touch the overlay.
#pragma once

#include "core/types.hpp"
#include "ovl/bitmap_table.hpp"
#include "ovl/flexi_texture.hpp"
#include "ovl/flic.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace rct3::ovl::texture
{

    /// Largest image side the decoders accept. Shipped bitmaps are at most 2048 wide.
    inline constexpr u32 kMaxImageSide = 4096;

    /// A decoded image: `width * height` pixels in row order, top row first, 4 bytes each: red, green, blue,
    /// alpha.
    struct RgbaImage
    {
        u32 width = 0;
        u32 height = 0;
        std::vector<u8> pixels;
    };

    /// One frame of a flexi texture. Each palette entry is stored as blue, green, red and an unused byte. The
    /// result is opaque unless the frame has an alpha plane, which supplies the alpha channel. Nothing when the
    /// frame's spans are shorter than its size requires or a side is zero or above `kMaxImageSide`.
    [[nodiscard]] std::optional<RgbaImage> decode_flexi_frame(const FlexiFrame* frame);

    /// A single mip level of `format` (a bitmap format value, see `bitmap_layout`) stored in `data`, which
    /// must hold at least the level's bytes. Raw pixels are stored as blue, green, red, alpha. Format 18 is
    /// the 4x4 block format with a colour pair and 1-bit alpha, 19 the one with explicit 4-bit alpha. Nothing
    /// for an unknown format, a bad size or short data.
    [[nodiscard]] std::optional<RgbaImage> decode_pixels(u32 format, u32 width, u32 height, std::span<const std::byte> data);

    /// All mip levels of a bitmap, largest first. Empty when any level cannot be decoded.
    [[nodiscard]] std::vector<RgbaImage> decode_bitmap(const Bitmap* bitmap);

    /// The image of a revision 2 flic: every level stored in its chunk, largest first. Block formats store no
    /// level smaller than 4x4, so the result can have fewer levels than the header states. Empty when the flic
    /// has no image or its data is too short.
    [[nodiscard]] std::vector<RgbaImage> decode_flic_image(const Flic* flic);

    /// An uncompressed 32-bit true colour TGA file of the image, for inspecting results. Empty for an image
    /// that has no pixels or whose buffer does not match its size.
    [[nodiscard]] std::vector<std::byte> encode_tga(const RgbaImage* image);

    /// How many times to halve an image `width` by `height` for a texture detail `detail` (0 to 1): the image
    /// keeps that share of the doublings its longest side is made of, rounded up, so 1 keeps it whole and 0.5
    /// takes 256 down to 16. Never so often that a side would go below one pixel.
    [[nodiscard]] i32 texture_halvings(f32 detail, u32 width, u32 height);

    /// The image halved `times` times, each pixel the average of the two by two it covers (the last row or
    /// column taken again where a side is odd), its colour weighted by alpha so clear pixels do not darken
    /// edges. The image itself for 0.
    [[nodiscard]] RgbaImage halved(RgbaImage image, i32 times);

    /// What a mip chain's smaller levels do with alpha.
    enum class MipAlpha : u8
    {
        Averaged, ///< Each level's alpha the average of the pixels it covers
        /// For pictures drawn with holes where alpha is under half: each smaller level's alpha is the share of the
        /// pixels it covers that are drawn at full size, and its colour theirs alone. The cut-out shader draws that
        /// share of pixels far off. Opaque and wholly clear images are left as averaged.
        Coverage,
    };

    /// An image followed by its smaller mip levels, packed one after another.
    struct MipChain
    {
        u32 levels = 0;
        std::vector<u8> pixels;
    };

    /// The image and each level `halved` once from the one before, until a side is one pixel: level k's sides are
    /// the image's shifted right k times. An image whose pixels do not match its size comes back alone.
    [[nodiscard]] MipChain mip_chain(const RgbaImage* image, MipAlpha alpha);

} // namespace rct3::ovl::texture