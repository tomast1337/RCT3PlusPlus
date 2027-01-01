// SPDX-License-Identifier: GPL-3.0-or-later
#include "ovl/texture/image.hpp"

#include "core/types.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace rct3::ovl::texture
{

    namespace
    {

        constexpr usize kFlicHeaderSize = 32;      // eight header words, the first level's pixels follow
        constexpr usize kFlicLevelHeaderSize = 16; // width, height, row bytes and row count of a later level

        u8 read_u8(std::span<const std::byte> b, usize at)
        {
            return static_cast<u8>(b[at]);
        }

        u16 u16_at(std::span<const std::byte> b, usize at)
        {
            return static_cast<u16>(read_u8(b, at) | (read_u8(b, at + 1) << 8));
        }

        bool side_ok(u32 side)
        {
            return side != 0 && side <= kMaxImageSide;
        }

        RgbaImage blank(u32 width, u32 height)
        {
            RgbaImage image;
            image.width = width;
            image.height = height;
            image.pixels.assign(usize { width } * height * 4, 0);
            return image;
        }

        // 5-6-5 colour to 8 bits per channel, replicating the high bits into the low ones.
        std::array<u8, 3> expand565(u16 c)
        {
            const u32 r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
            return { static_cast<u8>((r << 3) | (r >> 2)), static_cast<u8>((g << 2) | (g >> 4)), static_cast<u8>((b << 3) | (b >> 2)) };
        }

        // Decodes the 8-byte colour part of a block into 16 pixels (alpha 255 or, for the 1-bit alpha mode,
        // 0 for the transparent colour). `one_bit_alpha` allows the transparent entry of the 3-colour mode.
        void decode_colour_block(std::span<const std::byte> block, bool one_bit_alpha, u8 out[16][4])
        {
            const u16 c0 = u16_at(block, 0), c1 = u16_at(block, 2);
            const auto e0 = expand565(c0), e1 = expand565(c1);
            u8 palette[4][4];
            for (i32 i = 0; i < 3; ++i)
            {
                palette[0][i] = e0[i];
                palette[1][i] = e1[i];
            }
            palette[0][3] = palette[1][3] = palette[2][3] = palette[3][3] = 255;
            if (c0 > c1 || !one_bit_alpha)
            {
                for (i32 i = 0; i < 3; ++i)
                {
                    palette[2][i] = static_cast<u8>((2 * e0[i] + e1[i]) / 3);
                    palette[3][i] = static_cast<u8>((e0[i] + 2 * e1[i]) / 3);
                }
            }
            else
            {
                for (i32 i = 0; i < 3; ++i)
                {
                    palette[2][i] = static_cast<u8>((e0[i] + e1[i]) / 2);
                    palette[3][i] = 0;
                }
                palette[3][3] = 0;
            }
            for (i32 row = 0; row < 4; ++row)
            {
                const u32 bits = read_u8(block, 4 + row);
                for (i32 col = 0; col < 4; ++col)
                    std::memcpy(out[row * 4 + col], palette[(bits >> (2 * col)) & 3], 4);
            }
        }

        std::optional<RgbaImage> decode_raw(u32 width, u32 height, std::span<const std::byte> data)
        {
            RgbaImage image = blank(width, height);
            const usize count = usize { width } * height;
            for (usize i = 0; i < count; ++i)
            {
                image.pixels[i * 4 + 0] = read_u8(data, i * 4 + 2);
                image.pixels[i * 4 + 1] = read_u8(data, i * 4 + 1);
                image.pixels[i * 4 + 2] = read_u8(data, i * 4 + 0);
                image.pixels[i * 4 + 3] = read_u8(data, i * 4 + 3);
            }
            return image;
        }

        std::optional<RgbaImage> decode_blocks(u32 width, u32 height, std::span<const std::byte> data, bool explicit_alpha)
        {
            RgbaImage image = blank(width, height);
            const usize block_bytes = explicit_alpha ? 16 : 8;
            const usize blocks_wide = (usize { width } + 3) / 4;
            const usize blocks_high = (usize { height } + 3) / 4;
            for (usize by = 0; by < blocks_high; ++by)
            {
                for (usize bx = 0; bx < blocks_wide; ++bx)
                {
                    const auto block = data.subspan((by * blocks_wide + bx) * block_bytes, block_bytes);
                    u8 px[16][4];
                    decode_colour_block(explicit_alpha ? block.subspan(8) : block, !explicit_alpha, px);
                    for (usize i = 0; i < 16; ++i)
                    {
                        const usize x = bx * 4 + i % 4, y = by * 4 + i / 4;
                        if (x >= width || y >= height)
                            continue;
                        u8* dst = &image.pixels[(y * width + x) * 4];
                        std::memcpy(dst, px[i], 4);
                        if (explicit_alpha)
                        {
                            const u32 nibble = (read_u8(block, i / 2) >> ((i % 2) * 4)) & 15;
                            dst[3] = static_cast<u8>(nibble * 17);
                        }
                    }
                }
            }
            return image;
        }

    } // namespace

    std::optional<RgbaImage> decode_flexi_frame(const FlexiFrame* frame)
    {
        if (!side_ok(frame->width) || !side_ok(frame->height))
            return std::nullopt;
        const usize count = usize { frame->width } * frame->height;
        if (frame->palette.size() < kFlexiPaletteSize || frame->pixels.size() < count)
            return std::nullopt;
        if (frame->alpha && frame->alpha->size() < count)
            return std::nullopt;

        RgbaImage image = blank(frame->width, frame->height);
        for (usize i = 0; i < count; ++i)
        {
            const usize entry = usize { read_u8(frame->pixels, i) } * 4;
            image.pixels[i * 4 + 0] = read_u8(frame->palette, entry + 2);
            image.pixels[i * 4 + 1] = read_u8(frame->palette, entry + 1);
            image.pixels[i * 4 + 2] = read_u8(frame->palette, entry + 0);
            image.pixels[i * 4 + 3] = frame->alpha ? read_u8(*frame->alpha, i) : 255;
        }
        return image;
    }

    std::optional<RgbaImage> decode_pixels(u32 format, u32 width, u32 height, std::span<const std::byte> data)
    {
        if (!side_ok(width) || !side_ok(height))
            return std::nullopt;
        const auto size = bitmap_data_size(format, width, height, 1);
        if (!size || data.size() < *size)
            return std::nullopt;
        switch (*bitmap_layout(format))
        {
            case BitmapLayout::Pixels32:
                return decode_raw(width, height, data);
            case BitmapLayout::Blocks8:
                return decode_blocks(width, height, data, false);
            case BitmapLayout::Blocks16:
                return decode_blocks(width, height, data, true);
        }
        return std::nullopt;
    }

    namespace
    {

        std::vector<RgbaImage> decode_chain(u32 format, u32 width, u32 height, u32 levels, std::span<const std::byte> data)
        {
            std::vector<RgbaImage> out;
            if (levels == 0 || levels > 16 || width == 0 || height == 0)
                return out;
            for (u32 level = 0; level < levels; ++level)
            {
                const u32 w = std::max<u32>(1, width >> level);
                const u32 h = std::max<u32>(1, height >> level);
                const auto size = bitmap_data_size(format, w, h, 1);
                if (!size || data.size() < *size)
                    return { };
                auto image = decode_pixels(format, w, h, data);
                if (!image)
                    return { };
                out.push_back(std::move(*image));
                data = data.subspan(static_cast<usize>(*size));
            }
            return out;
        }

    } // namespace

    std::vector<RgbaImage> decode_bitmap(const Bitmap* bitmap)
    {
        return decode_chain(bitmap->format, bitmap->width, bitmap->height, bitmap->levels, bitmap->data);
    }

    std::vector<RgbaImage> decode_flic_image(const Flic* flic)
    {
        if (!flic->image || flic->data.size() < kFlicHeaderSize)
            return { };
        const FlicImageHeader& h = *flic->image;
        const auto layout = bitmap_layout(h.format);
        if (!layout || h.width == 0 || h.height == 0 || h.level_count == 0 || h.level_count > 16)
            return { };

        // The first level follows the 32-byte header directly. Every further level is preceded by a 16-byte
        // record repeating its size and row geometry. Block formats stop at the last level that still holds a
        // whole block in each direction, smaller levels are not stored. The remaining bytes are padding.
        std::vector<RgbaImage> out;
        std::span<const std::byte> rest = flic->data.subspan(kFlicHeaderSize);
        for (u32 level = 0; level < h.level_count; ++level)
        {
            const u32 w = std::max<u32>(1, h.width >> level);
            const u32 ht = std::max<u32>(1, h.height >> level);
            if (*layout != BitmapLayout::Pixels32 && (w < 4 || ht < 4))
                break;
            if (level != 0)
            {
                if (rest.size() < kFlicLevelHeaderSize)
                    return { };
                rest = rest.subspan(kFlicLevelHeaderSize);
            }
            const auto size = bitmap_data_size(h.format, w, ht, 1);
            if (!size || rest.size() < *size)
                return { };
            auto image = decode_pixels(h.format, w, ht, rest);
            if (!image)
                return { };
            out.push_back(std::move(*image));
            rest = rest.subspan(static_cast<usize>(*size));
        }
        return out;
    }

    std::vector<std::byte> encode_tga(const RgbaImage* image)
    {
        if (image->width == 0 || image->height == 0 || image->width > 0xffff || image->height > 0xffff)
            return { };
        if (image->pixels.size() != usize { image->width } * image->height * 4)
            return { };

        std::vector<std::byte> out;
        out.reserve(18 + image->pixels.size());
        auto put = [&out](u32 v) { out.push_back(static_cast<std::byte>(v)); };
        // Header: no id, no colour map, uncompressed true colour, then origin, size, 32 bits per pixel and the
        // descriptor with 8 alpha bits and a top-left origin.
        for (i32 i = 0; i < 18; ++i)
            put(0);
        out[2] = std::byte { 2 };
        out[12] = static_cast<std::byte>(image->width & 0xff);
        out[13] = static_cast<std::byte>(image->width >> 8);
        out[14] = static_cast<std::byte>(image->height & 0xff);
        out[15] = static_cast<std::byte>(image->height >> 8);
        out[16] = std::byte { 32 };
        out[17] = std::byte { 0x28 };
        for (usize i = 0; i < image->pixels.size(); i += 4)
        {
            put(image->pixels[i + 2]);
            put(image->pixels[i + 1]);
            put(image->pixels[i + 0]);
            put(image->pixels[i + 3]);
        }
        return out;
    }

    i32 texture_halvings(f32 detail, u32 width, u32 height)
    {
        if (width == 0 || height == 0)
            return 0;
        const i32 doublings = std::bit_width(std::max(width, height)) - 1;
        const i32 kept = static_cast<i32>(std::ceil(static_cast<f32>(doublings) * std::clamp(detail, 0.0f, 1.0f)));
        return std::min(doublings - kept, static_cast<i32>(std::bit_width(std::min(width, height))) - 1);
    }

    RgbaImage halved(RgbaImage image, i32 times)
    {
        for (i32 t = 0; t < times && image.width > 1 && image.height > 1 && image.pixels.size() == usize { image.width } * image.height * 4; ++t)
        {
            RgbaImage half { .width = image.width / 2, .height = image.height / 2, .pixels = std::vector<u8>(usize { image.width / 2 } * (image.height / 2) * 4) };
            for (u32 y = 0; y < half.height; ++y)
            {
                for (u32 x = 0; x < half.width; ++x)
                {
                    std::array<u32, 4> sum { };
                    for (const u32 sy : { 2 * y, std::min(2 * y + 1, image.height - 1) })
                    {
                        for (const u32 sx : { 2 * x, std::min(2 * x + 1, image.width - 1) })
                        {
                            const u8* p = &image.pixels[(usize { sy } * image.width + sx) * 4];
                            for (usize c = 0; c < 3; ++c)
                                sum[c] += p[c] * p[3];
                            sum[3] += p[3];
                        }
                    }
                    u8* out = &half.pixels[(usize { y } * half.width + x) * 4];
                    for (usize c = 0; c < 3; ++c)
                        out[c] = static_cast<u8>(sum[3] > 0 ? (sum[c] + sum[3] / 2) / sum[3] : 0);
                    out[3] = static_cast<u8>((sum[3] + 2) / 4);
                }
            }
            image = std::move(half);
        }
        return image;
    }

    MipChain mip_chain(const RgbaImage* image, MipAlpha alpha)
    {
        MipChain chain { .levels = 1, .pixels = image->pixels };
        const usize texels = usize { image->width } * image->height;
        if (texels == 0 || image->pixels.size() != texels * 4)
            return chain;
        constexpr u8 kHalf = 128; // Cut-out parts are drawn where alpha is at least half
        usize covered = 0;
        for (usize i = 3; i < image->pixels.size(); i += 4)
            covered += image->pixels[i] >= kHalf ? 1 : 0;
        const bool coverage = alpha == MipAlpha::Coverage && covered > 0 && covered < texels;
        // Each level is halved from the one before. A cut-out's are halved from the pixels it draws alone, their
        // alpha made whole or nothing first: its faint pixels, left out at full size, would otherwise count towards
        // the share drawn, and their colour would darken it.
        RgbaImage level = *image;
        if (coverage)
            for (usize i = 3; i < level.pixels.size(); i += 4)
                level.pixels[i] = level.pixels[i] >= kHalf ? 255 : 0;
        while (level.width > 1 && level.height > 1)
        {
            level = halved(std::move(level), 1);
            // Clear texels take the colour of the drawn ones round them: reading between a drawn texel and a clear
            // one, as filtering does at every edge of the holes, would otherwise darken it towards black.
            if (coverage)
            {
                const std::vector<u8> drawn = level.pixels;
                for (u32 y = 0; y < level.height; ++y)
                {
                    for (u32 x = 0; x < level.width; ++x)
                    {
                        u8* out = &level.pixels[(usize { y } * level.width + x) * 4];
                        if (out[3] != 0)
                            continue;
                        std::array<u32, 4> sum { };
                        for (u32 sy = y == 0 ? 0 : y - 1; sy <= std::min(y + 1, level.height - 1); ++sy)
                        {
                            for (u32 sx = x == 0 ? 0 : x - 1; sx <= std::min(x + 1, level.width - 1); ++sx)
                            {
                                const u8* p = &drawn[(usize { sy } * level.width + sx) * 4];
                                for (usize c = 0; c < 3; ++c)
                                    sum[c] += p[c] * p[3];
                                sum[3] += p[3];
                            }
                        }
                        for (usize c = 0; c < 3 && sum[3] > 0; ++c)
                            out[c] = static_cast<u8>((sum[c] + sum[3] / 2) / sum[3]);
                    }
                }
            }
            chain.pixels.insert(chain.pixels.end(), level.pixels.begin(), level.pixels.end());
            ++chain.levels;
        }
        return chain;
    }

} // namespace rct3::ovl::texture