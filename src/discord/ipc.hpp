// SPDX-License-Identifier: GPL-3.0-or-later
//
// The local connection to a running Discord client. The client listens on a Unix socket (Linux) or a named
// pipe (Windows) called discord-ipc-0 to discord-ipc-9. Both ways carry frames: a 4-byte opcode and a 4-byte
// length, both little-endian, then that many bytes of UTF-8 JSON.
//
// A program opens with a handshake frame naming its application ({"v":1,"client_id":"..."}); the client
// answers with a READY event in a normal frame. Commands then go in normal frames, each with a nonce that the
// reply repeats. A close frame ends the connection, giving a reason; a ping asks for a pong with the same body.
//
// Nothing here goes over the network: the socket or pipe is the client's own, on this machine.
#pragma once

#include "config/environment.hpp"
#include "core/types.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::discord
{

    enum class Opcode : u32
    {
        Handshake = 0,
        Frame = 1,
        Close = 2,
        Ping = 3,
        Pong = 4,
    };

    inline constexpr usize kFrameHeaderSize = 8;
    /// Far more than any reply holds; a longer frame means the stream is no longer read right.
    inline constexpr u32 kMaxFrameLength = 64 * 1024;

    struct FrameHeader
    {
        Opcode opcode = Opcode::Frame;
        u32 length = 0; ///< Bytes of JSON after the header
    };

    /// Appends one frame holding `json` to `out`.
    void append_frame(std::vector<std::byte>* out, Opcode opcode, std::string_view json);

    /// The header at the start of a frame. An error for an opcode Discord does not have or a length past
    /// kMaxFrameLength.
    [[nodiscard]] std::expected<FrameHeader, std::string> read_frame_header(std::span<const std::byte, kFrameHeaderSize> bytes);

    /// Where a Discord client may be listening, in the order to try them.
    [[nodiscard]] std::vector<std::filesystem::path> ipc_paths(const config::Environment* env);

    /// This program's process id, which Discord ties the activity shown to.
    [[nodiscard]] u32 process_id();

    /// A connection to one of ipc_paths(). Reads and writes block, reads for at most a couple of seconds.
    class Pipe
    {
    public:
        Pipe() = default;
        ~Pipe();
        Pipe(const Pipe&) = delete;
        Pipe& operator=(const Pipe&) = delete;

        /// Connects to `path`, closing any connection first. False when nothing listens there.
        [[nodiscard]] bool open(const std::filesystem::path* path);
        void close();
        [[nodiscard]] bool is_open() const
        {
            return native_.has_value();
        }

        /// Sends every byte; false when the connection failed.
        [[nodiscard]] bool write(std::span<const std::byte> bytes);
        /// Fills `bytes` whole; false when the connection failed, closed or kept them back too long.
        [[nodiscard]] bool read(std::span<std::byte> bytes);

    private:
        std::optional<u64> native_; ///< The socket or the pipe's handle
    };

} // namespace rct3::discord
