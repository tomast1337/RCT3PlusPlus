// SPDX-License-Identifier: GPL-3.0-or-later
//
// A group of guests the player makes in the peep designer: a family, a couple, friends. Each group is a small
// text file in the player's guests folder; the game ships one. It is a run of words and numbers split by spaces
// and line ends, a quoted word holding spaces:
//
//   Version  3
//   Member  "Sam"
//   {
//       Type Adult
//       SubType Female
//       Part Head  "XX01_HEAD"   0
//       Palette Skin  5
//       RideIntensity  0
//   }
//   Leader  0
//
// The version counts the times the group was saved. A Name line with the group's name in quotes may follow it;
// without one the group goes by its file name. Each member has a type and a sex, a Part line for each body part
// (the part, the symbol of the mesh it uses and a number, 0 in the shipped file), a Palette line for each colour
// (what it colours and its place in that palette), and how intense they like their rides. Leader is the place of
// the leader among the members, from 0.
//
// Files are plain bytes, or UTF-16 little-endian after a byte order mark. Lines end in CR LF, and the shipped
// file spaces its words as above, with a space at the end of most lines; `write_group` spaces them the same way, so
// a file read and written again comes back byte for byte.
#pragma once

#include "core/types.hpp"

#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace rct3::park::person
{

    /// One Part line: the part ("Head", "Body", "Legs") and the mesh it uses.
    struct GroupPart
    {
        std::string part { };
        std::string symbol { }; ///< Of the mesh set in the game's character files
        i32 number = 0;         ///< 0 in the shipped file
    };

    /// One Palette line: what it colours ("Skin", "UpperClothing", "LowerClothing") and its place in that palette.
    struct GroupPaint
    {
        std::string what { };
        i32 index = 0;
    };

    struct GroupMember
    {
        std::string name { };
        std::string type { }; ///< "Child", "Adult"
        std::string sex { };  ///< "Male", "Female"
        std::vector<GroupPart> parts { };
        std::vector<GroupPaint> paints { };
        i32 ride_intensity = 0;
    };

    struct GuestGroupFile
    {
        i32 version = 0;                     ///< Times saved
        std::optional<std::string> name { }; ///< None: the group goes by its file name
        std::vector<GroupMember> members { };
        i32 leader = 0; ///< In `members`
    };

    enum class GroupFileError : u8
    {
        Syntax,    ///< A word that does not belong where it stands, or a line cut short
        NoMembers, ///< No member, or a leader that is none of them
    };

    [[nodiscard]] const char* to_string(GroupFileError e) noexcept;

    /// The group in the bytes of a group file. Words are matched without regard to case.
    [[nodiscard]] std::expected<GuestGroupFile, GroupFileError> read_group(std::span<const std::byte> data);
    /// `group` as a group file: plain bytes when every character is ASCII, else UTF-16 after a byte order mark.
    [[nodiscard]] std::vector<std::byte> write_group(const GuestGroupFile* group);

} // namespace rct3::park::person
