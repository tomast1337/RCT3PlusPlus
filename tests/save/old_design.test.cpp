// SPDX-License-Identifier: GPL-3.0-or-later
#include "save/old_design.hpp"

#include "core/types.hpp"

#include <cstddef>
#include <doctest/doctest.h>
#include <vector>

using namespace rct3;
using namespace rct3::save;

namespace
{

    // Synthetic designs: a header of zeros with a few invented fields, a short track, packed as the earlier games
    // pack their files. Runs of one byte go out as repeats, the rest as literal stretches.
    std::vector<std::byte> pack(const std::vector<u8>* bytes)
    {
        std::vector<std::byte> out;
        usize i = 0;
        while (i < bytes->size())
        {
            usize run = 1;
            while (i + run < bytes->size() && run < 128 && (*bytes)[i + run] == (*bytes)[i])
                ++run;
            if (run >= 3)
            {
                out.push_back(static_cast<std::byte>(257 - run));
                out.push_back(static_cast<std::byte>((*bytes)[i]));
                i += run;
                continue;
            }
            usize literal = 1;
            while (i + literal < bytes->size() && literal < 128 && !(i + literal + 2 < bytes->size() && (*bytes)[i + literal] == (*bytes)[i + literal + 1] && (*bytes)[i + literal] == (*bytes)[i + literal + 2]))
                ++literal;
            out.push_back(static_cast<std::byte>(literal - 1));
            for (usize k = 0; k < literal; ++k)
                out.push_back(static_cast<std::byte>((*bytes)[i + k]));
            i += literal;
        }
        out.insert(out.end(), 4, std::byte { 0 }); // checksum, not checked
        return out;
    }

    /// The second game's form: a ride of `type`, a vehicle name, three pieces, one entrance, two scenery items.
    std::vector<u8> second_game_design(u8 type)
    {
        std::vector<u8> d(0xA3, 0);
        d[0x00] = type;
        d[0x06] = 3;
        d[0x07] = 2 << 2;
        d[0x4C] = 2;
        d[0x4D] = 5;
        d[0x5B] = 61;
        d[0x5C] = 52;
        d[0x5D] = 33;
        const char name[] = "TESTCAR ";
        for (usize i = 0; i < 8; ++i)
            d[0x74 + i] = static_cast<u8>(name[i]);
        d[0x80] = 7;
        d[0x81] = 12;
        for (const u8 b : { 2, 0, 0, 0x80, 99, 0x05, 0xFF })
            d.push_back(b);
        for (const u8 b : { 1, 2, 3, 4, 5, 6, 0xFF })
            d.push_back(b);
        for (i32 k = 0; k < 2; ++k)
            d.insert(d.end(), 22, 9);
        d.push_back(0xFF);
        return d;
    }

} // namespace

TEST_CASE("old design: a second game design reads its header, track and scenery count")
{
    const std::vector<u8> raw = second_game_design(15);
    const auto design = read_old_design(pack(&raw));
    REQUIRE(design);
    CHECK(design->game == OldGame::Second);
    CHECK(design->ride_type == 15);
    CHECK(design->vehicle == "TESTCAR");
    CHECK(design->mode == 3);
    CHECK(design->trains == 2);
    CHECK(design->cars_per_train == 5);
    CHECK(design->excitement == 61);
    CHECK(design->nausea == 33);
    CHECK(design->width == 7);
    CHECK(design->length == 12);
    REQUIRE(design->pieces.size() == 3);
    CHECK(design->pieces[1].type == 0);
    CHECK(design->pieces[1].chain());
    CHECK(design->pieces[2].type == 99);
    CHECK(design->pieces[2].low_bits() == 5);
    CHECK(design->scenery == 2);
}

TEST_CASE("old design: the first game's forms keep their track at their own offsets")
{
    for (const auto [form, at] : { std::pair { 0, 0x38 }, std::pair { 1, 0xC4 } })
    {
        std::vector<u8> d(static_cast<usize>(at), 0);
        d[0x00] = 19;
        d[0x01] = 31;
        d[0x07] = static_cast<u8>(form << 2);
        d[0x24] = 1;
        d[0x33] = 70;
        for (const u8 b : { 2, 0, 6, 0, 3, 0, 0xFF })
            d.push_back(b);
        const auto design = read_old_design(pack(&d));
        REQUIRE(design);
        CHECK(design->game == (form == 0 ? OldGame::First : OldGame::FirstExpansion));
        CHECK(design->vehicle_number == 31);
        CHECK(design->trains == 1);
        CHECK(design->excitement == 70);
        CHECK(design->pieces.size() == 3);
        CHECK(design->scenery == 0);
    }
}

TEST_CASE("old design: mazes, flat rides and broken files are refused with a reason")
{
    std::vector<u8> maze = second_game_design(20);
    CHECK(read_old_design(pack(&maze)).error() == OldDesignError::Maze);

    std::vector<u8> flat(0xA3, 0);
    flat[0x07] = 2 << 2;
    for (const u8 b : { 7, 0, 0xFF })
        flat.push_back(b);
    CHECK(read_old_design(pack(&flat)).error() == OldDesignError::FlatRide);

    std::vector<u8> open_ended = second_game_design(15);
    open_ended.resize(0xA3 + 4);
    CHECK(read_old_design(pack(&open_ended)).error() == OldDesignError::TooShort);

    std::vector<u8> unknown = second_game_design(15);
    unknown[0x07] = 3 << 2;
    CHECK(read_old_design(pack(&unknown)).error() == OldDesignError::UnknownForm);

    // A repeat with no byte after it.
    const std::vector<std::byte> cut { std::byte { 0x90 }, std::byte { 0 }, std::byte { 0 }, std::byte { 0 }, std::byte { 0 } };
    CHECK(read_old_design(cut).error() == OldDesignError::BadPacking);
    CHECK(read_old_design({ }).error() == OldDesignError::TooShort);
}
