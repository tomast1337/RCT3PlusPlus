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
// Files are plain bytes, or UTF-16 little-endian or UTF-8 after a byte order mark. Lines end in CR LF, and the shipped
// file spaces its words as above, with a space at the end of most lines; `write_group` spaces them the same way, so
// a file read and written again comes back byte for byte.
//
// Files shared between players may come from other editors, some very large: a file over kMostGroupFileBytes is
// refused, and past kMostGroupMembers members, kMostNameBytes of a name, or kMostMemberLines parts or colours of a
// member the rest is left out. Shared folders run to thousands of files: past kMostGroupFiles the rest are not read.
#pragma once

#include "core/types.hpp"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace rct3::park::person
{

    // shortcut: past this many files of a folder the rest are not read, as the drop-down list of groups has no
    // scrolling and lays more out in columns off a 1280 by 720 screen; raise it when that list scrolls.
    inline constexpr usize kMostGroupFiles = 128;
    inline constexpr usize kMostGroupFileBytes = usize { 32 } << 20; ///< Shared files of twenty thousand members run to 14 MiB
    inline constexpr usize kMostGroupMembers = 256;
    inline constexpr usize kMostNameBytes = 64;   ///< Of UTF-8, cut at a character's start
    inline constexpr usize kMostMemberLines = 16; ///< Part lines, and Palette lines, of one member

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
        i32 leader = 0;    ///< In `members`
        usize dropped = 0; ///< Members past kMostGroupMembers, left out when read; never written
        /// Lines where a member's block stood with no Member line before it, as where files were pasted together; the
        /// member is kept with no name. The first kMostGroupMembers only; never written.
        std::vector<usize> nameless_lines { };
    };

    enum class GroupFileError : u8
    {
        Syntax,    ///< A word that does not belong where it stands, or a line cut short
        NoMembers, ///< No member, or a leader that is none of them
        TooBig,    ///< Over kMostGroupFileBytes
    };

    [[nodiscard]] const char* to_string(GroupFileError e) noexcept;

    /// The group in the bytes of a group file. Words are matched without regard to case. A leader among the members
    /// left out leads no more: the first member does.
    [[nodiscard]] std::expected<GuestGroupFile, GroupFileError> read_group(std::span<const std::byte> data);
    struct GroupFolderFile
    {
        std::string file_name { };
        std::expected<GuestGroupFile, GroupFileError> group { std::unexpected(GroupFileError::NoMembers) };
    };

    struct GroupFolder
    {
        std::vector<GroupFolderFile> files { }; ///< In name order
        usize left = 0;                         ///< Files past `most`, not read
    };

    /// The first `most` .txt files in `folder`, in name order, each read as a group; none when there is no folder.
    [[nodiscard]] GroupFolder read_group_folder(const std::filesystem::path* folder, usize most);
    /// `group` as a group file: plain bytes when every character is ASCII, else UTF-16 after a byte order mark.
    [[nodiscard]] std::vector<std::byte> write_group(const GuestGroupFile* group);

} // namespace rct3::park::person
