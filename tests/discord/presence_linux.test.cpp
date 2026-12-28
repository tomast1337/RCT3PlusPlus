// SPDX-License-Identifier: GPL-3.0-or-later
// A Presence against a stand-in for the Discord client, listening on a Unix socket in a folder of its own.
#include "config/json_text.hpp"
#include "core/types.hpp"
#include "discord/ipc.hpp"
#include "discord/presence.hpp"

#include <array>
#include <chrono>
#include <cstring>
#include <doctest/doctest.h>
#include <filesystem>
#include <format>
#include <future>
#include <optional>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <vector>

using namespace rct3;
using namespace rct3::discord;
namespace fs = std::filesystem;

namespace
{
    struct Received
    {
        Opcode opcode = Opcode::Frame;
        std::string json { };
    };

    std::optional<Received> receive(int fd) // c-api
    {
        std::array<std::byte, kFrameHeaderSize> header_bytes { };
        if (::recv(fd, header_bytes.data(), header_bytes.size(), MSG_WAITALL) != static_cast<ssize_t>(header_bytes.size()))
            return std::nullopt;
        const auto header = read_frame_header(header_bytes);
        if (!header)
            return std::nullopt;
        std::string json(header->length, '\0');
        if (header->length > 0 && ::recv(fd, json.data(), json.size(), MSG_WAITALL) != static_cast<ssize_t>(json.size()))
            return std::nullopt;
        return Received { .opcode = header->opcode, .json = std::move(json) };
    }

    void reply(int fd, Opcode opcode, std::string_view json) // c-api
    {
        std::vector<std::byte> frame;
        append_frame(&frame, opcode, json);
        CHECK(::send(fd, frame.data(), frame.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(frame.size()));
    }
} // namespace

TEST_CASE("a presence shakes hands with the client and sends the activity")
{
    const fs::path folder = fs::temp_directory_path() / std::format("rct3pp-discord-{}", ::getpid());
    fs::remove_all(folder);
    fs::create_directories(folder);
    const fs::path socket_path = folder / "discord-ipc-0";

    const int server = ::socket(AF_UNIX, SOCK_STREAM, 0); // c-api
    REQUIRE(server >= 0);
    sockaddr_un address { };
    address.sun_family = AF_UNIX;
    REQUIRE(socket_path.native().size() < sizeof(address.sun_path));
    std::memcpy(address.sun_path, socket_path.c_str(), socket_path.native().size() + 1);
    REQUIRE(::bind(server, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0);
    REQUIRE(::listen(server, 1) == 0);

    // The stand-in: READY to the handshake, then an answer to the command, with a ping first to be answered.
    auto client = std::async(std::launch::async, [server] {
        std::vector<Received> got;
        const int fd = ::accept(server, nullptr, nullptr); // c-api
        if (fd < 0)
            return got;
        if (auto hello = receive(fd))
        {
            got.push_back(*hello);
            reply(fd, Opcode::Frame, R"({"cmd":"DISPATCH","evt":"READY","data":{"v":1}})");
            if (auto command = receive(fd))
            {
                got.push_back(*command);
                reply(fd, Opcode::Ping, "{}");
                if (auto pong = receive(fd))
                    got.push_back(*pong);
                reply(fd, Opcode::Frame, R"({"cmd":"SET_ACTIVITY","evt":null,"data":{},"nonce":"1"})");
            }
        }
        ::close(fd);
        return got;
    });

    {
        const auto env = config::Environment::from_values({ { config::EnvVar::RuntimeDir, folder.native() } });
        Presence presence(PresenceSetup { .application_id = "1234", .paths = ipc_paths(&env), .process_id = 77 });
        presence.show(Activity { .details = "Rating 500", .state = "Paused", .large_image = "logo" });
        REQUIRE(client.wait_for(std::chrono::seconds(10)) == std::future_status::ready);
    }
    const std::vector<Received> got = client.get();
    ::close(server);
    fs::remove_all(folder);

    REQUIRE(got.size() == 3);
    CHECK(got[0].opcode == Opcode::Handshake);
    const auto hello = config::Json::parse(got[0].json);
    CHECK(hello["v"] == 1);
    CHECK(hello["client_id"] == "1234");

    CHECK(got[1].opcode == Opcode::Frame);
    const auto command = config::Json::parse(got[1].json);
    CHECK(command["cmd"] == "SET_ACTIVITY");
    CHECK(command["args"]["pid"] == 77);
    CHECK(command["args"]["activity"]["details"] == "Rating 500");
    CHECK(command["args"]["activity"]["state"] == "Paused");
    CHECK(command["args"]["activity"]["assets"]["large_image"] == "logo");

    CHECK(got[2].opcode == Opcode::Pong);
    CHECK(got[2].json == "{}");
}

TEST_CASE("without a client listening, a presence gives up quietly")
{
    const auto env = config::Environment::from_values({ { config::EnvVar::RuntimeDir, "/nonexistent-rct3pp" }, { config::EnvVar::TempDir, "/nonexistent-rct3pp" } });
    std::vector<fs::path> paths = ipc_paths(&env);
    CHECK(paths.size() == 50);
    CHECK(paths.front() == fs::path("/nonexistent-rct3pp/discord-ipc-0"));
    CHECK(paths[10] == fs::path("/nonexistent-rct3pp/app/com.discordapp.Discord/discord-ipc-0"));
    std::erase_if(paths, [](const fs::path& p) { return p.native().starts_with("/tmp"); }); // A real client may listen there
    Presence presence(PresenceSetup { .application_id = "1234", .paths = paths, .process_id = 1 });
    presence.show(Activity { .details = "Nobody sees this" });
}
