// SPDX-License-Identifier: GPL-3.0-or-later
//
// Changing a guest group as the peep designer does: who is in it, who leads, and how each member looks.
//
// A member is one of six kinds, a child, a teenager or an adult, male or female, and wears a head, a body and
// legs, and a swimsuit's body and legs, from the folder of the game's characters for that kind ("TF" for teenage
// girls). What each kind can wear is a wardrobe made from the file names in those folders. Each part and colour
// steps through its choices and wraps round at either end; colours are the sixteen cells of people's pictures
// (mesh.hpp). How intense a member likes their rides is one of four steps, from gentle to crazy.
#pragma once

#include "core/types.hpp"
#include "park/person/group_file.hpp"
#include "random/generator.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::park::person
{

    enum class PersonKind : u8
    {
        ChildMale,
        ChildFemale,
        TeenMale,
        TeenFemale,
        AdultMale,
        AdultFemale,
        Count_,
    };
    inline constexpr usize kPersonKindCount = static_cast<usize>(PersonKind::Count_);

    /// A kind as a group file names it, and its folder of the game's characters.
    struct PersonKindInfo
    {
        std::string_view type;
        std::string_view sex;
        std::string_view folder;
    };
    inline constexpr std::array<PersonKindInfo, kPersonKindCount> kPersonKinds { {
        { "Child", "Male", "CM" },
        { "Child", "Female", "CF" },
        { "Teenage", "Male", "TM" },
        { "Teenage", "Female", "TF" },
        { "Adult", "Male", "AM" },
        { "Adult", "Female", "AF" },
    } };

    /// The parts a member wears, by the names of their Part lines.
    enum class GroupSection : u8
    {
        Head,
        Body,
        Legs,
        SwimSuitBody,
        SwimSuitLegs,
        Count_,
    };
    inline constexpr usize kGroupSectionCount = static_cast<usize>(GroupSection::Count_);
    inline constexpr std::array<std::string_view, kGroupSectionCount> kGroupSections { "Head", "Body", "Legs", "SwimSuitBody", "SwimSuitLegs" };

    /// A member's colours, by the names of their Palette lines.
    enum class GroupColour : u8
    {
        Skin,
        UpperClothing,
        LowerClothing,
        UpperSwimSuit,
        LowerSwimSuit,
        Count_,
    };
    inline constexpr usize kGroupColourCount = static_cast<usize>(GroupColour::Count_);
    inline constexpr std::array<std::string_view, kGroupColourCount> kGroupColours { "Skin", "UpperClothing", "LowerClothing", "UpperSwimSuit", "LowerSwimSuit" };

    inline constexpr i32 kColourChoices = 16;  ///< Cells of a person's picture
    inline constexpr i32 kRideIntensities = 4; ///< Gentle, normal, wild and crazy

    /// What each kind can wear: for each section the sets' symbols, in upper case as the game writes them, sorted.
    struct GroupWardrobe
    {
        std::array<std::array<std::vector<std::string>, kGroupSectionCount>, kPersonKindCount> parts { };
    };

    /// Adds the set a character file of `kind`'s folder holds to its wardrobe, by the file's name: "TF02_Body_Stub",
    /// "TF01_SwimSuitLegs2_Stub" and the like, with its ending. Other files are left out.
    void add_wardrobe_file(GroupWardrobe* wardrobe, PersonKind kind, std::string_view file_name);

    /// Nothing when the member's type and sex are not one of the kinds.
    [[nodiscard]] std::optional<PersonKind> member_kind(const GroupMember* member);
    /// The symbol of the set the member wears there; empty for none.
    [[nodiscard]] std::string_view member_part(const GroupMember* member, GroupSection section);
    /// 0 when the member has no such colour.
    [[nodiscard]] i32 member_colour(const GroupMember* member, GroupColour colour);
    void set_member_colour(GroupMember* member, GroupColour colour, i32 index);

    /// A new member of `kind` called `name`, wearing the first set of each section, every colour the first.
    [[nodiscard]] GroupMember make_member(std::string name, PersonKind kind, const GroupWardrobe* wardrobe);
    /// Makes the member of `kind`, wearing the first set of each of its sections.
    void set_member_kind(GroupMember* member, PersonKind kind, const GroupWardrobe* wardrobe);
    /// The next set of the section (`step` 1) or the one before (-1), round the member's kind's choices.
    void step_member_part(GroupMember* member, GroupSection section, i32 step, const GroupWardrobe* wardrobe);
    void step_member_colour(GroupMember* member, GroupColour colour, i32 step);
    /// Every set and colour picked at random, the member's kind kept.
    void randomize_member(GroupMember* member, const GroupWardrobe* wardrobe, random::RandomState* random);

    /// Adds `member` at the end; the leader stays who it was (the first member when it is the first).
    void add_group_member(GuestGroupFile* group, GroupMember member);
    /// Takes member `index` out; the leader stays who it was, or is the first member when it was the one taken.
    void remove_group_member(GuestGroupFile* group, usize index);

    /// The name of the file of a group called `name`: the name with ".txt", what a file name cannot hold as "_".
    [[nodiscard]] std::string group_file_name(std::string_view name);

} // namespace rct3::park::person
