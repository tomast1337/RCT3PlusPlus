// SPDX-License-Identifier: GPL-3.0-or-later
#include "ovl/animated_ride.hpp"

#include "core/types.hpp"
#include "record_file.hpp"

#include <doctest/doctest.h>

using namespace rct3::test;
using rct3::ovl::read_animated_rides;

TEST_CASE("version 5 animated rides, with the type id offset removed")
{
    Pool pool;
    pool.add("Carousel:anr");
    pool.add("CarouselName:txt");
    pool.add("CarouselDescription:txt");
    pool.add("CarouselIcon:gsi");
    pool.add("Carousel:sid");
    pool.add("Path:spl");
    std::vector<u32> w(0xC4 / 4 + 2, 0);
    w[0x70 / 4] = 768 + 4;
    w[0x80 / 4] = 626;
    w[0x84 / 4] = static_cast<u32>(-566);
    w[0x90 / 4] = 4960;
    w[0x2C / 4] = 0xFFFFFFFF; // The guests: the default, which follows
    w[0x48 / 4] = 55;
    w[0x30 / 4] = 11; // How riders sit
    std::vector<std::byte> bytes;
    for (auto v : w)
        append_u32(&bytes, v);
    const auto overlay = make_record_overlay(5, &pool, "Carousel:anr", bytes, { { 0x18, "Carousel:sid" }, { 0x74, "CarouselName:txt" }, { 0x78, "CarouselDescription:txt" }, { 0x7C, "CarouselIcon:gsi" }, { 0x94, "Path:spl" }, { 0xB4, "Path:spl" }, { 0xC0, "Path:spl" } });
    const auto items = read_animated_rides(&overlay, &overlay.common());
    REQUIRE(items.size() == 1);
    REQUIRE(items[0].ride.has_value());
    const auto& r = *items[0].ride;
    CHECK(r.info.type_id == 4);
    CHECK(r.info.name_text == "CarouselName");
    CHECK(r.info.description_text == "CarouselDescription");
    CHECK(r.info.icon == "CarouselIcon");
    CHECK(r.info.style == "Carousel");
    CHECK(r.info.spline == "Path");
    CHECK(r.info.value_a == 626);
    CHECK(r.info.value_b == -566);
    CHECK(r.info.value_c == 4960);
    CHECK(r.splines[0] == "Path");
    CHECK(r.splines[3] == "Path");
    CHECK(r.guests == 55u);
    CHECK(r.seating == 11);
}

TEST_CASE("version 1 animated rides keep their guests in whichever of two places is marked")
{
    for (const u32 at : { 0x30u, 0x38u })
    {
        CAPTURE(at);
        Pool pool;
        pool.add("Carousel:anr");
        std::vector<u32> w(0x60 / 4, 0);
        w[at / 4] = 30;
        w[(at + 0x0C) / 4] = 1;
        w[(at + 0x10) / 4] = 0xFFFFFFFF;
        w[(at + 4) / 4] = 22;
        std::vector<std::byte> bytes;
        for (auto v : w)
            append_u32(&bytes, v);
        const auto overlay = make_record_overlay(1, &pool, "Carousel:anr", bytes);
        const auto items = read_animated_rides(&overlay, &overlay.common());
        REQUIRE(items[0].ride.has_value());
        CHECK(items[0].ride->guests == 30u);
        CHECK(items[0].ride->seating == 22);
    }
}

TEST_CASE("a version 5 animated ride without its last spline slot is still read")
{
    Pool pool;
    pool.add("Carousel:anr");
    std::vector<std::byte> bytes(0xC0, std::byte { 0 }); // ends where the fourth slot would start
    const auto overlay = make_record_overlay(5, &pool, "Carousel:anr", bytes);
    const auto items = read_animated_rides(&overlay, &overlay.common());
    REQUIRE(items.size() == 1);
    REQUIRE(items[0].ride.has_value());
    CHECK(items[0].ride->splines[3].empty());
}

TEST_CASE("an animated ride too short for its fields is unreadable")
{
    Pool pool;
    pool.add("Carousel:anr");
    std::vector<std::byte> bytes(0x40, std::byte { 0 });
    const auto overlay = make_record_overlay(5, &pool, "Carousel:anr", bytes);
    const auto items = read_animated_rides(&overlay, &overlay.common());
    REQUIRE(items.size() == 1);
    CHECK_FALSE(items[0].ride.has_value());
}

TEST_CASE("an animated ride whose seating word is out of range has no seating")
{
    Pool pool;
    pool.add("Carousel:anr");
    std::vector<u32> w(0xC4 / 4 + 2, 0);
    w[0x2C / 4] = 40;
    w[0x30 / 4] = 300;
    std::vector<std::byte> bytes;
    for (auto v : w)
        append_u32(&bytes, v);
    const auto overlay = make_record_overlay(5, &pool, "Carousel:anr", bytes);
    const auto items = read_animated_rides(&overlay, &overlay.common());
    REQUIRE(items[0].ride.has_value());
    CHECK(items[0].ride->guests == 40u);
    CHECK_FALSE(items[0].ride->seating.has_value());
}

TEST_CASE("an animated ride's worth is its amounts summed by what they go by, those under a condition left out")
{
    constexpr u32 kLater = 1u << 24; // What an amount goes by, as files after version 1 write it
    Pool pool;
    pool.add("Carousel:anr");
    const u32 base = pool.base();
    std::vector<u32> w(0xC4 / 4 + 2, 0);
    w[0x2C / 4] = 30;
    // The list of entries, then the entries, after the record's own fields.
    const u32 list = static_cast<u32>(w.size());
    const auto entry = [&](std::vector<u32> words) {
        const u32 at = static_cast<u32>(w.size());
        w.insert(w.end(), words.begin(), words.end());
        return base + at * 4;
    };
    w.resize(w.size() + 7, 0); // Room for six entries and the 0 that ends the list
    std::vector<u32> entries {
        entry({ 12, bits(50), bits(10), 0 }),                                       // Weights: not an amount
        entry({ 8, bits(0.2f), bits(0.35f), bits(0.35f), kLater | 2, bits(0.5f) }), // Each circuit
        entry({ 8, bits(0.7f), 0, 0, kLater | 5, bits(1) }),                        // The most scenery adds
        entry({ 8, bits(1.5f), bits(0.5f), bits(0.75f), kLater | 0, bits(1) }),     // Always
        entry({ 7, kLater | 3, bits(4) }),                                          // A condition...
        entry({ 8, bits(9), bits(9), bits(9), kLater | 0, bits(1) }),               // ...whose amount is left out
    };
    for (usize k = 0; k < entries.size(); ++k)
        w[list + k] = entries[k];
    w[0x2C / 4 + 2] = base + list * 4;
    std::vector<std::byte> bytes;
    for (auto v : w)
        append_u32(&bytes, v);
    const auto overlay = make_record_overlay(5, &pool, "Carousel:anr", bytes);
    const auto items = read_animated_rides(&overlay, &overlay.common());
    REQUIRE(items[0].ride.has_value());
    REQUIRE(items[0].ride->ratings.has_value());
    const auto& worth = *items[0].ride->ratings;
    CHECK(worth.fixed[0] == doctest::Approx(1.5));
    CHECK(worth.fixed[2] == doctest::Approx(0.75));
    CHECK(worth.per_circuit[1] == doctest::Approx(0.175));
    CHECK(worth.scenery[0] == doctest::Approx(0.7));
    CHECK(worth.scenery[1] == doctest::Approx(0));

    SUBCASE("a list with an entry off its block is not read")
    {
        std::vector<u32> broken = w;
        broken[list + 1] = base + (1u << 30);
        std::vector<std::byte> b;
        for (auto v : broken)
            append_u32(&b, v);
        const auto bad = make_record_overlay(5, &pool, "Carousel:anr", b);
        CHECK_FALSE(read_animated_rides(&bad, &bad.common())[0].ride->ratings.has_value());
    }
}
