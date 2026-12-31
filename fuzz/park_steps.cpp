// SPDX-License-Identifier: GPL-3.0-or-later
//
// libFuzzer target: a park file that reads must run. The input changes bytes of the file of a small, busy park,
// four bytes to a change (where in the file, three bytes, then the byte put there), so changed values get past the
// layout hashes to the checks on what they mean; the checksum is then put right. A world that reads, over the park's
// own paths, is stepped a few ticks, which must never crash, read out of bounds or trip a sanitizer. Run with
// `./nob fuzz park_steps`.
#include "core/hash.hpp"
#include "core/types.hpp"
#include "parkfile/park_file.hpp"
#include "simulation/components.hpp"
#include "simulation/sandbox.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) // c-api
{
    constexpr u32 kTicks = 8;
    // Made once, as libFuzzer calls this for every input: each read puts a whole park in place of the last.
    static rct3::simulation::Sandbox park = [] {
        rct3::simulation::Sandbox p(rct3::random::Seed { 3 });
        p.path({ 0, 0 }, { 9, 0 }).path({ 0, 1 }, { 0, 9 }).path({ 1, 9 }, { 9, 9 }).path({ 9, 1 }, { 9, 8 });
        p.shop("Food", rct3::simulation::Product::Food, { 9, 0 }, 150);
        p.flat_ride("Ride", { 9, 9 }, 200);
        p.item(rct3::simulation::PathItemKind::Bin, { 4, 0 });
        p.staff(rct3::simulation::StaffRole::Handyman, { 0, 5 });
        p.litter({ 5, 9 }, 3);
        for (i32 i = 0; i < 4; ++i)
        {
            const auto members = std::vector<entt::entity> { p.guest({ i, 0 }, { .thirst = 0.6f, .hunger = 0.5f }), p.guest({ i, 0 }) };
            p.party(&members);
        }
        p.run(1200); // Till guests queue, ride and buy
        return p;
    }();
    static const std::vector<std::byte> good = rct3::parkfile::write_park_file(&park.world());

    std::vector<std::byte> bytes = good;
    const usize body = bytes.size() - sizeof(u64);
    for (usize i = 0; i + 4 <= size; i += 4)
        bytes[(data[i] | usize { data[i + 1] } << 8 | usize { data[i + 2] } << 16) % body] = static_cast<std::byte>(data[i + 3]);
    // The FNV-1a sum of every byte before the last eight, kept little-endian in them.
    u64 sum = rct3::core::kFnv64Offset;
    for (usize i = 0; i < body; ++i)
        sum = (sum ^ std::to_integer<u64>(bytes[i])) * rct3::core::kFnv64Prime;
    for (usize k = 0; k < sizeof(u64); ++k)
        bytes[body + k] = static_cast<std::byte>(sum >> (8 * k));
    if (rct3::parkfile::read_park_file(bytes, &park.world()))
        park.run(kTicks);
    return 0;
}
