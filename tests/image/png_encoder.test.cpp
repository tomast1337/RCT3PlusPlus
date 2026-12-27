// SPDX-License-Identifier: GPL-3.0-or-later
#include "image/png_encoder.hpp"

#include "core/types.hpp"
#include "image/picture_file.hpp"

#include <cstdint>
#include <doctest/doctest.h>
#include <filesystem>
#include <fstream>

using namespace rct3;

TEST_CASE("an encoded image decodes to the same pixels")
{
    SUBCASE("a small one")
    {
        const ovl::texture::RgbaImage image { 2, 2, { 255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 128 } };
        const auto decoded = image::decode_picture(image::encode_png(&image));
        REQUIRE(decoded);
        CHECK(decoded->width == 2);
        CHECK(decoded->height == 2);
        CHECK(decoded->pixels == image.pixels);
    }
    SUBCASE("one larger than a stored block")
    {
        ovl::texture::RgbaImage image { 200, 100, { } };
        image.pixels.resize(usize { image.width } * image.height * 4);
        for (usize i = 0; i < image.pixels.size(); ++i)
            image.pixels[i] = static_cast<u8>(i * 7);
        const auto decoded = image::decode_picture(image::encode_png(&image));
        REQUIRE(decoded);
        CHECK(decoded->pixels == image.pixels);
    }
}

TEST_CASE("an image of flat colours and noise packs smaller than its pixels and decodes the same")
{
    ovl::texture::RgbaImage image { 320, 200, { } };
    image.pixels.resize(usize { image.width } * image.height * 4);
    u32 noise = 12345;
    for (u32 y = 0; y < image.height; ++y)
    {
        for (u32 x = 0; x < image.width; ++x)
        {
            u8* p = image.pixels.data() + (usize { y } * image.width + x) * 4;
            noise = noise * 1103515245u + 12345u;
            // Sky above, a gradient below, and a noisy band where neither repeats.
            const u8 shade = y < 80 ? u8 { 200 } : y < 120 ? static_cast<u8>(noise >> 24) : static_cast<u8>(x + y);
            p[0] = shade;
            p[1] = static_cast<u8>(shade / 2);
            p[2] = 90;
            p[3] = 255;
        }
    }
    const auto png = image::encode_png(&image);
    CHECK(png.size() < image.pixels.size() / 3);
    const auto decoded = image::decode_picture(png);
    REQUIRE(decoded);
    CHECK(decoded->pixels == image.pixels);
}

TEST_CASE("an image without its pixels encodes to nothing")
{
    const ovl::texture::RgbaImage rgba_image;
    CHECK(image::encode_png(&rgba_image).empty());
    const ovl::texture::RgbaImage too_few_pixels { 4, 4, { 1, 2, 3 } };
    CHECK(image::encode_png(&too_few_pixels).empty());
}

TEST_CASE("numbered pictures go one past the highest number and never replace a file")
{
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "rct3pp_numbered_png";
    fs::remove_all(dir);
    fs::create_directories(dir);
    const ovl::texture::RgbaImage image { 1, 1, { 1, 2, 3, 255 } };

    const auto first = image::save_numbered_png(&dir, "shot_", &image);
    REQUIRE(first);
    CHECK(first->filename() == "shot_0001.png");
    {
        std::ofstream(dir / "shot_0007.png") << "kept";
    }
    {
        std::ofstream(dir / "shot_extra.png") << "not a number";
    }
    {
        std::ofstream(dir / "other_0042.png") << "another prefix";
    }
    const auto next = image::save_numbered_png(&dir, "shot_", &image);
    REQUIRE(next);
    CHECK(next->filename() == "shot_0008.png");
    CHECK(fs::file_size(dir / "shot_0007.png") == 4);
    const ovl::texture::RgbaImage rgba_image;
    CHECK_FALSE(image::save_numbered_png(&dir, "shot_", &rgba_image));
    fs::remove_all(dir);
}

TEST_CASE("a typed name in the prefix stays inside the folder")
{
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "rct3pp_named_png";
    fs::remove_all(dir);
    fs::create_directories(dir);
    const ovl::texture::RgbaImage rgba_image { 1, 1, { 1, 2, 3, 255 } };
    const auto saved = image::save_numbered_png(&dir, "../Ann: B/C at photo spot_", &rgba_image);
    REQUIRE(saved);
    CHECK(saved->parent_path() == dir);
    CHECK(saved->filename() == "___Ann_ B_C at photo spot_0001.png");
    fs::remove_all(dir);
}
