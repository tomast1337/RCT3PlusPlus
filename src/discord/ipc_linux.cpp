// SPDX-License-Identifier: GPL-3.0-or-later
// The Discord client's Unix socket: in the runtime folder, or in the folders the Flatpak and Snap packages
// give it there, else in the temporary folder.
#include "discord/ipc.hpp"

#include <cerrno>
#include <cstring>
#include <format>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace rct3::discord
{

    namespace fs = std::filesystem;

    namespace
    {

        constexpr timeval kWaitAtMost { .tv_sec = 2, .tv_usec = 0 }; ///< For a read or a write

        int fd_of(std::optional<u64> native) // c-api
        {
            return static_cast<int>(*native); // c-api
        }

    } // namespace

    std::vector<fs::path> ipc_paths(const config::Environment* env)
    {
        std::vector<fs::path> folders;
        if (const auto runtime = env->path(config::EnvVar::RuntimeDir))
        {
            folders.push_back(*runtime);
            folders.push_back(*runtime / "app" / "com.discordapp.Discord");
            folders.push_back(*runtime / "snap.discord");
        }
        if (const auto temp = env->path(config::EnvVar::TempDir))
            folders.push_back(*temp);
        folders.emplace_back("/tmp");
        std::vector<fs::path> paths;
        for (const fs::path& folder : folders)
        {
            for (u32 n = 0; n < 10; ++n)
                paths.push_back(folder / std::format("discord-ipc-{}", n));
        }
        return paths;
    }

    u32 process_id()
    {
        return static_cast<u32>(::getpid());
    }

    Pipe::~Pipe()
    {
        close();
    }

    bool Pipe::open(const fs::path* path)
    {
        close();
        sockaddr_un address { };
        address.sun_family = AF_UNIX;
        const std::string& name = path->native();
        if (name.size() >= sizeof(address.sun_path))
            return false;
        std::memcpy(address.sun_path, name.c_str(), name.size() + 1);
        const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0); // c-api
        if (fd < 0)
            return false;
        ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &kWaitAtMost, sizeof(kWaitAtMost));
        ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &kWaitAtMost, sizeof(kWaitAtMost));
        if (::connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0)
        {
            ::close(fd);
            return false;
        }
        native_ = static_cast<u64>(fd);
        return true;
    }

    void Pipe::close()
    {
        if (native_)
            ::close(fd_of(native_));
        native_.reset();
    }

    bool Pipe::write(std::span<const std::byte> bytes)
    {
        while (native_ && !bytes.empty())
        {
            // No SIGPIPE when the client has gone: the error says so instead.
            const ssize_t sent = ::send(fd_of(native_), bytes.data(), bytes.size(), MSG_NOSIGNAL);
            if (sent < 0 && errno == EINTR)
                continue;
            if (sent <= 0)
                return false;
            bytes = bytes.subspan(static_cast<usize>(sent));
        }
        return native_.has_value();
    }

    bool Pipe::read(std::span<std::byte> bytes)
    {
        while (native_ && !bytes.empty())
        {
            const ssize_t got = ::recv(fd_of(native_), bytes.data(), bytes.size(), 0);
            if (got < 0 && errno == EINTR)
                continue;
            if (got <= 0)
                return false;
            bytes = bytes.subspan(static_cast<usize>(got));
        }
        return native_.has_value();
    }

} // namespace rct3::discord
