// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/person/group_editing.hpp"

#include "core/types.hpp"
#include "random/generator.hpp"

#include <doctest/doctest.h>
#include <string>
#include <vector>

using namespace rct3::park::person;

namespace
{

    GroupWardrobe teen_girls()
    {
        GroupWardrobe w;
        for (const char* file : { "XX03_Head_Stub.common.ovl", "XX01_Head_Stub.common.ovl", "XX02_Body_Stub.common.ovl", "XX02_Legs_Stub.common.ovl", "XX01_SwimSuitBody1_Stub.common.ovl", "XX01_SwimSuitLegs2_Stub.common.ovl", "XX01_SwimSuitLegs1_Stub.unique.ovl", "XX01_Head_Main.common.ovl", "XX01_Bikini.common.ovl" })
            add_wardrobe_file(&w, PersonKind::TeenFemale, file);
        return w;
    }

} // namespace

TEST_CASE("a wardrobe sorts each section's sets in upper case and leaves other files out")
{
    const GroupWardrobe w = teen_girls();
    const auto& sets = w.parts[static_cast<usize>(PersonKind::TeenFemale)];
    CHECK(sets[0] == std::vector<std::string> { "XX01_HEAD", "XX03_HEAD" });
    CHECK(sets[1] == std::vector<std::string> { "XX02_BODY" });
    CHECK(sets[2] == std::vector<std::string> { "XX02_LEGS" });
    CHECK(sets[3] == std::vector<std::string> { "XX01_SWIMSUITBODY1" });
    CHECK(sets[4] == std::vector<std::string> { "XX01_SWIMSUITLEGS1", "XX01_SWIMSUITLEGS2" });
    CHECK(w.parts[0][0].empty());
}

TEST_CASE("a new member wears the first set of each section of their kind")
{
    const GroupWardrobe w = teen_girls();
    const GroupMember m = make_member("Sam", PersonKind::TeenFemale, &w);
    CHECK(m.type == "Teenage");
    CHECK(m.sex == "Female");
    CHECK(member_kind(&m) == PersonKind::TeenFemale);
    CHECK(member_part(&m, GroupSection::Head) == "XX01_HEAD");
    CHECK(member_part(&m, GroupSection::SwimSuitLegs) == "XX01_SWIMSUITLEGS1");
    CHECK(m.paints.size() == kGroupColourCount);
}

TEST_CASE("parts step round their kind's choices both ways")
{
    const GroupWardrobe w = teen_girls();
    GroupMember m = make_member("Sam", PersonKind::TeenFemale, &w);
    step_member_part(&m, GroupSection::Head, 1, &w);
    CHECK(member_part(&m, GroupSection::Head) == "XX03_HEAD");
    step_member_part(&m, GroupSection::Head, 1, &w);
    CHECK(member_part(&m, GroupSection::Head) == "XX01_HEAD");
    step_member_part(&m, GroupSection::Head, -1, &w);
    CHECK(member_part(&m, GroupSection::Head) == "XX03_HEAD");
}

TEST_CASE("colours step round the sixteen cells")
{
    GroupMember m;
    step_member_colour(&m, GroupColour::Skin, -1);
    CHECK(member_colour(&m, GroupColour::Skin) == 15);
    step_member_colour(&m, GroupColour::Skin, 1);
    CHECK(member_colour(&m, GroupColour::Skin) == 0);
    CHECK(member_colour(&m, GroupColour::LowerSwimSuit) == 0);
}

TEST_CASE("a random member keeps their kind and wears only what it offers")
{
    const GroupWardrobe w = teen_girls();
    GroupMember m = make_member("Sam", PersonKind::TeenFemale, &w);
    rct3::random::RandomState random = rct3::random::seeded({ .value = 7 });
    for (i32 i = 0; i < 20; ++i)
    {
        randomize_member(&m, &w, &random);
        CHECK(member_kind(&m) == PersonKind::TeenFemale);
        CHECK((member_part(&m, GroupSection::Head) == "XX01_HEAD" || member_part(&m, GroupSection::Head) == "XX03_HEAD"));
        CHECK(member_colour(&m, GroupColour::UpperClothing) < kColourChoices);
    }
}

TEST_CASE("the leader stays with their member as others are taken out")
{
    GuestGroupFile g;
    for (const char* name : { "A", "B", "C" })
        add_group_member(&g, { .name = name });
    g.leader = 2;
    remove_group_member(&g, 0);
    CHECK(g.leader == 1);
    CHECK(g.members[1].name == "C");
    remove_group_member(&g, 1);
    CHECK(g.leader == 0);
    CHECK(g.members.size() == 1);
}

TEST_CASE("a group's file name leaves out what file names cannot hold")
{
    CHECK(group_file_name("New Family") == "New Family.txt");
    CHECK(group_file_name("A/B:C?") == "A_B_C_.txt");
    CHECK(group_file_name("") == "_.txt");
}
