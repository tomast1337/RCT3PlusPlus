// SPDX-License-Identifier: GPL-3.0-or-later
// The Discord client's named pipe.
#include "discord/ipc.hpp"

#include <algorithm>
#include <format>

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
    #define NOMINMAX
#endif
#include <windows.h>

namespace rct3::discord
{

    namespace fs = std::filesystem;

    namespace
    {

        constexpr DWORD kWaitAtMostMs = 2000; ///< For a read
        constexpr DWORD kPollMs = 10;         ///< Between looks at a pipe with nothing to read yet

        HANDLE handle_of(std::optional<u64> native)
        {
            return reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(*native)); // c-api
        }

    } // namespace

    std::vector<fs::path> ipc_paths(const config::Environment*)
    {
        std::vector<fs::path> paths;
        for (u32 n = 0; n < 10; ++n)
            paths.emplace_back(std::format("\\\\.\\pipe\\discord-ipc-{}", n));
        return paths;
    }

    u32 process_id()
    {
        return static_cast<u32>(GetCurrentProcessId());
    }

    Pipe::~Pipe()
    {
        close();
    }

    bool Pipe::open(const fs::path* path)
    {
        close();
        const HANDLE pipe = CreateFileW(path->c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (pipe == INVALID_HANDLE_VALUE)
            return false;
        native_ = static_cast<u64>(reinterpret_cast<std::uintptr_t>(pipe)); // c-api
        return true;
    }

    void Pipe::close()
    {
        if (native_)
            CloseHandle(handle_of(native_));
        native_.reset();
    }

    bool Pipe::write(std::span<const std::byte> bytes)
    {
        while (native_ && !bytes.empty())
        {
            DWORD sent = 0;
            if (!WriteFile(handle_of(native_), bytes.data(), static_cast<DWORD>(bytes.size()), &sent, nullptr) || sent == 0)
                return false;
            bytes = bytes.subspan(sent);
        }
        return native_.has_value();
    }

    bool Pipe::read(std::span<std::byte> bytes)
    {
        // A plain read on the pipe would wait for ever; it is only read once it holds something.
        DWORD waited = 0;
        while (native_ && !bytes.empty())
        {
            DWORD ready = 0;
            if (!PeekNamedPipe(handle_of(native_), nullptr, 0, nullptr, &ready, nullptr))
                return false;
            if (ready == 0)
            {
                if (waited >= kWaitAtMostMs)
                    return false;
                Sleep(kPollMs);
                waited += kPollMs;
                continue;
            }
            DWORD got = 0;
            if (!ReadFile(handle_of(native_), bytes.data(), std::min(ready, static_cast<DWORD>(bytes.size())), &got, nullptr) || got == 0)
                return false;
            bytes = bytes.subspan(got);
        }
        return native_.has_value();
    }

} // namespace rct3::discord
