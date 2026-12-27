// SPDX-License-Identifier: GPL-3.0-or-later
//
// libFuzzer target: a park file that reads must run. The input's checksum is put right first, so changed bytes
// reach the values inside instead of stopping at it; a world read_park_file returns is stepped a few ticks, which
// must never crash, read out of bounds or trip a sanitizer. Run with `./nob fuzz park_steps`.
#include "core/hash.hpp"
#include "core/types.hpp"
#include "parkfile/park_file.hpp"
#include "simulation/systems.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) // c-api
{
    constexpr usize kHeader = 12; // The magic and the version
    constexpr i32 kTicks = 8;
    std::vector<std::byte> bytes(size);
    for (usize i = 0; i < size; ++i)
        bytes[i] = static_cast<std::byte>(data[i]);
    if (bytes.size() >= kHeader + sizeof(u64))
    {
        // The FNV-1a sum of every byte before the last eight, kept little-endian in them.
        u64 sum = rct3::core::kFnv64Offset;
        for (usize i = 0; i + sizeof(u64) < bytes.size(); ++i)
            sum = (sum ^ std::to_integer<u64>(bytes[i])) * rct3::core::kFnv64Prime;
        for (usize k = 0; k < sizeof(u64); ++k)
            bytes[bytes.size() - sizeof(u64) + k] = static_cast<std::byte>(sum >> (8 * k));
    }
    if (auto world = rct3::parkfile::read_park_file(bytes))
        for (i32 t = 0; t < kTicks; ++t)
            rct3::simulation::step(&*world);
    return 0;
}
