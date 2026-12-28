// SPDX-License-Identifier: GPL-3.0-or-later
#include "discord/ipc.hpp"

#include "core/types.hpp"

#include <array>
#include <doctest/doctest.h>
#include <span>
#include <vector>

using namespace rct3;
using namespace rct3::discord;

namespace
{
    std::array<std::byte, kFrameHeaderSize> header_of(std::span<const std::byte> frame)
    {
        std::array<std::byte, kFrameHeaderSize> header { };
        for (usize i = 0; i < header.size(); ++i)
            header[i] = frame[i];
        return header;
    }
} // namespace

TEST_CASE("a frame is the opcode and the length, little-endian, then the JSON")
{
    std::vector<std::byte> frame;
    append_frame(&frame, Opcode::Frame, R"({"a":1})");
    REQUIRE(frame.size() == kFrameHeaderSize + 7);
    const std::array<u8, 8> header { 1, 0, 0, 0, 7, 0, 0, 0 };
    for (usize i = 0; i < header.size(); ++i)
        CHECK(static_cast<u8>(frame[i]) == header[i]);
    CHECK(static_cast<char>(frame[kFrameHeaderSize]) == '{');
    CHECK(static_cast<char>(frame.back()) == '}');

    const auto read = read_frame_header(header_of(frame));
    REQUIRE(read.has_value());
    CHECK(read->opcode == Opcode::Frame);
    CHECK(read->length == 7);

    SUBCASE("frames follow one another")
    {
        append_frame(&frame, Opcode::Close, "");
        const auto second = read_frame_header(header_of(std::span(frame).subspan(kFrameHeaderSize + 7)));
        REQUIRE(second.has_value());
        CHECK(second->opcode == Opcode::Close);
        CHECK(second->length == 0);
    }
}

TEST_CASE("a header with an unknown opcode or too long a frame is refused")
{
    CHECK_FALSE(read_frame_header(std::array<std::byte, 8> { std::byte { 5 } }).has_value());
    std::vector<std::byte> frame;
    append_frame(&frame, Opcode::Ping, "");
    frame[6] = std::byte { 0x02 }; // 128 KiB
    CHECK_FALSE(read_frame_header(header_of(frame)).has_value());
    frame[6] = std::byte { 0x00 };
    frame[5] = std::byte { 0xff };
    CHECK(read_frame_header(header_of(frame)).has_value());
}
