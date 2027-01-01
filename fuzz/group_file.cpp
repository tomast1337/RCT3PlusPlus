// SPDX-License-Identifier: GPL-3.0-or-later
//
// libFuzzer target: read_group must return a group or an error for any bytes, never crash, hang or trip a
// sanitizer, and a group it returns must write. Run with `./nob fuzz group_file`.
#include "park/person/group_file.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) // c-api
{
    if (const auto group = rct3::park::person::read_group(std::as_bytes(std::span(data, size))))
        (void)rct3::park::person::write_group(&*group);
    return 0;
}
