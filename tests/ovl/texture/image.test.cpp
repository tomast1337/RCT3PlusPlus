// SPDX-License-Identifier: GPL-3.0-or-later
#include "ovl/texture/image.hpp"

#include "core/types.hpp"

#include <array>
#include <cstdint>
#include <doctest/doctest.h>
#include <vector>

using namespace rct3::ovl;
using namespace rct3::ovl::texture;

namespace
{

    // All values here are invented. Nothing is taken from real files.

    void push(std::vector<std::byte>* out, std::initializer_list<u32> values)
    {
        for (auto v : values)
            out->push_back(static_cast<std::byte>(v));
    }

    void word(std::vector<std::byte>* out, u32 v)
    {
        for (i32 i = 0; i < 4; ++i)
            out->push_back(static_cast<std::byte>((v >> (8 * i)) & 0xFF));
    }

    struct Px
    {
        u32 r, g, b, a;
        bool operator==(const Px&) const = default;
    };

    Px at(const RgbaImage* image, usize x, usize y)
    {
        const usize i = (y * image->width + x) * 4;
        return { image->pixels[i], image->pixels[i + 1], image->pixels[i + 2], image->pixels[i + 3] };
    }

    // A colour block: endpoints, then four rows of index bits (two bits per pixel, first pixel lowest).
    void colour_block(std::vector<std::byte>* out, u32 c0, u32 c1, u32 row0, u32 row1 = 0, u32 row2 = 0, u32 row3 = 0)
    {
        push(out, { c0 & 0xFF, c0 >> 8, c1 & 0xFF, c1 >> 8, row0, row1, row2, row3 });
    }

    std::vector<std::byte> palette_with(u32 index, u32 blue, u32 green, u32 red, u32 extra)
    {
        std::vector<std::byte> palette(kFlexiPaletteSize, std::byte { 0 });
        palette[index * 4 + 0] = static_cast<std::byte>(blue);
        palette[index * 4 + 1] = static_cast<std::byte>(green);
        palette[index * 4 + 2] = static_cast<std::byte>(red);
        palette[index * 4 + 3] = static_cast<std::byte>(extra);
        return palette;
    }

} // namespace

TEST_CASE("flexi frames read palette entries as blue, green, red")
{
    auto palette = palette_with(3, 10, 20, 30, 99);
    palette[7 * 4 + 0] = std::byte { 1 };
    palette[7 * 4 + 1] = std::byte { 2 };
    palette[7 * 4 + 2] = std::byte { 3 };
    const std::vector<std::byte> pixels = { std::byte { 3 }, std::byte { 7 }, std::byte { 0 }, std::byte { 3 }, std::byte { 3 }, std::byte { 7 } };
    const std::vector<std::byte> alpha = { std::byte { 255 }, std::byte { 128 }, std::byte { 0 }, std::byte { 1 }, std::byte { 2 }, std::byte { 3 } };

    FlexiFrame frame;
    frame.width = 3;
    frame.height = 2;
    frame.palette = palette;
    frame.pixels = pixels;

    SUBCASE("without an alpha plane the image is opaque and the spare palette byte is ignored")
    {
        const auto image = decode_flexi_frame(&frame);
        REQUIRE(image.has_value());
        CHECK(image->width == 3);
        CHECK(image->height == 2);
        REQUIRE(image->pixels.size() == 24);
        CHECK(at(&*image, 0, 0) == Px { 30, 20, 10, 255 });
        CHECK(at(&*image, 1, 0) == Px { 3, 2, 1, 255 });
        CHECK(at(&*image, 2, 0) == Px { 0, 0, 0, 255 });
        CHECK(at(&*image, 2, 1) == Px { 3, 2, 1, 255 });
    }

    SUBCASE("an alpha plane supplies the alpha channel")
    {
        frame.alpha = std::span<const std::byte>(alpha);
        const auto image = decode_flexi_frame(&frame);
        REQUIRE(image.has_value());
        CHECK(at(&*image, 0, 0) == Px { 30, 20, 10, 255 });
        CHECK(at(&*image, 1, 0).a == 128);
        CHECK(at(&*image, 0, 1).a == 1);
        CHECK(at(&*image, 2, 1).a == 3);
    }

    SUBCASE("short planes and bad sizes are refused")
    {
        FlexiFrame bad = frame;
        bad.pixels = std::span<const std::byte>(pixels).first(5);
        CHECK_FALSE(decode_flexi_frame(&bad).has_value());

        bad = frame;
        bad.palette = std::span<const std::byte>(palette).first(1020);
        CHECK_FALSE(decode_flexi_frame(&bad).has_value());

        bad = frame;
        bad.alpha = std::span<const std::byte>(alpha).first(4);
        CHECK_FALSE(decode_flexi_frame(&bad).has_value());

        bad = frame;
        bad.width = 0;
        CHECK_FALSE(decode_flexi_frame(&bad).has_value());

        bad = frame;
        bad.width = kMaxImageSide + 1;
        CHECK_FALSE(decode_flexi_frame(&bad).has_value());
    }
}

TEST_CASE("raw pixels are stored as blue, green, red, alpha")
{
    std::vector<std::byte> data;
    push(&data, { 1, 2, 3, 4, 5, 6, 7, 8 }); // two pixels
    const auto image = decode_pixels(2, 2, 1, data);
    REQUIRE(image.has_value());
    CHECK(at(&*image, 0, 0) == Px { 3, 2, 1, 4 });
    CHECK(at(&*image, 1, 0) == Px { 7, 6, 5, 8 });

    CHECK_FALSE(decode_pixels(2, 2, 2, data).has_value()); // too short for 2 x 2
    CHECK_FALSE(decode_pixels(0, 2, 1, data).has_value()); // unknown format
    CHECK_FALSE(decode_pixels(2, 0, 1, data).has_value());
}

TEST_CASE("format 18 blocks decode with four colours or three and a transparent one")
{
    SUBCASE("four colour mode")
    {
        // Endpoint 0 is pure red, endpoint 1 pure blue; first row picks 0, 1, 2, 3.
        std::vector<std::byte> data;
        colour_block(&data, 0xF800, 0x001F, 0b11100100, 0b00000000);
        const auto image = decode_pixels(18, 4, 4, data);
        REQUIRE(image.has_value());
        CHECK(at(&*image, 0, 0) == Px { 255, 0, 0, 255 });
        CHECK(at(&*image, 1, 0) == Px { 0, 0, 255, 255 });
        CHECK(at(&*image, 2, 0) == Px { 170, 0, 85, 255 });
        CHECK(at(&*image, 3, 0) == Px { 85, 0, 170, 255 });
        CHECK(at(&*image, 0, 1) == Px { 255, 0, 0, 255 });
    }

    SUBCASE("three colour mode")
    {
        std::vector<std::byte> data;
        colour_block(&data, 0x001F, 0xF800, 0b11100100);
        const auto image = decode_pixels(18, 4, 4, data);
        REQUIRE(image.has_value());
        CHECK(at(&*image, 0, 0) == Px { 0, 0, 255, 255 });
        CHECK(at(&*image, 1, 0) == Px { 255, 0, 0, 255 });
        CHECK(at(&*image, 2, 0) == Px { 127, 0, 127, 255 });
        CHECK(at(&*image, 3, 0) == Px { 0, 0, 0, 0 });
    }

    SUBCASE("blocks are laid out left to right, then down, and clipped to the image")
    {
        std::vector<std::byte> data;
        colour_block(&data, 0xF800, 0x0000, 0); // block 0: red
        colour_block(&data, 0x07E0, 0x0000, 0); // block 1: green
        colour_block(&data, 0x001F, 0x0000, 0); // block 2: blue
        colour_block(&data, 0xFFFF, 0x0000, 0); // block 3: white
        const auto image = decode_pixels(18, 8, 8, data);
        REQUIRE(image.has_value());
        CHECK(at(&*image, 0, 0) == Px { 255, 0, 0, 255 });
        CHECK(at(&*image, 4, 3) == Px { 0, 255, 0, 255 });
        CHECK(at(&*image, 0, 4) == Px { 0, 0, 255, 255 });
        CHECK(at(&*image, 7, 7) == Px { 255, 255, 255, 255 });

        // A 2 x 2 image still takes one block and uses its top left corner.
        std::vector<std::byte> one;
        colour_block(&one, 0x07E0, 0x0000, 0);
        const auto small = decode_pixels(18, 2, 2, one);
        REQUIRE(small.has_value());
        CHECK(small->pixels.size() == 16);
        CHECK(at(&*small, 1, 1) == Px { 0, 255, 0, 255 });
    }
}

TEST_CASE("format 19 blocks carry explicit four bit alpha")
{
    std::vector<std::byte> data;
    // Alpha: pixel 0 nibble 0, pixel 1 nibble 15, pixel 2 nibble 4, pixel 3 nibble 8, rest 0xA.
    push(&data, { 0xF0, 0x84, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA });
    colour_block(&data, 0xF800, 0x001F, 0); // red everywhere, and endpoint 0 > endpoint 1
    const auto image = decode_pixels(19, 4, 4, data);
    REQUIRE(image.has_value());
    CHECK(at(&*image, 0, 0) == Px { 255, 0, 0, 0 });
    CHECK(at(&*image, 1, 0) == Px { 255, 0, 0, 255 });
    CHECK(at(&*image, 2, 0) == Px { 255, 0, 0, 68 });
    CHECK(at(&*image, 3, 0) == Px { 255, 0, 0, 136 });
    CHECK(at(&*image, 0, 1).a == 170);

    SUBCASE("the colour part never uses the transparent entry")
    {
        std::vector<std::byte> block;
        push(&block, { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF });
        colour_block(&block, 0x001F, 0xF800, 0b11100100); // endpoint 0 < endpoint 1
        const auto result = decode_pixels(19, 4, 4, block);
        REQUIRE(result.has_value());
        // Four colour interpolation: one third blue plus two thirds red.
        CHECK(at(&*result, 3, 0) == Px { 170, 0, 85, 255 });
    }

    SUBCASE("a truncated block is refused")
    {
        CHECK_FALSE(decode_pixels(19, 4, 4, std::span<const std::byte>(data).first(15)).has_value());
    }
}

TEST_CASE("bitmap mip levels follow each other, largest first")
{
    // An 8 x 8 raw bitmap with four levels, each filled with its own byte value.
    std::vector<std::byte> data;
    for (u32 level = 0; level < 4; ++level)
    {
        const usize side = 8u >> level;
        for (usize i = 0; i < side * side * 4; ++i)
            data.push_back(static_cast<std::byte>(10 + level));
    }
    Bitmap bitmap;
    bitmap.format = 2;
    bitmap.width = 8;
    bitmap.height = 8;
    bitmap.levels = 4;
    bitmap.data = data;

    const auto levels = decode_bitmap(&bitmap);
    REQUIRE(levels.size() == 4);
    CHECK(levels[0].width == 8);
    CHECK(levels[1].width == 4);
    CHECK(levels[2].width == 2);
    CHECK(levels[3].width == 1);
    CHECK(levels[3].height == 1);
    for (u32 level = 0; level < 4; ++level)
        CHECK(at(&levels[level], 0, 0).r == 10 + level);

    SUBCASE("short data fails the whole chain")
    {
        bitmap.data = std::span<const std::byte>(data).first(data.size() - 1);
        CHECK(decode_bitmap(&bitmap).empty());
    }

    SUBCASE("block formats round small levels up to a block")
    {
        std::vector<std::byte> blocks;
        // 8 x 8 with three levels: 4 blocks, then 1, then 1 for the 2 x 2 level.
        for (u32 i = 0; i < 6; ++i)
            colour_block(&blocks, i % 2 ? 0x07E0 : 0xF800, 0, 0);
        Bitmap b;
        b.format = 18;
        b.width = 8;
        b.height = 8;
        b.levels = 3;
        b.data = blocks;
        const auto result = decode_bitmap(&b);
        REQUIRE(result.size() == 3);
        CHECK(result[2].width == 2);
        CHECK(at(&result[2], 0, 0) == Px { 0, 255, 0, 255 }); // sixth block
    }

    SUBCASE("a zero level count or unknown format gives nothing")
    {
        bitmap.levels = 0;
        CHECK(decode_bitmap(&bitmap).empty());
        bitmap.levels = 4;
        bitmap.format = 7;
        CHECK(decode_bitmap(&bitmap).empty());
    }
}

TEST_CASE("flic images store later levels behind a small size record")
{
    SUBCASE("raw levels go down to one pixel")
    {
        std::vector<std::byte> chunk;
        for (u32 v : { 2u, 4u, 4u, 3u, 4u, 4u, 16u, 4u })
            word(&chunk, v);
        for (i32 i = 0; i < 16 * 4; ++i)
            chunk.push_back(std::byte { 0x21 }); // 4 x 4
        for (u32 v : { 2u, 2u, 8u, 2u })
            word(&chunk, v);
        for (i32 i = 0; i < 2 * 2 * 4; ++i)
            chunk.push_back(std::byte { 0x32 });
        for (u32 v : { 1u, 1u, 4u, 1u })
            word(&chunk, v);
        for (i32 i = 0; i < 4; ++i)
            chunk.push_back(std::byte { 0x43 });
        chunk.resize(chunk.size() + 16, std::byte { 0 }); // padding

        Flic flic;
        flic.revision = 2;
        flic.data = chunk;
        flic.image = FlicImageHeader { 2, 4, 4, 3, 16, 4 };
        const auto levels = decode_flic_image(&flic);
        REQUIRE(levels.size() == 3);
        CHECK(levels[0].width == 4);
        CHECK(at(&levels[0], 3, 3).r == 0x21);
        CHECK(levels[1].width == 2);
        CHECK(at(&levels[1], 1, 1).r == 0x32);
        CHECK(levels[2].width == 1);
        CHECK(at(&levels[2], 0, 0).r == 0x43);
    }

    SUBCASE("block levels stop at 4 x 4 and the declared count may be larger")
    {
        std::vector<std::byte> chunk;
        for (u32 v : { 18u, 8u, 8u, 4u, 8u, 8u, 16u, 2u })
            word(&chunk, v);
        for (i32 i = 0; i < 4; ++i)
            colour_block(&chunk, 0xF800, 0, 0); // 8 x 8, four blocks
        for (u32 v : { 4u, 4u, 8u, 1u })
            word(&chunk, v);
        colour_block(&chunk, 0x07E0, 0, 0); // 4 x 4, one block
        chunk.resize(chunk.size() + 16, std::byte { 0 });

        Flic flic;
        flic.revision = 2;
        flic.data = chunk;
        flic.image = FlicImageHeader { 18, 8, 8, 4, 16, 2 };
        const auto levels = decode_flic_image(&flic);
        REQUIRE(levels.size() == 2);
        CHECK(at(&levels[0], 7, 7) == Px { 255, 0, 0, 255 });
        CHECK(at(&levels[1], 0, 0) == Px { 0, 255, 0, 255 });
    }

    SUBCASE("a flic without an image, or with short data, gives nothing")
    {
        Flic flic;
        flic.revision = 3;
        CHECK(decode_flic_image(&flic).empty());

        std::vector<std::byte> chunk(40, std::byte { 0 });
        flic.revision = 2;
        flic.data = chunk;
        flic.image = FlicImageHeader { 2, 4, 4, 1, 16, 4 }; // needs 32 + 64 bytes
        CHECK(decode_flic_image(&flic).empty());
    }
}

TEST_CASE("TGA output is an uncompressed 32-bit image with the top row first")
{
    RgbaImage image;
    image.width = 2;
    image.height = 1;
    image.pixels = { 1, 2, 3, 4, 5, 6, 7, 8 };

    const auto tga = encode_tga(&image);
    REQUIRE(tga.size() == 18 + 8);
    CHECK(tga[0] == std::byte { 0 });               // no image id
    CHECK(tga[1] == std::byte { 0 });               // no colour map
    CHECK(tga[2] == std::byte { 2 });               // uncompressed true colour
    CHECK(tga[12] == std::byte { 2 });              // width, low byte
    CHECK(tga[14] == std::byte { 1 });              // height, low byte
    CHECK(tga[16] == std::byte { 32 });             // bits per pixel
    CHECK((static_cast<u32>(tga[17]) & 0x20) != 0); // top-left origin
    CHECK(tga[18] == std::byte { 3 });              // blue first
    CHECK(tga[19] == std::byte { 2 });
    CHECK(tga[20] == std::byte { 1 });
    CHECK(tga[21] == std::byte { 4 }); // alpha last

    image.pixels.pop_back();
    CHECK(encode_tga(&image).empty());
    const RgbaImage rgba_image;
    CHECK(encode_tga(&rgba_image).empty());
}

TEST_CASE("texture detail keeps a share of an image's doublings")
{
    CHECK(texture_halvings(1, 256, 256) == 0);
    CHECK(texture_halvings(0.5f, 256, 256) == 4); // 256 to 16
    CHECK(texture_halvings(0, 256, 64) == 6);     // The short side stops at one pixel
    CHECK(texture_halvings(0.75f, 100, 100) == 1);
    CHECK(texture_halvings(0.5f, 0, 0) == 0);
}

TEST_CASE("halving averages each two by two, weighting colour by alpha")
{
    RgbaImage image { .width = 2, .height = 2 };
    image.pixels = { 200, 0, 0, 255, 0, 0, 0, 0, 0, 0, 0, 0, 100, 0, 0, 255 };
    const RgbaImage half = halved(image, 1);
    REQUIRE(half.width == 1);
    REQUIRE(half.height == 1);
    CHECK(half.pixels == std::vector<u8> { 150, 0, 0, 128 });
    CHECK(halved(image, 0).pixels == image.pixels);
    RgbaImage odd { .width = 3, .height = 1, .pixels = std::vector<u8>(12, 255) };
    CHECK(halved(odd, 1).width == 3); // A side of one pixel is not halved
}

TEST_CASE("a mip chain packs each halved level after the image, down to a side of one pixel")
{
    const RgbaImage image { .width = 8, .height = 2, .pixels = std::vector<u8>(8 * 2 * 4, 255) };
    const MipChain chain = mip_chain(&image, MipAlpha::Averaged);
    CHECK(chain.levels == 2); // 8x2, then 4x1
    CHECK(chain.pixels.size() == (8 * 2 + 4 * 1) * 4);
    const RgbaImage square { .width = 4, .height = 4, .pixels = std::vector<u8>(4 * 4 * 4, 255) };
    CHECK(mip_chain(&square, MipAlpha::Averaged).levels == 3);
    CHECK(mip_chain(&square, MipAlpha::Averaged).pixels.size() == (16 + 4 + 1) * 4);
    const RgbaImage broken { .width = 4, .height = 4, .pixels = std::vector<u8>(3, 0) };
    CHECK(mip_chain(&broken, MipAlpha::Averaged).levels == 1);
}

TEST_CASE("a cut-out's mip levels hold the share of pixels drawn at full size")
{
    // A 4x4 picture of 2x2 blocks in four kinds: three pixels drawn, one drawn, none, and four faint ones the
    // cut-out leaves out.
    RgbaImage image { .width = 4, .height = 4, .pixels = std::vector<u8>(4 * 4 * 4, 0) };
    const std::array<std::array<u8, 4>, 4> blocks { { { 255, 255, 255, 0 }, { 255, 0, 0, 0 }, { 0, 0, 0, 0 }, { 120, 120, 120, 120 } } };
    for (u32 y = 0; y < 4; ++y)
        for (u32 x = 0; x < 4; ++x)
            image.pixels[(y * 4 + x) * 4 + 3] = blocks[(y / 2) * 2 + x / 2][(y % 2) * 2 + x % 2];
    const auto alpha = [](const MipChain& chain, u32 texel) { return chain.pixels[(16 + texel) * 4 + 3]; }; // Second level
    const MipChain coverage = mip_chain(&image, MipAlpha::Coverage);
    CHECK(coverage.levels == 3);
    CHECK(alpha(coverage, 0) == 191);
    CHECK(alpha(coverage, 1) == 64);
    CHECK(alpha(coverage, 2) == 0);
    CHECK(alpha(coverage, 3) == 0); // Left out at full size, it stays out
    CHECK(alpha(mip_chain(&image, MipAlpha::Averaged), 3) == 120);
    CHECK(coverage.pixels[3] == 255); // The image itself as it was
    // Opaque pictures are not touched.
    const RgbaImage opaque { .width = 4, .height = 4, .pixels = std::vector<u8>(4 * 4 * 4, 255) };
    CHECK(mip_chain(&opaque, MipAlpha::Coverage).pixels == mip_chain(&opaque, MipAlpha::Averaged).pixels);
}

TEST_CASE("a cut-out's mip levels take their colour from the pixels it draws")
{
    // Bright pixels drawn, and dark faint ones round them that the cut-out leaves out.
    RgbaImage image { .width = 2, .height = 2, .pixels = { 200, 200, 200, 255, 0, 0, 0, 100, 0, 0, 0, 100, 0, 0, 0, 100 } };
    CHECK(mip_chain(&image, MipAlpha::Averaged).pixels[16] < 200); // The second level, after the image's four pixels
    CHECK(mip_chain(&image, MipAlpha::Coverage).pixels[16] == 200);
}

TEST_CASE("a cut-out's clear mip texels take the colour of the drawn ones beside them")
{
    // The left half drawn bright, the right half clear and black: filtering across the edge should not darken it.
    RgbaImage image { .width = 4, .height = 4, .pixels = std::vector<u8>(4 * 4 * 4, 0) };
    for (u32 y = 0; y < 4; ++y)
        for (u32 x = 0; x < 2; ++x)
            for (usize c = 0; c < 4; ++c)
                image.pixels[(y * 4 + x) * 4 + c] = c == 3 ? 255 : 200;
    const usize right = (16 + 1) * 4; // The second level's top right texel
    CHECK(mip_chain(&image, MipAlpha::Averaged).pixels[right] == 0);
    const MipChain coverage = mip_chain(&image, MipAlpha::Coverage);
    CHECK(coverage.pixels[right] == 200);
    CHECK(coverage.pixels[right + 3] == 0); // Still clear
}
