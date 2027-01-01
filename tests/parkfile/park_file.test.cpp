// SPDX-License-Identifier: GPL-3.0-or-later
#include "parkfile/park_file.hpp"

#include "core/types.hpp"
#include "parkfile/binary.hpp"
#include "simulation/animal_looks.hpp"
#include "simulation/animals.hpp"
#include "simulation/component_tags.hpp"
#include "simulation/components.hpp"
#include "simulation/crowds.hpp"
#include "simulation/fingerprint.hpp"
#include "simulation/guest_edits.hpp"
#include "simulation/guests.hpp"
#include "simulation/parties.hpp"
#include "simulation/rides.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/staff/patrol.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <doctest/doctest.h>
#include <limits>
#include <optional>
#include <string_view>
#include <vector>

using namespace rct3;
using simulation::SimWorld;

namespace
{
    SimWorld two_guests()
    {
        SimWorld world;
        world.tick = 1234;
        world.seed = random::Seed { 0xC0FF };
        auto& r = world.registry;
        const auto a = r.create();
        r.emplace<simulation::Visitor>(a, simulation::AgeGroup::Teen, true, "Ada Example", i64 { 7 }, true);
        r.emplace<simulation::Pose>(a, glm::vec3 { 1.5f, 2.0f, -3.25f }, 0.5f);
        r.emplace<simulation::Needs>(a, 0.1f, 0.9f, 0.3f);
        r.emplace<simulation::Mood>(a, 0.8f, 0.6f, 0.0f);
        r.emplace<simulation::Wallet>(a, units::Money { 2550 }, units::Money { 9000 }, units::Money { 1000 }, units::Money { 700 });
        const auto gone = r.create();
        const auto b = r.create();
        r.destroy(gone); // A gap in the ids
        r.emplace<simulation::Visitor>(b, simulation::AgeGroup::Child, false, "", i64 { 0 });
        r.emplace<simulation::Pose>(b);
        r.emplace<simulation::Needs>(b);
        r.emplace<simulation::Mood>(b);
        r.emplace<simulation::Wallet>(b);
        return world;
    }

    std::vector<std::byte> header(u32 version, u32 chunks)
    {
        std::vector<std::byte> out(16);
        std::memcpy(out.data(), "R3PPPARK", 8);
        std::memcpy(out.data() + 8, &version, 4); // Tests run on little-endian machines
        std::memcpy(out.data() + 12, &chunks, 4);
        return out;
    }

    void chunk(std::vector<std::byte>* out, const char* tag, u32 version, std::vector<std::byte> payload)
    {
        const u64 length = payload.size();
        const usize at = out->size();
        out->resize(at + 16);
        std::memcpy(out->data() + at, tag, 4);
        std::memcpy(out->data() + at + 4, &version, 4);
        std::memcpy(out->data() + at + 8, &length, 8);
        out->insert(out->end(), payload.begin(), payload.end());
    }
} // namespace

TEST_CASE("a park read back from its file is the park that was written")
{
    const SimWorld world = two_guests();
    const auto bytes = parkfile::write_park_file(&world);
    const auto read = parkfile::read_park_file(bytes);
    REQUIRE_MESSAGE(read, read.error());
    CHECK(read->tick == 1234);
    CHECK(read->seed == random::Seed { 0xC0FF });
    const auto& r = read->registry;
    CHECK(r.view<entt::entity>().size() == 2);
    const auto a = static_cast<entt::entity>(0);
    const auto b = static_cast<entt::entity>(2);
    REQUIRE(r.valid(a));
    REQUIRE(r.valid(b));
    CHECK_FALSE(r.valid(static_cast<entt::entity>(1)));
    const auto& v = r.get<simulation::Visitor>(a);
    CHECK(v.age == simulation::AgeGroup::Teen);
    CHECK(v.female);
    CHECK(v.avatar);
    CHECK(v.name == "Ada Example");
    CHECK(v.arrived == 7);
    CHECK(r.get<simulation::Pose>(a).position == glm::vec3 { 1.5f, 2.0f, -3.25f });
    CHECK(r.get<simulation::Needs>(a).thirst.value == 0.9f);
    CHECK(r.get<simulation::Mood>(a).happiness.value == 0.8f);
    CHECK(r.get<simulation::Wallet>(a).cash.value == 2550);
    CHECK(r.get<simulation::Wallet>(a).bank.value == 9000);
    CHECK(r.get<simulation::Wallet>(a).spent.value == 700);
    CHECK(r.all_of<simulation::Visitor, simulation::Needs>(b));
    CHECK(r.all_of<simulation::Pose, simulation::Mood, simulation::Wallet>(b));
}

TEST_CASE("a ride's departure settings are kept")
{
    SimWorld world;
    const auto ride = world.registry.create();
    world.registry.emplace<simulation::Departure>(ride, simulation::Departure { .wait_for = simulation::LoadWait::Half, .min_wait = units::Seconds { 10 } });
    const auto bytes = parkfile::write_park_file(&world);
    const auto read = parkfile::read_park_file(bytes);
    REQUIRE_MESSAGE(read, read.error());
    const auto& d = read->registry.get<simulation::Departure>(ride);
    CHECK(d.wait_for == simulation::LoadWait::Half);
    CHECK(d.min_wait->value == 10);
    CHECK_FALSE(d.max_wait);
    CHECK(parkfile::write_park_file(&*read) == bytes);
}

TEST_CASE("writing a park that was read gives the same bytes")
{
    const auto sim_world = two_guests();
    const auto first = parkfile::write_park_file(&sim_world);
    const auto read = parkfile::read_park_file(first);
    REQUIRE(read);
    CHECK(parkfile::write_park_file(&*read) == first);
}

TEST_CASE("an empty park has a file too")
{
    const SimWorld empty_world;
    const auto read = parkfile::read_park_file(parkfile::write_park_file(&empty_world));
    REQUIRE(read);
    CHECK(read->registry.view<entt::entity>().empty());
}

TEST_CASE("chunks of a newer build are skipped, but other versions of known ones are refused")
{
    const auto guests_world = two_guests();
    auto bytes = parkfile::write_park_file(&guests_world);
    // Without its checksum, as a version 1 file, so a chunk can be put on the end.
    bytes.resize(bytes.size() - 8);
    bytes[8] = std::byte { 1 };
    const u32 chunks = 1 + std::to_integer<u32>(bytes[12]) + (std::to_integer<u32>(bytes[13]) << 8);
    bytes[12] = std::byte { static_cast<u8>(chunks) };
    bytes[13] = std::byte { static_cast<u8>(chunks >> 8) };
    chunk(&bytes, "ZZZZ", 9, std::vector<std::byte>(5, std::byte { 7 }));
    CHECK(parkfile::read_park_file(bytes));

    auto newer = header(1, 1);
    chunk(&newer, "WRLD", 9, std::vector<std::byte>(16, std::byte { 0 }));
    const auto refused = parkfile::read_park_file(newer);
    REQUIRE_FALSE(refused);
    CHECK(refused.error().contains("version 9"));
}

TEST_CASE("a file from a newer format is refused")
{
    const auto read = parkfile::read_park_file(header(parkfile::kParkFileVersion + 1, 0));
    REQUIRE_FALSE(read);
    CHECK(read.error().contains("newer"));
}

TEST_CASE("broken files are refused, not trusted")
{
    const auto guests_world = two_guests();
    const auto good = parkfile::write_park_file(&guests_world);

    SUBCASE("every cut is refused")
    {
        for (usize n = 0; n < good.size(); ++n)
            CHECK_FALSE(parkfile::read_park_file(std::span(good).first(n)));
    }
    SUBCASE("trailing bytes")
    {
        auto longer = good;
        longer.push_back(std::byte { 0 });
        CHECK_FALSE(parkfile::read_park_file(longer));
    }
    SUBCASE("a component of an entity that is not in the park")
    {
        auto bytes = header(1, 2);
        chunk(&bytes, "ENTS", 2, std::vector<std::byte>(8, std::byte { 0 }));
        std::vector<std::byte> wallet(8 + 4 + 4 + parkfile::detail::least_size<simulation::Wallet>(), std::byte { 0 });
        const u64 layout = parkfile::detail::layout_hash<simulation::Wallet>();
        std::memcpy(wallet.data(), &layout, 8);
        wallet[8] = std::byte { 1 };  // one record
        wallet[12] = std::byte { 5 }; // for entity 5
        chunk(&bytes, "WALT", 1, wallet);
        const auto read = parkfile::read_park_file(bytes);
        REQUIRE_FALSE(read);
        CHECK(read.error().contains("entity 5"));
    }
    SUBCASE("a count larger than the file")
    {
        auto bytes = header(1, 1);
        chunk(&bytes, "ENTS", 2, { std::byte { 0xFF }, std::byte { 0xFF }, std::byte { 0xFF }, std::byte { 0x7F }, std::byte { 0 }, std::byte { 0 }, std::byte { 0 }, std::byte { 0 } });
        CHECK_FALSE(parkfile::read_park_file(bytes));
    }
    SUBCASE("not a park file")
    {
        CHECK_FALSE(parkfile::read_park_file(std::vector<std::byte>(32, std::byte { 'x' })));
    }
}

TEST_CASE("a ride mid-breakdown and a staff member's patrol are read back as written")
{
    SimWorld world;
    auto& r = world.registry;
    const auto ride = r.create();
    simulation::Upkeep upkeep { .reliability = { 0.4f }, .broken = true, .since_inspection = units::Seconds { 90 }, .inspect_every = std::nullopt, .breakdowns = 3, .kind = simulation::Breakdown::DoorsFailToOpen, .last = simulation::Breakdown::DoorsFailToOpen };
    upkeep.downtime = { 20, 4, 0, 0, 0, 0, 0, 7 };
    upkeep.samples = 11;
    upkeep.sample_clock.value = 0.75f;
    r.emplace<simulation::Upkeep>(ride, upkeep);
    const auto handyman = r.create();
    r.emplace<simulation::staff::Patrol>(handyman, simulation::staff::Patrol { { { 3, 4 }, { -1, 200 } }, 2 });
    const auto bytes = parkfile::write_park_file(&world);
    const auto read = parkfile::read_park_file(bytes);
    REQUIRE_MESSAGE(read, read.error());
    const auto& back = read->registry.get<simulation::Upkeep>(ride);
    CHECK(back.broken);
    CHECK(back.kind == simulation::Breakdown::DoorsFailToOpen);
    CHECK(back.reliability.value == 0.4f);
    CHECK(back.downtime == upkeep.downtime);
    CHECK(back.downtime_share() == doctest::Approx(31.0 / 160));
    CHECK(back.samples == 11);
    CHECK(read->registry.get<simulation::staff::Patrol>(handyman).tiles == std::vector<glm::ivec2> { { 3, 4 }, { -1, 200 } });
    CHECK(read->registry.get<simulation::staff::Patrol>(handyman).zone == 2);
    CHECK(parkfile::write_park_file(&*read) == bytes);
}

TEST_CASE("a park read back keeps each storage's order, the destroyed entities and the park-wide values")
{
    SimWorld world;
    auto& r = world.registry;
    std::vector<entt::entity> made;
    for (i32 i = 0; i < 6; ++i)
        made.push_back(r.create());
    // Poses added out of entity order, one taken away to move the last into its place, and two entities destroyed,
    // the later one to be handed out first.
    for (const usize i : { 4, 1, 5, 0, 3 })
        r.emplace<simulation::Pose>(made[i], simulation::Pose { .position = { static_cast<f32>(i), 0.0f, 0.0f } });
    r.remove<simulation::Pose>(made[1]);
    r.destroy(made[2]);
    r.destroy(made[1]);
    r.ctx().emplace<simulation::Turnstile>().in[1] = 7;
    const simulation::PathLink path_link { .from = simulation::NodeId { 3 }, .to = simulation::NodeId { 8 }, .length = 2.5f, .toll = { 150 }, .owner = 4 };
    world.paths.link(&path_link);

    auto read = parkfile::read_park_file(parkfile::write_park_file(&world));
    REQUIRE_MESSAGE(read, read.error());
    const auto order = [](const entt::registry& reg) {
        const entt::sparse_set& poses = *reg.storage<simulation::Pose>();
        return std::vector<entt::entity>(poses.begin(), poses.end());
    };
    CHECK(order(read->registry) == order(r));
    CHECK(read->registry.ctx().get<simulation::Turnstile>().in[1] == 7);
    REQUIRE(read->paths.link_between(simulation::NodeId { 3 }, simulation::NodeId { 8 }));
    CHECK(read->paths.link_between(simulation::NodeId { 3 }, simulation::NodeId { 8 })->toll.value == 150);
    CHECK(simulation::fingerprint(&*read) == simulation::fingerprint(&world));
    // The same entities come next, recycled and then new.
    for (i32 i = 0; i < 3; ++i)
        CHECK(read->registry.create() == r.create());
}

TEST_CASE("a park saved mid-run and read back goes on as the run never saved")
{
    // A small park with something to do, as the fingerprint test has it, read back from its file a few times along
    // the way.
    const auto run = [](std::span<const u32> legs) {
        simulation::Sandbox park(random::Seed { 3 });
        park.path({ 0, 0 }, { 9, 0 }).path({ 0, 1 }, { 0, 9 }).path({ 1, 9 }, { 9, 9 }).path({ 9, 1 }, { 9, 8 });
        park.shop("Food", simulation::Product::Food, { 9, 0 }, 150);
        park.shop("Drinks", simulation::Product::Drink, { 0, 9 }, 100);
        park.flat_ride("Ride", { 9, 9 }, 200);
        park.item(simulation::PathItemKind::Bin, { 4, 0 });
        park.staff(simulation::StaffRole::Handyman, { 0, 5 });
        park.litter({ 5, 9 }, 3);
        for (i32 i = 0; i < 6; ++i)
        {
            const entt::entity leader = park.guest({ i % 10, 0 }, { .thirst = 0.6f, .hunger = 0.5f });
            park.world().registry.emplace<simulation::ParkMap>(leader);
            const auto party_members = std::vector<entt::entity> { leader, park.guest({ i % 10, 0 }), park.guest({ i % 10, 0 }) };
            park.party(&party_members);
        }
        for (usize i = 0; i < legs.size(); ++i)
        {
            if (i > 0)
            {
                CHECK(simulation::untagged_components(&park.world().registry).empty());
                const auto read = parkfile::read_park_file(parkfile::write_park_file(&park.world()), &park.world());
                REQUIRE_MESSAGE(read, read.error());
            }
            park.run(legs[i]);
        }
        return simulation::fingerprint(&park.world());
    };
    const u64 unbroken = run(std::array { 2400U });
    CHECK(run(std::array { 240U, 960U, 1200U }) == unbroken);
    CHECK(run(std::array { 1U, 2399U }) == unbroken);
}

TEST_CASE("a park file with a byte changed inside a value is refused")
{
    const auto guests_world = two_guests();
    const auto good = parkfile::write_park_file(&guests_world);
    // Every byte changed, header, layout hashes and values alike.
    for (usize n = 0; n < good.size(); ++n)
    {
        auto bytes = good;
        bytes[n] ^= std::byte { 0x10 };
        CHECK_FALSE(parkfile::read_park_file(bytes));
    }
}

TEST_CASE("a link to an entity the park destroyed is kept as none, and one to an entity it never had is refused")
{
    SimWorld world;
    auto& r = world.registry;
    const auto guest = r.create();
    const auto party = r.create();
    r.emplace<simulation::Party>(party, simulation::Party { .leader = guest, .members = { guest } });
    r.emplace<simulation::Member>(guest, party);
    const auto before = parkfile::write_park_file(&world);
    // The party gone, its member still names it, as the park may keep links to entities gone.
    r.destroy(party);
    const auto after = parkfile::write_park_file(&world);
    const auto read = parkfile::read_park_file(after);
    REQUIRE_MESSAGE(read, read.error());
    CHECK(read->registry.get<simulation::Member>(guest).party == entt::null);

    // A file written before such links were dropped on save: the entities of `after` and the member of `before`.
    struct Chunk
    {
        std::string tag { };
        u32 version = 0;
        std::vector<std::byte> body { };
    };
    const auto chunks_of = [](std::span<const std::byte> bytes) {
        std::vector<Chunk> chunks;
        REQUIRE(parkfile::detail::read_chunks(bytes, [&](std::string_view tag, u32 version, parkfile::detail::Reader& body) -> std::expected<void, std::string> {
            const auto rest = body.slice(body.left());
            chunks.push_back({ .tag = std::string(tag), .version = version, .body = { rest.begin(), rest.end() } });
            return { };
        }));
        return chunks;
    };
    const auto file_of = [](const std::vector<Chunk>* chunks) {
        parkfile::detail::Writer w;
        parkfile::detail::write_header(&w, static_cast<u32>(chunks->size()));
        for (const Chunk& c : *chunks)
        {
            const usize at = parkfile::detail::begin_chunk(&w, c.tag, c.version);
            w.bytes(c.body.data(), c.body.size());
            parkfile::detail::end_chunk(&w, at);
        }
        return parkfile::detail::finish_file(&w);
    };
    std::vector<Chunk> old = chunks_of(after);
    const auto old_member = std::ranges::find(old, std::string("MEMB"), &Chunk::tag);
    REQUIRE(old_member != old.end());
    const std::vector<Chunk> written_before = chunks_of(before);
    old_member->body = std::ranges::find(written_before, std::string("MEMB"), &Chunk::tag)->body;
    const auto old_read = parkfile::read_park_file(file_of(&old));
    REQUIRE_MESSAGE(old_read, old_read.error());
    CHECK(old_read->registry.get<simulation::Member>(guest).party == entt::null);

    // The member's party made one the park never had: layout hash, count and entity come before it.
    const u32 never = 1000;
    std::memcpy(old_member->body.data() + 8 + 4 + 4, &never, 4); // Tests run on little-endian machines
    const auto damaged = parkfile::read_park_file(file_of(&old));
    REQUIRE_FALSE(damaged);
    CHECK(damaged.error().contains("MEMB"));
}

TEST_CASE("an adopter who went home and was let go of leaves none behind in a saved park")
{
    simulation::Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    auto& r = park.world().registry;
    r.emplace<simulation::ParkGate>(r.create(), simulation::ParkGate { park.world().paths.find({ 0, 0, 0 }).value() });
    const auto guest = park.guest({ 6, 0 });
    const simulation::Animal yak_record { .species = "yak", .name = "Yak" };
    const entt::entity yak = simulation::add_animal(&park.world(), &yak_record, { 3, 0, 3 });
    r.emplace<simulation::Adoption>(yak, simulation::Adoption { .adopters = { { .guest = guest, .name = "Ann B" } } });
    REQUIRE(simulation::send_home(&park.world(), guest));
    REQUIRE(park.run_until([&] { return !r.valid(guest); }, 180));
    const auto read = parkfile::read_park_file(parkfile::write_park_file(&park.world()));
    REQUIRE_MESSAGE(read, read.error());
    const auto& adopters = read->registry.get<simulation::Adoption>(yak).adopters;
    REQUIRE(adopters.size() == 1);
    CHECK(adopters[0].guest == entt::null);
    CHECK(adopters[0].name == "Ann B"); // They pay all the same
}

TEST_CASE("a chunk with bytes left after its value is refused")
{
    parkfile::detail::Writer w;
    parkfile::detail::write_header(&w, 1);
    const usize at = parkfile::detail::begin_chunk(&w, "TEST", 1);
    w.number(parkfile::detail::layout_hash<u32>());
    w.number(u32 { 7 });
    w.number(u8 { 0 }); // Spare
    parkfile::detail::end_chunk(&w, at);
    const auto bytes = parkfile::detail::finish_file(&w);
    u32 value = 0;
    const auto read = parkfile::detail::read_chunks(bytes, [&](std::string_view tag, u32, parkfile::detail::Reader& body) { return parkfile::detail::get_chunk(tag, &body, value); });
    REQUIRE_FALSE(read);
    CHECK(read.error().contains("after its value"));
}

TEST_CASE("entities and component records with bytes left after them, or more than the bytes could hold, are refused")
{
    // One entity, and a member record for it: layout hash, count, then the entity and its party.
    const auto file = [](u32 members, bool spare_in_entities, bool spare_in_members) {
        parkfile::detail::Writer w;
        parkfile::detail::write_header(&w, 2);
        usize at = parkfile::detail::begin_chunk(&w, "ENTS", 2);
        w.number(u32 { 1 });
        w.number(u32 { 1 });
        w.number(u32 { 0 });
        if (spare_in_entities)
            w.number(u8 { 0 });
        parkfile::detail::end_chunk(&w, at);
        at = parkfile::detail::begin_chunk(&w, "MEMB", 1);
        w.number(parkfile::detail::layout_hash<simulation::Member>());
        w.number(members);
        w.number(u32 { 0 });
        w.number(entt::to_integral(entt::entity { entt::null }));
        if (spare_in_members)
            w.number(u8 { 0 });
        parkfile::detail::end_chunk(&w, at);
        return parkfile::detail::finish_file(&w);
    };
    REQUIRE(parkfile::read_park_file(file(1, false, false)));
    const auto entities = parkfile::read_park_file(file(1, true, false));
    REQUIRE_FALSE(entities);
    CHECK(entities.error().contains("ENTS"));
    const auto members = parkfile::read_park_file(file(1, false, true));
    REQUIRE_FALSE(members);
    CHECK(members.error().contains("MEMB"));
    // Two records of eight bytes in eight: refused by its count, before any is read.
    const auto counted = parkfile::read_park_file(file(2, false, false));
    REQUIRE_FALSE(counted);
    CHECK(counted.error().contains("cannot fit"));
}

TEST_CASE("a list is not believed longer than the bytes left could hold of its smallest item")
{
    struct Big
    {
        std::array<u64, 64> words { };
    };
    parkfile::detail::Writer w;
    w.number(u32 { 100 }); // A hundred items of 512 bytes, in a thousand bytes
    w.bytes(std::vector<std::byte>(1000).data(), 1000);
    const auto bytes = w.take();
    parkfile::detail::Reader r(bytes);
    std::vector<Big> items;
    parkfile::detail::get(&r, items);
    CHECK_FALSE(r.ok());
    CHECK(items.empty()); // Refused before any was made
    CHECK(parkfile::detail::least_size<Big>() == 512);
    CHECK(parkfile::detail::least_size<std::vector<Big>>() == 4);
    CHECK(parkfile::detail::least_size<std::optional<Big>>() == 1);
}

TEST_CASE("a link to an entity of the wrong kind, an enumeration past its values or a tile past the paths is refused")
{
    // A park whose values the writer takes as they are, each damaged in turn; read back in place, over its own paths.
    simulation::Sandbox park(random::Seed { 5 });
    park.path({ 0, 0 }, { 5, 0 });
    const entt::entity leader = park.guest({ 1, 0 });
    const entt::entity other = park.guest({ 2, 0 });
    const auto members = std::vector<entt::entity> { leader, other };
    const entt::entity party = park.party(&members);
    const entt::entity lone = park.guest({ 3, 0 });
    const entt::entity stall = park.shop("Food", simulation::Product::Food, { 5, 0 }, 100);
    auto& r = park.world().registry;
    const auto good = parkfile::write_park_file(&park.world());
    const auto refused = [&](std::string_view tag) {
        const auto bytes = parkfile::write_park_file(&park.world());
        const auto read = parkfile::read_park_file(bytes, &park.world());
        REQUIRE_FALSE(read);
        CHECK(read.error().contains(tag));
        REQUIRE(parkfile::read_park_file(good, &park.world()));
    };
    REQUIRE(parkfile::read_park_file(good, &park.world()));
    SUBCASE("a guest's party that is a guest")
    {
        r.get<simulation::Member>(other).party = other;
        refused("MEMB");
    }
    SUBCASE("a party's leader that is the party")
    {
        r.get<simulation::Party>(party).leader = party;
        refused("PRTY");
    }
    SUBCASE("a show move past the last")
    {
        // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange): the damage under test
        r.emplace_or_replace<simulation::Show>(leader, simulation::Show { .moves = { static_cast<simulation::ShowMove>(200) } });
        refused("SHOW");
    }
    SUBCASE("a guest walking from a tile the paths do not have")
    {
        r.get<simulation::Stride>(leader).from = simulation::NodeId { 9999 };
        refused("STRD");
    }
    SUBCASE("a guest without a wallet")
    {
        r.remove<simulation::Wallet>(other);
        refused("VSTR");
    }
    SUBCASE("a stall that is no attraction")
    {
        r.remove<simulation::Attraction>(stall);
        refused("SHOP");
    }
    SUBCASE("a walking guest without dice")
    {
        r.remove<simulation::Dice>(lone);
        refused("STRD");
    }
    SUBCASE("a walking guest without an errand")
    {
        r.remove<simulation::Errand>(lone);
        refused("STRD");
    }
    SUBCASE("a guest far off any park")
    {
        r.get<simulation::Pose>(other).position.x = 1e23f;
        refused("POSE");
    }
    SUBCASE("a guest far along their path, or along it by no number")
    {
        r.get<simulation::Stride>(other).progress.value = 1e30f;
        refused("STRD");
        r.get<simulation::Stride>(other).progress.value = std::numeric_limits<f32>::quiet_NaN();
        refused("STRD");
    }
}
