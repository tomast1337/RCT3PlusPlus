// SPDX-License-Identifier: GPL-3.0-or-later
#include "image/picture_file.hpp"

#include "core/types.hpp"

#include <array>
#include <cstdint>
#include <doctest/doctest.h>
#include <filesystem>
#include <fstream>
#include <vector>

using namespace rct3;
namespace fs = std::filesystem;

namespace
{
    template<usize N> std::vector<std::byte> bytes(const std::array<u8, N>* values)
    {
        std::vector<std::byte> out;
        for (const u8 v : *values)
            out.push_back(static_cast<std::byte>(v));
        return out;
    }

    // Made for these tests: a 2x2 picture of red, green, blue and half-clear white.
    constexpr std::array<u8, 82> kPng = {
        0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02, 0x08, 0x06, 0x00, 0x00, 0x00, 0x72, 0xb6, 0x0d, 0x24, 0x00, 0x00, 0x00, 0x19, 0x49, 0x44, 0x41, 0x54, 0x08, 0xd7, 0x05, 0xc1, 0x01, 0x0d, 0x00, 0x00, 0x08, 0xc0, 0x20, 0xdc, 0x2c, 0x6e, 0xf2, 0x0b, 0x22, 0x69, 0x47, 0xe2, 0x1e, 0x3f, 0x80, 0x06, 0x81, 0xca, 0x6f, 0xcb, 0x7d, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82,
    };

    // Made for these tests: an 8x8 picture of one colour, (60, 120, 180).
    constexpr std::array<u8, 285> kJpeg = {
        0xff, 0xd8, 0xff, 0xe0, 0x00, 0x10, 0x4a, 0x46, 0x49, 0x46, 0x00, 0x01, 0x01, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0xff, 0xdb, 0x00, 0x43, 0x00, 0x02, 0x01, 0x01, 0x01, 0x01, 0x01, 0x02, 0x01, 0x01, 0x01, 0x02, 0x02, 0x02, 0x02, 0x02, 0x04, 0x03, 0x02, 0x02, 0x02, 0x02, 0x05, 0x04, 0x04, 0x03, 0x04, 0x06, 0x05, 0x06, 0x06, 0x06, 0x05, 0x06, 0x06, 0x06, 0x07, 0x09, 0x08, 0x06, 0x07, 0x09, 0x07, 0x06, 0x06, 0x08, 0x0b, 0x08,
        0x09, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x06, 0x08, 0x0b, 0x0c, 0x0b, 0x0a, 0x0c, 0x09, 0x0a, 0x0a, 0x0a, 0xff, 0xdb, 0x00, 0x43, 0x01, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x05, 0x03, 0x03, 0x05, 0x0a, 0x07, 0x06, 0x07, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a,
        0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a, 0xff, 0xc0, 0x00, 0x11, 0x08, 0x00, 0x08, 0x00, 0x08, 0x03, 0x01, 0x11, 0x00, 0x02, 0x11, 0x01, 0x03, 0x11, 0x01, 0xff, 0xc4, 0x00, 0x14, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07, 0xff, 0xc4, 0x00, 0x14, 0x10, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0xc4, 0x00, 0x14, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0xff, 0xc4, 0x00, 0x14, 0x11, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0xda, 0x00, 0x0c, 0x03, 0x01, 0x00, 0x02, 0x11, 0x03, 0x11, 0x00, 0x3f, 0x00, 0x33, 0x28, 0x07, 0x37, 0xff, 0xd9,
    };

    /// A bottom-up 24-bit BMP, its rows padded to 4 bytes.
    std::vector<std::byte> bmp(i32 width, i32 height, u8 blue, u8 green, u8 red)
    {
        const i32 row = (width * 3 + 3) / 4 * 4;
        const i32 size = 54 + row * height;
        std::vector<std::byte> out(static_cast<usize>(size));
        const auto put = [&](i32 at, u32 value, i32 count) {
            for (i32 i = 0; i < count; ++i)
                out[static_cast<usize>(at + i)] = static_cast<std::byte>((value >> (8 * i)) & 0xff);
        };
        put(0, 'B' | ('M' << 8), 2);
        put(2, static_cast<u32>(size), 4);
        put(10, 54, 4);
        put(14, 40, 4);
        put(18, static_cast<u32>(width), 4);
        put(22, static_cast<u32>(height), 4);
        put(26, 1, 2);
        put(28, 24, 2);
        for (i32 y = 0; y < height; ++y)
        {
            for (i32 x = 0; x < width; ++x)
            {
                const i32 at = 54 + y * row + x * 3;
                put(at, blue, 1);
                put(at + 1, green, 1);
                put(at + 2, red, 1);
            }
        }
        return out;
    }
} // namespace

TEST_CASE("png pictures keep their colours and alpha")
{
    const auto image = image::decode_picture(bytes(&kPng));
    REQUIRE(image);
    CHECK(image->width == 2);
    CHECK(image->height == 2);
    const std::vector<u8> expected { 255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 128 };
    CHECK(image->pixels == expected);
}

TEST_CASE("jpeg pictures decode near their colour")
{
    const auto image = image::decode_picture(bytes(&kJpeg));
    REQUIRE(image);
    CHECK(image->width == 8);
    CHECK(image->height == 8);
    CHECK(image->pixels[0] == doctest::Approx(60).epsilon(0.05));
    CHECK(image->pixels[1] == doctest::Approx(120).epsilon(0.05));
    CHECK(image->pixels[2] == doctest::Approx(180).epsilon(0.05));
    CHECK(image->pixels[3] == 255);
}

TEST_CASE("bmp pictures come out top row first")
{
    const auto image = image::decode_picture(bmp(3, 2, 10, 20, 30));
    REQUIRE(image);
    CHECK(image->width == 3);
    CHECK(image->height == 2);
    CHECK(image->pixels[0] == 30);
    CHECK(image->pixels[1] == 20);
    CHECK(image->pixels[2] == 10);
    CHECK(image->pixels[3] == 255);
}

TEST_CASE("other data and huge pictures are errors")
{
    CHECK_FALSE(image::decode_picture({ }));
    const std::vector<std::byte> junk(64, std::byte { 7 });
    CHECK_FALSE(image::decode_picture(junk));
    auto cut = bytes(&kPng);
    cut.resize(40);
    CHECK_FALSE(image::decode_picture(cut));
    CHECK_FALSE(image::decode_picture(bmp(5000, 1, 0, 0, 0)));
}

TEST_CASE("pictures load from files named by their kind")
{
    const std::filesystem::path path = "a/b/Shot.JPG";
    CHECK(image::is_picture_file(&path));
    const std::filesystem::path jpeg_file = "x.jpeg";
    CHECK(image::is_picture_file(&jpeg_file));
    const std::filesystem::path png_file = "x.png";
    CHECK(image::is_picture_file(&png_file));
    const std::filesystem::path bmp_file = "x.Bmp";
    CHECK(image::is_picture_file(&bmp_file));
    const std::filesystem::path tga_file = "x.tga";
    CHECK(image::is_picture_file(&tga_file));
    const std::filesystem::path txt_file = "x.txt";
    CHECK_FALSE(image::is_picture_file(&txt_file));
    const std::filesystem::path bare_extension = "jpg";
    CHECK_FALSE(image::is_picture_file(&bare_extension));

    const fs::path dir = fs::temp_directory_path() / "rct3pp_picture_test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    const auto data = bmp(2, 2, 1, 2, 3);
    std::ofstream(dir / "a.bmp", std::ios::binary).write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    const auto picture = dir / "a.bmp";
    const auto image = image::load_picture(&picture);
    REQUIRE(image);
    CHECK(image->width == 2);
    const auto missing_picture = dir / "missing.bmp";
    CHECK_FALSE(image::load_picture(&missing_picture));

    std::ofstream(dir / "notes.txt") << "not a picture";
    std::ofstream(dir / "0.PNG") << "x";
    fs::create_directories(dir / "folder.jpg");
    CHECK(image::list_pictures(&dir) == std::vector { dir / "0.PNG", dir / "a.bmp" });
    const auto missing_dir = dir / "missing";
    CHECK(image::list_pictures(&missing_dir).empty());
    fs::remove_all(dir);
}
