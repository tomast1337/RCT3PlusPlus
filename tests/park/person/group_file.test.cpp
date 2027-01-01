// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/person/group_file.hpp"

#include "core/types.hpp"

#include <chrono>
#include <cstddef>
#include <doctest/doctest.h>
#include <filesystem>
#include <format>
#include <fstream>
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

TEST_CASE("a group file over the size cap is refused")
{
    std::string big = "Member \"A\" { Type Adult } Leader 0 ";
    big.resize(kMostGroupFileBytes + 1, ' ');
    CHECK(read_group(bytes(big)).error() == GroupFileError::TooBig);
}

TEST_CASE("a group file with too many members keeps the first ones, led by the first when its leader is left out")
{
    std::string text;
    for (usize i = 0; i < kMostGroupMembers + 10; ++i)
        text += "Member \"M" + std::to_string(i) + "\" { Type Adult SubType Male } ";
    text += "Leader " + std::to_string(kMostGroupMembers + 5);
    const auto read = read_group(bytes(text));
    REQUIRE(read);
    CHECK(read->members.size() == kMostGroupMembers);
    CHECK(read->dropped == 10);
    CHECK(read->leader == 0);
}

TEST_CASE("a group file's long names are cut, never in the middle of a character")
{
    std::string name(kMostNameBytes - 1, 'a');
    name += "\xC3\xA9\xC3\xA9"; // Two two-byte characters straddling the cap
    const std::string text = "Member \"" + name + "\" { Type Adult } Leader 0";
    const auto read = read_group(bytes(text));
    REQUIRE(read);
    CHECK(read->members[0].name == std::string(kMostNameBytes - 1, 'a'));
}

TEST_CASE("a member's repeated part and colour lines past the cap are left out")
{
    std::string text = "Member \"A\" { Type Adult ";
    for (usize i = 0; i < kMostMemberLines + 4; ++i)
        text += "Part Head \"X\" 0 Palette Skin 1 ";
    text += "} Leader 0";
    const auto read = read_group(bytes(text));
    REQUIRE(read);
    CHECK(read->members[0].parts.size() == kMostMemberLines);
    CHECK(read->members[0].paints.size() == kMostMemberLines);
}

TEST_CASE("a group file of nineteen thousand members, UTF-16 with LF line ends, is read quickly to the member cap")
{
    std::string text = "Version  0\nName  \"Crowd\"\n";
    for (usize i = 0; i < 19'000; ++i)
        text += "Member  \"Guest " + std::to_string(i) + "\"\n{\n    Type Adult\n    SubType Male\n    Part Head  \"AM01_HEAD\"   0\n    Palette Skin  3\n    RideIntensity  1\n}\n";
    text += "Leader  0\n";
    std::vector<std::byte> data { std::byte { 0xFF }, std::byte { 0xFE } };
    for (const char c : text)
    {
        data.push_back(static_cast<std::byte>(c));
        data.push_back(std::byte { 0 });
    }
    const auto started = std::chrono::steady_clock::now();
    const auto read = read_group(data);
    const auto took = std::chrono::steady_clock::now() - started;
    REQUIRE(read);
    CHECK(read->members.size() == kMostGroupMembers);
    CHECK(read->dropped == 19'000 - kMostGroupMembers);
    CHECK(took < std::chrono::seconds(2));
}

TEST_CASE("a group file in UTF-8 after a byte order mark keeps its names")
{
    const auto read = read_group(bytes("\xEF\xBB\xBFMember \"Zo\xC3\xAB\" { Type Adult } Leader 0"));
    REQUIRE(read);
    CHECK(read->members[0].name == "Zo\xC3\xAB");
}

TEST_CASE("a member's block with no Member line before it, as where files were pasted together, is kept with no name")
{
    const auto read = read_group(bytes("Member \"A\"\r\n{ Type Adult }\r\nLeader 0\r\n{\r\n Type Child\r\n}\r\nMember \"B\" { Type Adult }\r\nLeader 2\r\n"));
    REQUIRE(read);
    REQUIRE(read->members.size() == 3);
    CHECK(read->members[1].name.empty());
    CHECK(read->members[1].type == "Child");
    CHECK(read->nameless_lines == std::vector<usize> { 4 });
    CHECK(read->leader == 2); // The last Leader line stands
}

TEST_CASE("whole group files pasted one after another read as one group")
{
    std::string text;
    for (usize i = 0; i < 3; ++i)
        text += "Version 0\r\nName \"Boy\"\r\nMember \"Boy " + std::to_string(i) + "\"\r\n{\r\n Type Child\r\n SubType Male\r\n Part Head \"\" 0\r\n}\r\nLeader 0\r\n";
    const auto read = read_group(bytes(text));
    REQUIRE(read);
    CHECK(read->members.size() == 3);
    CHECK(read->name == "Boy");
    CHECK(read->members[2].parts[0].symbol.empty()); // An empty part, dressed at random when they come
}

TEST_CASE("a folder of thousands of small group files is read quickly, to the file cap, in name order")
{
    const auto folder = std::filesystem::temp_directory_path() / "rct3_group_folder_test";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    for (usize i = 0; i < 4'000; ++i)
        std::ofstream(folder / std::format("Family{:04}.txt", 3'999 - i)) << "Version 0\r\nMember \"Kid\"\r\n{\r\n Type Child\r\n SubType Female\r\n}\r\nMember \"Mum\"\r\n{\r\n Type Adult\r\n SubType Female\r\n}\r\nLeader 1\r\n";
    std::ofstream(folder / "notes.md") << "not a group";
    const auto started = std::chrono::steady_clock::now();
    const GroupFolder read = read_group_folder(&folder, kMostGroupFiles);
    const auto took = std::chrono::steady_clock::now() - started;
    std::filesystem::remove_all(folder);
    REQUIRE(read.files.size() == kMostGroupFiles);
    CHECK(read.left == 4'000 - kMostGroupFiles);
    CHECK(read.files[0].file_name == "Family0000.txt");
    CHECK(read.files[0].group->members.size() == 2);
    CHECK(took < std::chrono::seconds(2));
}
