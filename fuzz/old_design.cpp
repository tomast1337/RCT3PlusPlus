// SPDX-License-Identifier: GPL-3.0-or-later
//
// libFuzzer target: read_old_design must return a design or an error for any input, never crash, read out of
// bounds or trip a sanitizer. Run with `./nob fuzz old_design`.
#include "save/old_design.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) // c-api
{
    const auto design = rct3::save::read_old_design(std::as_bytes(std::span(data, size)));
    // A design read has a track of more than one piece.
    if (design && design->pieces.size() < 2)
        __builtin_trap();
    return 0;
}
