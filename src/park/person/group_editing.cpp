// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/person/group_editing.hpp"

#include "core/types.hpp"
#include "strings/ascii.hpp"

#include <algorithm>
#include <ranges>
#include <utility>

namespace rct3::park::person
{

    void add_wardrobe_file(GroupWardrobe* wardrobe, PersonKind kind, std::string_view file_name)
    {
        // "<set>_Stub.<anything>", the set ending in a section's name, a swimsuit's with digits after it.
        constexpr std::string_view kStub = "_Stub.";
        const auto stub = file_name.find(kStub);
        if (stub == std::string_view::npos)
            return;
        const std::string_view symbol = file_name.substr(0, stub);
        const std::string_view plain = symbol.substr(0, symbol.find_last_not_of("0123456789") + 1);
        for (usize s = 0; s < kGroupSectionCount; ++s)
        {
            const std::string_view section = kGroupSections[s];
            const bool swim = s >= static_cast<usize>(GroupSection::SwimSuitBody);
            // Only a swimsuit's sets are numbered after the section's name.
            if (!(swim ? plain : symbol).ends_with(std::string("_") + std::string(section)))
                continue;
            std::string upper(symbol);
            std::ranges::transform(upper, upper.begin(), [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; });
            std::vector<std::string>& sets = wardrobe->parts[static_cast<usize>(kind)][s];
            const auto at = std::ranges::lower_bound(sets, upper);
            if (at == sets.end() || *at != upper)
                sets.insert(at, std::move(upper));
            return;
        }
    }

    std::optional<PersonKind> member_kind(const GroupMember* member)
    {
        for (usize k = 0; k < kPersonKindCount; ++k)
            if (strings::equals_ignoring_case(member->type, kPersonKinds[k].type) && strings::equals_ignoring_case(member->sex, kPersonKinds[k].sex))
                return static_cast<PersonKind>(k);
        return std::nullopt;
    }

    std::string_view member_part(const GroupMember* member, GroupSection section)
    {
        const auto part = std::ranges::find_if(member->parts, [&](const GroupPart& p) { return strings::equals_ignoring_case(p.part, kGroupSections[static_cast<usize>(section)]); });
        if (part == member->parts.end())
            return { };
        return part->symbol;
    }

    i32 member_colour(const GroupMember* member, GroupColour colour)
    {
        const auto paint = std::ranges::find_if(member->paints, [&](const GroupPaint& p) { return strings::equals_ignoring_case(p.what, kGroupColours[static_cast<usize>(colour)]); });
        if (paint == member->paints.end())
            return 0;
        return paint->index;
    }

    void set_member_colour(GroupMember* member, GroupColour colour, i32 index)
    {
        const std::string_view what = kGroupColours[static_cast<usize>(colour)];
        auto paint = std::ranges::find_if(member->paints, [&](const GroupPaint& p) { return strings::equals_ignoring_case(p.what, what); });
        if (paint == member->paints.end())
            paint = member->paints.insert(member->paints.end(), { .what = std::string(what) });
        paint->index = index;
    }

    namespace
    {

        void set_part(GroupMember* member, GroupSection section, std::string symbol)
        {
            const std::string_view name = kGroupSections[static_cast<usize>(section)];
            auto part = std::ranges::find_if(member->parts, [&](const GroupPart& p) { return strings::equals_ignoring_case(p.part, name); });
            if (part == member->parts.end())
                part = member->parts.insert(member->parts.end(), { .part = std::string(name) });
            part->symbol = std::move(symbol);
            part->number = 0;
        }

        const std::vector<std::string>& choices(const GroupMember* member, GroupSection section, const GroupWardrobe* wardrobe)
        {
            static const std::vector<std::string> kNone;
            const auto kind = member_kind(member);
            if (!kind)
                return kNone;
            return wardrobe->parts[static_cast<usize>(*kind)][static_cast<usize>(section)];
        }

    } // namespace

    GroupMember make_member(std::string name, PersonKind kind, const GroupWardrobe* wardrobe)
    {
        GroupMember member { .name = std::move(name) };
        set_member_kind(&member, kind, wardrobe);
        for (usize c = 0; c < kGroupColourCount; ++c)
            set_member_colour(&member, static_cast<GroupColour>(c), 0);
        return member;
    }

    void set_member_kind(GroupMember* member, PersonKind kind, const GroupWardrobe* wardrobe)
    {
        member->type = std::string(kPersonKinds[static_cast<usize>(kind)].type);
        member->sex = std::string(kPersonKinds[static_cast<usize>(kind)].sex);
        for (usize s = 0; s < kGroupSectionCount; ++s)
        {
            const auto& sets = wardrobe->parts[static_cast<usize>(kind)][s];
            set_part(member, static_cast<GroupSection>(s), sets.empty() ? std::string { } : sets.front());
        }
    }

    void step_member_part(GroupMember* member, GroupSection section, i32 step, const GroupWardrobe* wardrobe)
    {
        const auto& sets = choices(member, section, wardrobe);
        if (sets.empty())
            return;
        const auto count = static_cast<i32>(sets.size());
        const auto now = std::ranges::find_if(sets, [&](const std::string& s) { return strings::equals_ignoring_case(s, member_part(member, section)); });
        // A set the kind lacks counts as standing before the first.
        const i32 from = now != sets.end() ? static_cast<i32>(now - sets.begin()) : (step > 0 ? -1 : 0);
        set_part(member, section, sets[static_cast<usize>(((from + step) % count + count) % count)]);
    }

    void step_member_colour(GroupMember* member, GroupColour colour, i32 step)
    {
        set_member_colour(member, colour, ((member_colour(member, colour) + step) % kColourChoices + kColourChoices) % kColourChoices);
    }

    void randomize_member(GroupMember* member, const GroupWardrobe* wardrobe, random::RandomState* random)
    {
        for (usize s = 0; s < kGroupSectionCount; ++s)
        {
            const auto& sets = choices(member, static_cast<GroupSection>(s), wardrobe);
            if (!sets.empty())
                set_part(member, static_cast<GroupSection>(s), sets[random::below(random, sets.size())]);
        }
        for (usize c = 0; c < kGroupColourCount; ++c)
            set_member_colour(member, static_cast<GroupColour>(c), static_cast<i32>(random::below(random, kColourChoices)));
    }

    void add_group_member(GuestGroupFile* group, GroupMember member)
    {
        group->members.push_back(std::move(member));
    }

    void remove_group_member(GuestGroupFile* group, usize index)
    {
        if (index >= group->members.size())
            return;
        group->members.erase(group->members.begin() + static_cast<std::ptrdiff_t>(index));
        const auto at = static_cast<i32>(index);
        if (group->leader == at)
            group->leader = 0;
        else if (group->leader > at)
            --group->leader;
    }

    std::string group_file_name(std::string_view name)
    {
        std::string file;
        for (const char c : name)
        {
            // What Windows refuses in a file name, and the control characters.
            constexpr std::string_view kRefused = "<>:\"/\\|?*";
            file.push_back(static_cast<u8>(c) < 32 || kRefused.contains(c) ? '_' : c);
        }
        if (file.empty() || std::ranges::all_of(file, [](char c) { return c == ' ' || c == '.'; }))
            file = "_";
        return file + ".txt";
    }

} // namespace rct3::park::person
