// SPDX-License-Identifier: GPL-3.0-or-later
#include "ovl/overlay.hpp"

#include "builder.hpp"
#include "core/types.hpp"

#include <atomic>
#include <cstdint>
#include <doctest/doctest.h>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <vector>

using namespace rct3::test;
using rct3::ovl::Error;
using rct3::ovl::Overlay;

namespace
{

    namespace fs = std::filesystem;

    std::vector<std::byte> common_bytes()
    {
        // One string at address 0: "gamma:txt".
        return build_file(5, { { bytes_of_string(std::string("gamma:txt\0", 10)) } }, { });
    }

    std::vector<std::byte> unique_bytes()
    {
        // One symbol row whose name points at the common file's string (address 0).
        std::vector<std::byte> row;
        append_u32(&row, 0);
        append_u32(&row, 0x1234);
        append_u16(&row, 1);
        append_u16(&row, 0xFFFF);
        append_u32(&row, 7);
        return build_file(5, { { }, { }, { row } }, { });
    }

    void write(const fs::path* path, std::vector<std::byte> bytes)
    {
        std::ofstream out(*path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }

    // A scratch directory removed on scope exit.
    struct TempDir
    {
        fs::path path;
        TempDir()
        {
            static std::atomic<i32> counter { 0 };
            path = fs::temp_directory_path() / std::format("rct3pp_overlay_test_{}_{}", counter++, reinterpret_cast<std::uintptr_t>(this));
            fs::create_directories(path);
        }
        ~TempDir()
        {
            std::error_code ec;
            fs::remove_all(path, ec);
        }
    };

} // namespace

TEST_CASE("from_bytes resolves the unique file's names through the common file")
{
    auto overlay = Overlay::from_bytes(common_bytes(), unique_bytes());
    REQUIRE(overlay.has_value());

    CHECK(overlay->common().base == 0);
    REQUIRE(overlay->unique());
    CHECK(overlay->unique()->base == overlay->common().file.data_size);

    REQUIRE(overlay->unique()->symbols.size() == 1);
    CHECK(overlay->unique()->symbols[0].name == "gamma:txt");
    CHECK(overlay->unique()->symbols[0].data == 0x1234);

    CHECK(overlay->space().cstring_at(0) == "gamma:txt");
}

TEST_CASE("an overlay survives being moved")
{
    auto overlay = Overlay::from_bytes(common_bytes(), unique_bytes());
    REQUIRE(overlay.has_value());

    Overlay moved = std::move(*overlay);
    REQUIRE(moved.unique());
    REQUIRE(moved.unique()->symbols.size() == 1);
    // The name views must still point at live bytes after the move.
    CHECK(moved.unique()->symbols[0].name == "gamma:txt");
}

TEST_CASE("a common file alone loads without a unique part")
{
    auto overlay = Overlay::from_bytes(common_bytes(), std::nullopt);
    REQUIRE(overlay.has_value());
    CHECK(!overlay->unique());
}

TEST_CASE("bad bytes surface the parser error")
{
    CHECK(Overlay::from_bytes(bytes_of({ 1, 2, 3 }), std::nullopt).error() == Error::Truncated);
    CHECK(Overlay::from_bytes(common_bytes(), bytes_of({ 'N', 'O', 'P', 'E', 0, 0, 0, 0, 5, 0, 0, 0 })).error() == Error::BadMagic);
}

TEST_CASE("load finds the pair from either file or the stem")
{
    TempDir dir;
    const auto common_file = dir.path / "demo.common.ovl";
    write(&common_file, common_bytes());
    const auto unique_file = dir.path / "demo.unique.ovl";
    write(&unique_file, unique_bytes());

    for (const auto& name : { "demo.common.ovl", "demo.unique.ovl", "demo" })
    {
        CAPTURE(name);
        const auto path = dir.path / name;
        auto overlay = Overlay::load(&path);
        REQUIRE(overlay.has_value());
        REQUIRE(overlay->unique());
        CHECK(overlay->unique()->symbols[0].name == "gamma:txt");
    }
}

TEST_CASE("load tolerates a missing unique file but not a missing common file")
{
    TempDir dir;
    const auto solo_file = dir.path / "solo.common.ovl";
    write(&solo_file, common_bytes());
    const auto orphan_file = dir.path / "orphan.unique.ovl";
    write(&orphan_file, unique_bytes());

    auto solo = Overlay::load(&solo_file);
    REQUIRE(solo.has_value());
    CHECK(!solo->unique());

    CHECK(Overlay::load(&orphan_file).error() == Error::MissingFile);
    const auto nothing = dir.path / "nothing";
    CHECK(Overlay::load(&nothing).error() == Error::MissingFile);
}

TEST_CASE("a file's header tells which kinds of items it holds")
{
    TempDir dir;
    // The header of a file whose loaders have the tags `tags`.
    const auto header = [](std::initializer_list<std::string> tags) {
        Builder b;
        b.raw("FGRK", 4);
        b.put_u8(0x02), b.put_u8(0), b.put_u8(0), b.put_u8(0);
        b.put_u32(5), b.put_u32(0x10);
        b.put_u16(0), b.put_u16(0); // No stream block
        b.put_u32(0), b.put_u32(0); // No references
        b.put_u32(static_cast<u32>(tags.size()));
        for (const std::string& tag : tags)
            b.str("RCT3"), b.str("Loader"), b.put_u32(1), b.str(tag);
        for (usize i = 0; i < tags.size(); ++i)
            b.put_u32(static_cast<u32>(i)), b.put_u32(1); // Symbol count by loader
        return b.bytes;
    };
    const auto ride_file = dir.path / "Ride.common.ovl";
    write(&ride_file, header({ "ftx", "trr" }));
    const auto bend_file = dir.path / "Bend_data.common.ovl";
    write(&bend_file, header({ "tks" }));
    const auto broken_file = dir.path / "Broken.common.ovl";
    write(&broken_file, { std::byte { 'N' }, std::byte { 'O' } });
    CHECK(rct3::ovl::lists_loader(&ride_file, "trr"));
    CHECK_FALSE(rct3::ovl::lists_loader(&bend_file, "trr"));
    CHECK_FALSE(rct3::ovl::lists_loader(&broken_file, "trr"));
    const auto missing_file = dir.path / "Missing.common.ovl";
    CHECK_FALSE(rct3::ovl::lists_loader(&missing_file, "trr"));
}
