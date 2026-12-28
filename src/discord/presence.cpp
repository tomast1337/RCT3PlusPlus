// SPDX-License-Identifier: GPL-3.0-or-later
#include "discord/presence.hpp"

#include "config/json_text.hpp"
#include "discord/ipc.hpp"
#include "logging/log.hpp"
#include "strings/unicode.hpp"
#include "ui/save_text.hpp"
#include "ui/string_format.hpp"

#include <array>
#include <chrono>
#include <utility>

namespace rct3::discord
{

    namespace
    {

        using Clock = std::chrono::steady_clock;

        constexpr usize kMostTextBytes = 128;                      ///< Discord refuses longer text in an activity
        constexpr std::chrono::seconds kSendEvery { 4 };           ///< Discord takes five updates in twenty seconds
        constexpr std::chrono::seconds kLookForClientEvery { 30 }; ///< While no client listens, or after it went
        constexpr usize kMostFramesBeforeReply = 8;                ///< Pings let through while waiting for a reply
        constexpr std::chrono::hours kIdleWake { 1 };              ///< With nothing to do; a far bound rather than none, which some clocks overflow on

        constexpr std::string_view kLogo = "logo"; ///< Art asset keys of the Discord application
        constexpr std::array<std::string_view, 4> kModeImages = { "", "sandbox", "scenario", "park" };
        constexpr std::array<std::string_view, 4> kModeText = { "Rct3pp_Discord_MainMenu", "Rct3pp_Discord_Sandbox", "Rct3pp_Discord_Scenario", "Rct3pp_Discord_Park" };
        constexpr std::array<std::string_view, 5> kDoingText = { "", "Rct3pp_Discord_Paused", "Rct3pp_Discord_BuildingTrack", "Rct3pp_Discord_Riding", "Rct3pp_Discord_Recording" };

        // At most kMostTextBytes, cut where a character starts.
        std::string clipped(std::string_view text)
        {
            if (text.size() <= kMostTextBytes)
                return std::string(text);
            usize end = kMostTextBytes;
            while (end > 0 && (static_cast<u8>(text[end]) & 0xc0) == 0x80)
                --end;
            return std::string(text.substr(0, end));
        }

        void put_text(config::Json* object, std::string_view key, std::string_view text)
        {
            if (!text.empty())
                (*object)[key] = clipped(text);
        }

        std::string utf8(std::u16string_view text)
        {
            return strings::to_utf8(text);
        }

        // One whole frame from `pipe` into `json`; the pings on the way answered.
        std::optional<Opcode> read_reply(Pipe* pipe, std::string* json)
        {
            for (usize n = 0; n < kMostFramesBeforeReply; ++n)
            {
                std::array<std::byte, kFrameHeaderSize> header_bytes { };
                if (!pipe->read(header_bytes))
                    return std::nullopt;
                const auto header = read_frame_header(header_bytes);
                if (!header)
                    return std::nullopt;
                json->resize(header->length);
                if (!pipe->read(std::as_writable_bytes(std::span(*json))))
                    return std::nullopt;
                if (header->opcode != Opcode::Ping)
                    return header->opcode;
                std::vector<std::byte> pong;
                append_frame(&pong, Opcode::Pong, *json);
                if (!pipe->write(pong))
                    return std::nullopt;
            }
            return std::nullopt;
        }

        // Sends `json` as `opcode` and waits for the client's answer in a normal frame.
        bool exchange(Pipe* pipe, Opcode opcode, std::string_view json, std::vector<std::byte>* frame, std::string* reply)
        {
            frame->clear();
            append_frame(frame, opcode, json);
            return pipe->write(*frame) && read_reply(pipe, reply) == Opcode::Frame;
        }

    } // namespace

    std::string_view application_id(const config::Environment* env)
    {
        return env->get(config::EnvVar::DiscordAppId).value_or(kApplicationId);
    }

    std::string handshake_json(std::string_view application_id)
    {
        return config::Json { { "v", 1 }, { "client_id", application_id } }.dump();
    }

    std::string set_activity_json(std::optional<const Activity&> activity, u32 pid, u64 nonce)
    {
        config::Json args { { "pid", pid } };
        if (activity)
        {
            config::Json shown = config::Json::object();
            put_text(&shown, "details", activity->details);
            put_text(&shown, "state", activity->state);
            if (activity->started)
                shown["timestamps"] = { { "start", *activity->started } };
            config::Json assets = config::Json::object();
            put_text(&assets, "large_image", activity->large_image);
            put_text(&assets, "large_text", activity->large_text);
            put_text(&assets, "small_image", activity->small_image);
            put_text(&assets, "small_text", activity->small_text);
            if (!assets.empty())
                shown["assets"] = std::move(assets);
            args["activity"] = std::move(shown);
        }
        const config::Json command { { "cmd", "SET_ACTIVITY" }, { "args", std::move(args) }, { "nonce", std::to_string(nonce) } };
        // A park name that is not UTF-8 is shown with its bad bytes replaced, not dropped with the rest.
        return command.dump(-1, ' ', false, config::Json::error_handler_t::replace);
    }

    Activity describe(const Situation* situation, const ui::StringTable* strings)
    {
        const auto text = [&](std::string_view key) { return std::u16string(strings->get(key)); };
        const std::u16string mode = text(kModeText[static_cast<usize>(situation->mode)]);
        if (situation->mode == PlayMode::MainMenu)
            return Activity { .details = utf8(mode), .large_image = std::string(kLogo) };

        // 1. The park's figures.
        const std::array<ui::FormatArg, 4> figures { {
            { u"rating", situation->rating ? strings::to_utf16(std::to_string(*situation->rating)) : std::u16string { } },
            { u"guests", ui::guests_text(strings, situation->guests) },
            { u"month", ui::month_name(strings, situation->month) },
            { u"year", strings::to_utf16(std::to_string(situation->year)) },
        } };
        const std::u16string details = ui::format_string(strings->get(situation->rating ? "Rct3pp_Discord_Details" : "Rct3pp_Discord_DetailsUnrated"), figures);

        // 2. How it is played, with the park's name unless hidden.
        const std::array<ui::FormatArg, 2> named { { { u"mode", mode }, { u"park", situation->park_name } } };
        const std::u16string playing = situation->park_name.empty() ? mode : ui::format_string(strings->get("Rct3pp_Discord_InPark"), named);

        // 3. What the player is busy with, else how the park is played.
        const std::u16string state = situation->doing == Doing::Playing ? playing : text(kDoingText[static_cast<usize>(situation->doing)]);
        return Activity {
            .details = utf8(details),
            .state = utf8(state),
            .started = situation->park_opened,
            .large_image = std::string(kLogo),
            .large_text = utf8(playing),
            .small_image = std::string(kModeImages[static_cast<usize>(situation->mode)]),
            .small_text = utf8(mode),
        };
    }

    Presence::Presence(PresenceSetup setup)
        : setup_(std::move(setup))
        , thread_([this](std::stop_token stop) { run(std::move(stop)); })
    {
    }

    Presence::~Presence()
    {
        thread_.request_stop();
        wake_.notify_all();
    }

    void Presence::show(std::optional<Activity> activity)
    {
        {
            const std::scoped_lock lock(mutex_);
            if (activity == wanted_)
                return;
            wanted_ = std::move(activity);
            ++wanted_change_;
        }
        wake_.notify_all();
    }

    void Presence::run(std::stop_token stop)
    {
        Pipe pipe;
        u64 sent_change = 0;
        u64 nonce = 0;
        std::vector<std::byte> frame;
        std::string reply;
        Clock::time_point look_at { };
        Clock::time_point send_at { };
        bool told = false;
        std::unique_lock lock(mutex_);
        while (!stop.stop_requested())
        {
            const Clock::time_point now = Clock::now();
            const u64 seen_change = wanted_change_;
            // 1. Nothing to show while no client listens: closing the connection already cleared it.
            if (sent_change != seen_change && !wanted_ && !pipe.is_open())
                sent_change = seen_change;

            // 2. Connect, once there is something to show.
            if (sent_change != seen_change && !pipe.is_open() && now >= look_at)
            {
                lock.unlock();
                bool ready = false;
                for (const std::filesystem::path& path : setup_.paths)
                {
                    if (!pipe.open(&path))
                        continue;
                    ready = exchange(&pipe, Opcode::Handshake, handshake_json(setup_.application_id), &frame, &reply);
                    if (ready)
                        break;
                    pipe.close();
                }
                lock.lock();
                if (!ready)
                    look_at = now + kLookForClientEvery;
                else if (!std::exchange(told, true))
                    logging::logger("discord").info("showing the activity on Discord");
            }

            // 3. Send the latest activity.
            if (sent_change != wanted_change_ && pipe.is_open() && now >= send_at)
            {
                const u64 sending = wanted_change_;
                const std::string json = set_activity_json(wanted_ ? std::optional<const Activity&>(*wanted_) : std::nullopt, setup_.process_id, ++nonce);
                lock.unlock();
                const bool sent = exchange(&pipe, Opcode::Frame, json, &frame, &reply);
                lock.lock();
                send_at = now + kSendEvery;
                if (sent)
                    sent_change = sending;
                else
                {
                    pipe.close();
                    look_at = now + kLookForClientEvery;
                }
            }

            // 4. Sleep until something changes, or the wait for the next try or send is over.
            const bool waiting = sent_change != wanted_change_;
            const Clock::time_point until = !waiting ? now + kIdleWake : pipe.is_open() ? send_at : look_at;
            const u64 looked_at = wanted_change_;
            wake_.wait_until(lock, stop, until, [&] { return wanted_change_ != looked_at; });
        }
    }

} // namespace rct3::discord
