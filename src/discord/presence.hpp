// SPDX-License-Identifier: GPL-3.0-or-later
//
// Discord Rich Presence: what the player is doing, shown on their Discord profile while the program runs. The
// activity has two lines of text (details and state), a start time Discord counts the elapsed time from, and
// two pictures with hover text: the program's logo, and a small one for how the park is played. The pictures
// are named by keys of the Discord application's art assets.
//
// A Presence talks to the client on a thread of its own (ipc.hpp), so a frame never waits for Discord. It
// connects only once there is something to show, tries again now and then while no client listens, and sends
// an activity only when it changed, at most every few seconds. Without a client it does nothing and says
// nothing.
#pragma once

#include "config/environment.hpp"
#include "core/types.hpp"
#include "ui/string_table.hpp"

#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace rct3::discord
{

    /// The project's Discord application ("RCT3++"); RCT3PP_DISCORD_APP_ID shows the activity as another, for testing.
    inline constexpr std::string_view kApplicationId = "1587162779293454340";

    /// The application to show the activity as: the environment's, else kApplicationId. Empty for none.
    [[nodiscard]] std::string_view application_id(const config::Environment* env);

    struct Activity
    {
        std::string details { };
        std::string state { };
        std::optional<i64> started { }; ///< Unix seconds, for Discord's "elapsed" count
        std::string large_image { };    ///< Art asset key
        std::string large_text { };
        std::string small_image { }; ///< Art asset key
        std::string small_text { };

        friend bool operator==(const Activity&, const Activity&) = default;
    };

    /// The handshake's JSON.
    [[nodiscard]] std::string handshake_json(std::string_view application_id);

    /// A SET_ACTIVITY command for process `pid`. Without an activity it clears the one shown. Empty fields are
    /// left out, and text is cut to the 128 bytes Discord takes.
    [[nodiscard]] std::string set_activity_json(std::optional<const Activity&> activity, u32 pid, u64 nonce);

    enum class PlayMode : u8
    {
        MainMenu,
        Sandbox,
        Scenario, ///< In a career
        Park,     ///< A saved park played on
    };

    /// What the player is busy with in the park, most telling first when several are true.
    enum class Doing : u8
    {
        Playing,
        Paused,
        BuildingTrack,
        Riding, ///< The view rides along with a car, a person or an animal
        Recording,
    };

    /// What the activity is made from.
    struct Situation
    {
        PlayMode mode = PlayMode::MainMenu;
        std::u16string park_name { };  ///< Empty when the player hides it
        std::optional<i32> rating { }; ///< 0 to 1000; none before the park has one
        i32 guests = 0;
        i32 month = 0; ///< Of the calendar, 0 for its first
        i64 year = 1;  ///< From 1
        Doing doing = Doing::Playing;
        std::optional<i64> park_opened { }; ///< Unix seconds the park was opened at
    };

    /// The activity for `situation`, in the language of `strings`.
    [[nodiscard]] Activity describe(const Situation* situation, const ui::StringTable* strings);

    struct PresenceSetup
    {
        std::string application_id { };
        std::vector<std::filesystem::path> paths { }; ///< Where to look for the client (ipc_paths)
        u32 process_id = 0;
    };

    class Presence
    {
    public:
        explicit Presence(PresenceSetup setup);
        /// Waits at most a couple of seconds for a read under way; closing the connection clears the activity.
        ~Presence();
        Presence(const Presence&) = delete;
        Presence& operator=(const Presence&) = delete;

        /// Shows `activity` from now on, or none. Returns at once; the same activity again changes nothing.
        void show(std::optional<Activity> activity);

    private:
        void run(std::stop_token stop);

        PresenceSetup setup_;
        std::mutex mutex_;
        std::condition_variable_any wake_;
        std::optional<Activity> wanted_; ///< Guarded by mutex_
        u64 wanted_change_ = 0;          ///< Guarded by mutex_; counts the changes to wanted_
        std::jthread thread_;            ///< Last, so it starts once the rest is ready
    };

} // namespace rct3::discord
