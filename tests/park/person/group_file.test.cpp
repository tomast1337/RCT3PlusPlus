// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/person/group_file.hpp"

#include "core/types.hpp"

#include <cstddef>
#include <doctest/doctest.h>
#include <string>
#include <string_view>
#include <vector>

using namespace rct3::park::person;

namespace
{

    std::vector<std::byte> bytes(std::string_view s)
    {
        std::vector<std::byte> out;
        for (const char c : s)
            out.push_back(static_cast<std::byte>(c));
        return out;
    }

    GuestGroupFile pair()
    {
        return {
            .version = 2,
            .members = {
                { .name = "Ana", .type = "Adult", .sex = "Female", .parts = { { .part = "Head", .symbol = "XX01_HEAD" }, { .part = "Legs", .symbol = "XX02_LEGS", .number = 1 } }, .paints = { { .what = "Skin", .index = 3 } }, .ride_intensity = 4 },
                { .name = "Bo", .type = "Child", .sex = "Male", .paints = { { .what = "UpperClothing", .index = 7 } } },
            },
            .leader = 1,
        };
    }

} // namespace

TEST_CASE("a group file is written spaced line by line, with CR LF line ends")
{
    GuestGroupFile one { .version = 3, .members = { { .name = "Ana", .type = "Adult", .sex = "Female", .parts = { { .part = "Head", .symbol = "XX01_HEAD" } }, .paints = { { .what = "Skin", .index = 5 } } } } };
    const std::string expected = "Version  3 \r\n\r\n"
                                 "Member  \"Ana\" \r\n\r\n{\r\n"
                                 "    Type Adult\r\n"
                                 "    SubType Female\r\n"
                                 "    Part Head  \"XX01_HEAD\"   0 \r\n"
                                 "    Palette Skin  5 \r\n"
                                 "    RideIntensity  0 \r\n"
                                 "    \r\n}\r\n\r\n"
                                 "Leader  0 \r\n";
    CHECK(write_group(&one) == bytes(expected));
}

TEST_CASE("a group file read and written again comes back byte for byte")
{
    const GuestGroupFile group = pair();
    const auto written = write_group(&group);
    const auto read = read_group(written);
    REQUIRE(read);
    CHECK(read->version == 2);
    CHECK(!read->name);
    REQUIRE(read->members.size() == 2);
    CHECK(read->members[0].name == "Ana");
    CHECK(read->members[0].parts[1].symbol == "XX02_LEGS");
    CHECK(read->members[0].parts[1].number == 1);
    CHECK(read->members[0].ride_intensity == 4);
    CHECK(read->members[1].paints[0].what == "UpperClothing");
    CHECK(read->leader == 1);
    CHECK(write_group(&*read) == written);
}

TEST_CASE("a group file's words may be spaced any way and in any case")
{
    const auto read = read_group(bytes("version 1\nname \"The Two\"\nmember \"A B\" {\ntype Teen subtype Male part Body \"S\" 0 }\nleader 0"));
    REQUIRE(read);
    CHECK(read->name == "The Two");
    CHECK(read->members[0].name == "A B");
    CHECK(read->members[0].type == "Teen");
    CHECK(read->members[0].parts[0].part == "Body");
}

TEST_CASE("a group with a name beyond ASCII is written as UTF-16 and read back")
{
    GuestGroupFile group = pair();
    group.name = "Família";
    const auto written = write_group(&group);
    REQUIRE(written.size() > 4);
    CHECK(written[0] == std::byte { 0xFF });
    CHECK(written[1] == std::byte { 0xFE });
    CHECK(written[2] == std::byte { 'V' });
    CHECK(written[3] == std::byte { 0 });
    const auto read = read_group(written);
    REQUIRE(read);
    CHECK(read->name == "Família");
    CHECK(write_group(&*read) == written);
}

TEST_CASE("a group file without members or with a leader past them is refused")
{
    CHECK(read_group(bytes("Version 1 Leader 0")).error() == GroupFileError::NoMembers);
    CHECK(read_group(bytes("Member \"A\" { Type Adult } Leader 1")).error() == GroupFileError::NoMembers);
    CHECK(read_group(bytes("Member \"A\" { Type Adult } ")).error() == GroupFileError::NoMembers);
}

TEST_CASE("a group file cut short or with a stray word is refused")
{
    CHECK(read_group(bytes("Member \"A\" { Type Adult")).error() == GroupFileError::Syntax);
    CHECK(read_group(bytes("Member \"A\" { Hat 3 } Leader 0")).error() == GroupFileError::Syntax);
    CHECK(read_group(bytes("Version x")).error() == GroupFileError::Syntax);
}
