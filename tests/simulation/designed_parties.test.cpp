// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "park/person/group_file.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/parties.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/tuning.hpp"

#include <chrono>
#include <doctest/doctest.h>
#include <string>
#include <vector>

using namespace rct3::simulation;
using rct3::park::person::GroupMember;
using rct3::park::person::GuestGroupFile;

namespace
{

    GroupMember member(std::string name, std::string type, std::string sex, i32 intensity)
    {
        return { .name = std::move(name), .type = std::move(type), .sex = std::move(sex), .ride_intensity = intensity };
    }

    /// Parties admitted until one of the player's comes; its members, or none after `tries`.
    std::vector<entt::entity> until_designed(Sandbox* park, rct3::random::RandomState* dice, usize tries)
    {
        for (usize i = 0; i < tries; ++i)
            if (auto party = admit_party(&park->world(), dice, NodeId { 0 }); park->world().registry.all_of<Designed>(party.front()))
                return party;
        return { };
    }

} // namespace

TEST_CASE("a group the player made comes as one party, led by its leader, with their names, kinds and tastes")
{
    Sandbox park;
    park.path({ 0, 0 }, { 2, 0 });
    auto& r = park.world().registry;
    r.ctx().emplace<DesignedParties>(DesignedParties { .groups = { GuestGroupFile { .members = { member("Kit", "Child", "Female", 0), member("Lou", "Adult", "Male", 3), member("Max", "Teenage", "Male", 1) }, .leader = 1 } } });
    rct3::random::RandomState dice = rct3::random::seeded({ 3 });
    const auto party = until_designed(&park, &dice, 100);
    REQUIRE(party.size() == 3);
    CHECK(r.get<Visitor>(party[0]).name == "Lou");
    CHECK(r.get<Visitor>(party[0]).age == AgeGroup::Adult);
    CHECK(r.get<Visitor>(party[1]).name == "Kit");
    CHECK(r.get<Visitor>(party[1]).age == AgeGroup::Child);
    CHECK(r.get<Visitor>(party[1]).female);
    CHECK(r.get<Visitor>(party[2]).age == AgeGroup::Teen);
    for (const entt::entity g : party)
        CHECK(r.get<Visitor>(g).avatar);
    CHECK(r.get<Designed>(party[0]).member == 1);
    CHECK(r.get<Taste>(party[0]).least.value == kTuning.parties.designed[3].least.value);
    CHECK(r.get<Taste>(party[1]).most.value == kTuning.parties.designed[0].most.value);
    CHECK(r.get<Party>(r.get<Member>(party[0]).party).leader == party[0]);
}

TEST_CASE("a group the player made does not come again while any of it is in the park")
{
    Sandbox park;
    park.path({ 0, 0 }, { 2, 0 });
    auto& r = park.world().registry;
    r.ctx().emplace<DesignedParties>(DesignedParties { .groups = { GuestGroupFile { .members = { member("Kit", "Adult", "Female", 0) } } } });
    rct3::random::RandomState dice = rct3::random::seeded({ 5 });
    const auto first = until_designed(&park, &dice, 100);
    REQUIRE(first.size() == 1);
    CHECK(until_designed(&park, &dice, 200).empty());
    r.emplace<Left>(first.front());
    CHECK(until_designed(&park, &dice, 100).size() == 1);
}

TEST_CASE("a group of thousands comes as a party of the leader and the first others, at once")
{
    Sandbox park;
    park.path({ 0, 0 }, { 2, 0 });
    auto& r = park.world().registry;
    GuestGroupFile huge { .leader = 4000 };
    for (usize i = 0; i < 19'000; ++i)
        huge.members.push_back(member("M" + std::to_string(i), "Adult", "Male", 1));
    r.ctx().emplace<DesignedParties>(DesignedParties { .groups = { std::move(huge) } });
    rct3::random::RandomState dice = rct3::random::seeded({ 9 });
    const auto started = std::chrono::steady_clock::now();
    const auto party = until_designed(&park, &dice, 100);
    const auto took = std::chrono::steady_clock::now() - started;
    REQUIRE(party.size() == kTuning.parties.most_designed);
    CHECK(r.get<Visitor>(party[0]).name == "M4000");
    CHECK(r.get<Visitor>(party[1]).name == "M0");
    CHECK(took < std::chrono::milliseconds(200));
}
