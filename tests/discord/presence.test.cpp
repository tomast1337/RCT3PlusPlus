// SPDX-License-Identifier: GPL-3.0-or-later
#include "discord/presence.hpp"

#include "config/json_text.hpp"
#include "core/types.hpp"

#include <doctest/doctest.h>
#include <string>

using namespace rct3;
using namespace rct3::discord;

namespace
{
    ui::StringTable strings()
    {
        ui::StringTable s;
        s.add("Rct3pp_Discord_MainMenu", u"At the menu");
        s.add("Rct3pp_Discord_Sandbox", u"Sandbox");
        s.add("Rct3pp_Discord_Scenario", u"Scenario");
        s.add("Rct3pp_Discord_InPark", u"{mode} in {park}");
        s.add("Rct3pp_Discord_Details", u"{rating} | {guests} | {month} {year}");
        s.add("Rct3pp_Discord_DetailsUnrated", u"{guests} | {month} {year}");
        s.add("Rct3pp_Discord_Paused", u"Stopped");
        s.add("Rct3pp_Discord_Riding", u"On a ride");
        s.add("Month2", u"Thirdmonth");
        s.add("ManyGuests", u"# people");
        return s;
    }
} // namespace

TEST_CASE("the handshake names the version and the application")
{
    const auto json = config::Json::parse(handshake_json("1234"));
    CHECK(json["v"] == 1);
    CHECK(json["client_id"] == "1234");
}

TEST_CASE("an activity command holds what is set and leaves out what is empty")
{
    const Activity activity { .details = "Busy", .started = 1700000000, .large_image = "logo", .small_text = "Small" };
    const auto json = config::Json::parse(set_activity_json(activity, 42, 7));
    CHECK(json["cmd"] == "SET_ACTIVITY");
    CHECK(json["nonce"] == "7");
    CHECK(json["args"]["pid"] == 42);
    const auto& shown = json["args"]["activity"];
    CHECK(shown["details"] == "Busy");
    CHECK_FALSE(shown.contains("state"));
    CHECK(shown["timestamps"]["start"] == 1700000000);
    CHECK(shown["assets"]["large_image"] == "logo");
    CHECK(shown["assets"]["small_text"] == "Small");
    CHECK_FALSE(shown["assets"].contains("small_image"));

    SUBCASE("without an activity the shown one is cleared")
    {
        const auto cleared = config::Json::parse(set_activity_json(std::nullopt, 42, 8));
        CHECK(cleared["args"]["pid"] == 42);
        CHECK_FALSE(cleared["args"].contains("activity"));
    }
    SUBCASE("long text is cut to 128 bytes, between characters")
    {
        std::string name(127, 'a');
        name += "\xc3\xa9\xc3\xa9"; // Two-byte characters across the limit
        const Activity long_text { .state = name };
        const auto cut = config::Json::parse(set_activity_json(long_text, 1, 1));
        CHECK(cut["args"]["activity"]["state"].get<std::string>() == std::string(127, 'a'));
    }
}

TEST_CASE("the activity tells the park's figures and what the player is doing")
{
    const ui::StringTable s = strings();
    SUBCASE("the main menu")
    {
        const Situation menu { };
        const Activity a = describe(&menu, &s);
        CHECK(a.details == "At the menu");
        CHECK(a.state.empty());
        CHECK(a.large_image == "logo");
        CHECK(a.small_image.empty());
        CHECK_FALSE(a.started);
    }
    SUBCASE("a park being played")
    {
        Situation park { .mode = PlayMode::Sandbox, .park_name = u"Testland", .rating = 642, .guests = 1204, .month = 2, .year = 3, .park_opened = 1700000000 };
        Activity a = describe(&park, &s);
        CHECK(a.details == "642 | 1204 people | Thirdmonth 3");
        CHECK(a.state == "Sandbox in Testland");
        CHECK(a.large_text == "Sandbox in Testland");
        CHECK(a.small_image == "sandbox");
        CHECK(a.small_text == "Sandbox");
        CHECK(a.started == 1700000000);

        park.doing = Doing::Paused;
        CHECK(describe(&park, &s).state == "Stopped");
        park.doing = Doing::Riding;
        CHECK(describe(&park, &s).state == "On a ride");
    }
    SUBCASE("a hidden name and no rating yet")
    {
        const Situation park { .mode = PlayMode::Scenario, .guests = 5, .month = 2, .year = 1 };
        const Activity a = describe(&park, &s);
        CHECK(a.details == "5 people | Thirdmonth 1");
        CHECK(a.state == "Scenario");
        CHECK(a.small_image == "scenario");
    }
}

TEST_CASE("the application comes from the environment, else the built-in one")
{
    const auto env = config::Environment::from_values({ { config::EnvVar::DiscordAppId, "99" } });
    CHECK(application_id(&env) == "99");
    const config::Environment none;
    CHECK(application_id(&none) == kApplicationId);
}
