// SPDX-License-Identifier: GPL-3.0-or-later
#include "ovl/animal/species.hpp"

#include "../record_file.hpp"
#include "core/types.hpp"

#include <doctest/doctest.h>

using namespace rct3::test;
using rct3::ovl::animal::read_animal_species;

TEST_CASE("an animal species points to its animals and names its shelter")
{
    Pool pool;
    const u32 shelter = pool.add("burrow");
    const u32 own = pool.add("Wombat");
    pool.add("wombat:was");
    pool.add("WombatName:txt");
    pool.add("WombatDesc:txt");
    pool.add("WombatIcon:gsi");
    pool.add("BigWombat:txt");
    pool.add("SmallWombat:txt");
    pool.add("WombatAdult:gsi");
    pool.add("WombatYoung:gsi");
    pool.add("BigWombat:mdl");
    pool.add("wombat:wad");
    const u32 at = pool.base();
    // The species, then two animal blocks and the statistics; the female slots are null.
    std::vector<std::byte> bytes;
    put(&bytes, { 0, own, 0, 0, 0, 0, at + 0x40, 0, at + 0x74, 0, 0, at + 0xA8, shelter, 0, bits(1.5f) });
    bytes.resize(0x40, std::byte { 0 });
    for (const u32 price : { 12500u, 16000u })
    {
        const usize start = bytes.size();
        bytes.resize(start + 0x34, std::byte { 0 });
        std::vector<std::byte> p;
        put(&p, { price, bits(0.7f) });
        std::copy(p.begin(), p.end(), bytes.begin() + static_cast<std::ptrdiff_t>(start + 0x14));
    }
    put(&bytes, { 0, 0, 70, 12, 0, 0, 3, 2, 5 });
    const auto overlay = make_record_overlay(5, &pool, "wombat:was", bytes, { { 8, "WombatName:txt" }, { 0xC, "WombatDesc:txt" }, { 0x10, "WombatIcon:gsi" }, { 0x40, "BigWombat:mdl" }, { 0x40 + 0x04, "wombat:wad" }, { 0x40 + 0x1C, "BigWombat:txt" }, { 0x40 + 0x30, "WombatAdult:gsi" }, { 0x74 + 0x1C, "SmallWombat:txt" }, { 0x74 + 0x30, "WombatYoung:gsi" } });
    const auto items = read_animal_species(&overlay, &overlay.common());
    REQUIRE(items.size() == 1);
    CHECK(items[0].name == "wombat");
    REQUIRE(items[0].species.has_value());
    const auto& s = *items[0].species;
    CHECK(s.name_text == "WombatName");
    CHECK(s.description_text == "WombatDesc");
    CHECK(s.icon == "WombatIcon");
    CHECK(s.own_name == "Wombat");
    CHECK(s.shelter == "burrow");
    CHECK(s.fence_strength == doctest::Approx(1.5f));
    REQUIRE(s.breeding.has_value());
    CHECK(s.breeding->contentment == 70);
    CHECK(s.care.space == 12);
    CHECK(s.breeding->rest_months == 3);
    CHECK(s.breeding->litter == 2);
    CHECK(s.breeding->pregnant_months == 5);
    REQUIRE(s.variants[0].has_value());
    CHECK(s.variants[0]->model == "BigWombat");
    CHECK(s.variants[0]->motions == "wombat");
    CHECK(s.variants[0]->description_text == "BigWombat");
    CHECK(s.variants[0]->icon == "WombatAdult");
    CHECK(s.variants[0]->price == 12500);
    CHECK(s.variants[0]->rarity == doctest::Approx(0.7f));
    CHECK_FALSE(s.variants[1].has_value());
    REQUIRE(s.variants[2].has_value());
    CHECK(s.variants[2]->model.empty());
    CHECK(s.variants[2]->description_text == "SmallWombat");
    CHECK(s.variants[2]->price == 16000);
    CHECK_FALSE(s.variants[3].has_value());
}

TEST_CASE("an animal pointer outside the data leaves that animal out")
{
    Pool pool;
    pool.add("lost:was");
    std::vector<std::byte> bytes;
    put(&bytes, { 0, 0, 0, 0, 0, 0, 1u << 30 });
    bytes.resize(0x3C, std::byte { 0 });
    const auto overlay = make_record_overlay(5, &pool, "lost:was", bytes);
    const auto items = read_animal_species(&overlay, &overlay.common());
    REQUIRE(items[0].species.has_value());
    CHECK_FALSE(items[0].species->variants[0].has_value());
    CHECK(items[0].species->shelter.empty());
    CHECK_FALSE(items[0].species->breeding.has_value());
}

TEST_CASE("an animal species gives the space, appetite, appeal, sociability and use of water its animals have, from its care blocks")
{
    Pool pool;
    pool.add("wombat:was");
    const u32 at = pool.base();
    // The species with its nature block after it, then its statistics block.
    std::vector<std::byte> bytes;
    put(&bytes, { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, at + 0x3C, at + 0x4C });
    bytes.resize(0x3C, std::byte { 0 });
    put(&bytes, { 7, 11, 16, 5 });
    put(&bytes, { 0, 0, 95, 40 });
    const auto overlay = make_record_overlay(5, &pool, "wombat:was", bytes);
    const auto items = read_animal_species(&overlay, &overlay.common());
    REQUIRE(items[0].species.has_value());
    CHECK(items[0].species->care.appetite == 7);
    CHECK(items[0].species->care.appeal == 11);
    CHECK(items[0].species->care.sociability == 16);
    CHECK(items[0].species->care.water == 5);
    CHECK(items[0].species->care.space == 40);
}

TEST_CASE("an animal species names the species it preys on, from its statistics block")
{
    Pool pool;
    const u32 gnu = pool.add("gnu");
    const u32 hare = pool.add("Hare");
    pool.add("jackal:was");
    const u32 at = pool.base();
    // The species, its statistics block after it, then the list of its prey.
    std::vector<std::byte> bytes;
    put(&bytes, { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, at + 0x3C });
    bytes.resize(0x3C, std::byte { 0 });
    put(&bytes, { 2, at + 0x4C, 95, 120 });
    put(&bytes, { gnu, hare });
    const auto overlay = make_record_overlay(5, &pool, "jackal:was", bytes);
    const auto items = read_animal_species(&overlay, &overlay.common());
    REQUIRE(items[0].species.has_value());
    REQUIRE(items[0].species->prey.size() == 2);
    CHECK(items[0].species->prey[0] == "gnu");
    CHECK(items[0].species->prey[1] == "Hare");
}

TEST_CASE("a prey count over the list's bytes leaves the prey out")
{
    Pool pool;
    pool.add("jackal:was");
    const u32 at = pool.base();
    std::vector<std::byte> bytes;
    put(&bytes, { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, at + 0x3C });
    bytes.resize(0x3C, std::byte { 0 });
    put(&bytes, { 40, at + 0x4C, 95, 120 });
    const auto overlay = make_record_overlay(5, &pool, "jackal:was", bytes);
    const auto items = read_animal_species(&overlay, &overlay.common());
    REQUIRE(items[0].species.has_value());
    CHECK(items[0].species->prey.empty());
}

TEST_CASE("an animal's sounds name the motion each goes with, its pitch and volume, and how far it is heard")
{
    Pool pool;
    pool.add("wombat:was");
    pool.add("Grunt:snd");
    pool.add("Snore:snd");
    const u32 at = pool.base();
    // The species, its one animal block with two sounds, then the sounds; the second keeps the usual distances.
    std::vector<std::byte> bytes;
    put(&bytes, { 0, 0, 0, 0, 0, 0, at + 0x40 });
    bytes.resize(0x40, std::byte { 0 });
    bytes.resize(0x40 + 0x50, std::byte { 0 });
    put(&bytes, { 2, at + 0x98 });
    put(&bytes, { 0, 21, bits(0.5f), bits(0.8f), bits(1.2f), bits(0.3f), bits(0.6f), bits(4), bits(40), 0, 0 });
    put(&bytes, { 0, 15, 0, bits(1), bits(1), bits(1), bits(1), bits(-1), bits(-1), 0, 0 });
    const auto overlay = make_record_overlay(5, &pool, "wombat:was", bytes, { { 0x98, "Grunt:snd" }, { 0x98 + 0x2C, "Snore:snd" } });
    const auto items = read_animal_species(&overlay, &overlay.common());
    REQUIRE(items[0].species.has_value());
    REQUIRE(items[0].species->variants[0].has_value());
    const auto& sounds = items[0].species->variants[0]->sounds;
    REQUIRE(sounds.size() == 2);
    CHECK(sounds[0].sound == "Grunt");
    CHECK(sounds[0].motion == 21);
    CHECK(sounds[0].delay == 0.5f);
    CHECK(sounds[0].pitch_low == 0.8f);
    CHECK(sounds[0].pitch_high == 1.2f);
    CHECK(sounds[0].volume_low == 0.3f);
    CHECK(sounds[0].volume_high == 0.6f);
    CHECK(sounds[0].near == 4);
    CHECK(sounds[0].far == 40);
    CHECK(sounds[1].sound == "Snore");
    CHECK(sounds[1].motion == 15);
    CHECK(sounds[1].near == 10);
    CHECK(sounds[1].far == 100);
}

TEST_CASE("an animal says how dangerous it is to people, from its block past the first read")
{
    Pool pool;
    pool.add("wombat:was");
    const u32 at = pool.base();
    // The species with its grown male and a young male; only the grown one's block reaches that far.
    std::vector<std::byte> bytes;
    put(&bytes, { 0, 0, 0, 0, 0, 0, at + 0x40, 0, at + 0x98 });
    bytes.resize(0x40, std::byte { 0 });
    bytes.resize(0x40 + 0x4C, std::byte { 0 });
    put(&bytes, { 3, 0, 0 });
    bytes.resize(0x98 + 0x34, std::byte { 0 });
    const auto overlay = make_record_overlay(5, &pool, "wombat:was", bytes, { });
    const auto items = read_animal_species(&overlay, &overlay.common());
    REQUIRE(items[0].species.has_value());
    REQUIRE(items[0].species->variants[0].has_value());
    REQUIRE(items[0].species->variants[2].has_value());
    CHECK(items[0].species->variants[0]->danger == 3);
    CHECK(items[0].species->variants[2]->danger == 0);
}
