// SPDX-License-Identifier: GPL-3.0-or-later
#include "discord/ipc.hpp"

#include <format>

namespace rct3::discord
{

    namespace
    {

        void append_u32(std::vector<std::byte>* out, u32 value)
        {
            for (u32 shift = 0; shift < 32; shift += 8)
                out->push_back(static_cast<std::byte>((value >> shift) & 0xff));
        }

        u32 read_u32(std::span<const std::byte> bytes)
        {
            u32 value = 0;
            for (usize i = 0; i < 4; ++i)
                value |= static_cast<u32>(bytes[i]) << (8 * i);
            return value;
        }

    } // namespace

    void append_frame(std::vector<std::byte>* out, Opcode opcode, std::string_view json)
    {
        append_u32(out, static_cast<u32>(opcode));
        append_u32(out, static_cast<u32>(json.size()));
        for (const char c : json)
            out->push_back(static_cast<std::byte>(c));
    }

    std::expected<FrameHeader, std::string> read_frame_header(std::span<const std::byte, kFrameHeaderSize> bytes)
    {
        const u32 opcode = read_u32(bytes.first(4));
        const u32 length = read_u32(bytes.subspan(4));
        if (opcode > static_cast<u32>(Opcode::Pong))
            return std::unexpected(std::format("unknown opcode {}", opcode));
        if (length > kMaxFrameLength)
            return std::unexpected(std::format("frame of {} bytes", length));
        return FrameHeader { .opcode = static_cast<Opcode>(opcode), .length = length };
    }

} // namespace rct3::discord
