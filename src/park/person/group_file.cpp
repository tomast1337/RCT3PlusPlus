// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/person/group_file.hpp"

#include "core/types.hpp"
#include "strings/ascii.hpp"
#include "strings/unicode.hpp"

#include <algorithm>
#include <charconv>
#include <string_view>

namespace rct3::park::person
{

    const char* to_string(GroupFileError e) noexcept
    {
        switch (e)
        {
            case GroupFileError::Syntax:
                return "a word out of place";
            case GroupFileError::NoMembers:
                return "no members, or a leader who is none of them";
        }
        return "unknown";
    }

    std::expected<GuestGroupFile, GroupFileError> read_group(std::span<const std::byte> data)
    {
        // 1. The text as UTF-8: UTF-16 after a byte order mark, else one character a byte.
        std::string text;
        if (data.size() >= 2 && data[0] == std::byte { 0xFF } && data[1] == std::byte { 0xFE })
        {
            std::u16string wide;
            for (usize i = 2; i + 1 < data.size(); i += 2)
                wide.push_back(static_cast<char16_t>(std::to_integer<u16>(data[i]) | std::to_integer<u16>(data[i + 1]) << 8));
            text = strings::to_utf8(wide);
        }
        else
            for (const std::byte b : data)
                strings::append_utf8(&text, std::to_integer<char32_t>(b));

        // 2. Its words: runs between spaces and line ends, or between quotes.
        std::vector<std::string_view> words;
        for (usize i = 0; i < text.size();)
        {
            const char c = text[i];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
                ++i;
            else if (c == '"')
            {
                const usize end = std::min(text.find('"', i + 1), text.size());
                words.push_back(std::string_view(text).substr(i + 1, end - i - 1));
                i = end + 1;
            }
            else
            {
                const usize end = std::min(text.find_first_of(" \t\r\n\"", i), text.size());
                words.push_back(std::string_view(text).substr(i, end - i));
                i = end;
            }
        }

        // 3. The group, word by word.
        usize at = 0;
        const auto next = [&]() -> std::optional<std::string_view> {
            if (at >= words.size())
                return std::nullopt;
            return words[at++];
        };
        const auto number = [&]() -> std::optional<i32> {
            const auto w = next();
            i32 v = 0;
            if (!w || std::from_chars(w->data(), w->data() + w->size(), v).ec != std::errc { })
                return std::nullopt;
            return v;
        };
        const auto is = [](std::string_view w, std::string_view key) { return strings::equals_ignoring_case(w, key); };

        GuestGroupFile group;
        bool led = false;
        while (const auto word = next())
        {
            if (is(*word, "Version") || is(*word, "Leader"))
            {
                const auto v = number();
                if (!v)
                    return std::unexpected(GroupFileError::Syntax);
                if (is(*word, "Version"))
                    group.version = *v;
                else
                {
                    group.leader = *v;
                    led = true;
                }
            }
            else if (is(*word, "Name"))
            {
                const auto name = next();
                if (!name)
                    return std::unexpected(GroupFileError::Syntax);
                group.name = std::string(*name);
            }
            else if (is(*word, "Member"))
            {
                const auto name = next();
                const auto open = next();
                if (!name || !open || *open != "{")
                    return std::unexpected(GroupFileError::Syntax);
                GroupMember member { .name = std::string(*name) };
                for (auto key = next(); key != "}"; key = next())
                {
                    if (!key)
                        return std::unexpected(GroupFileError::Syntax);
                    if (is(*key, "Type") || is(*key, "SubType"))
                    {
                        const auto w = next();
                        if (!w)
                            return std::unexpected(GroupFileError::Syntax);
                        (is(*key, "Type") ? member.type : member.sex) = std::string(*w);
                    }
                    else if (is(*key, "Part"))
                    {
                        const auto part = next();
                        const auto symbol = next();
                        const auto n = number();
                        if (!part || !symbol || !n)
                            return std::unexpected(GroupFileError::Syntax);
                        member.parts.push_back({ .part = std::string(*part), .symbol = std::string(*symbol), .number = *n });
                    }
                    else if (is(*key, "Palette"))
                    {
                        const auto what = next();
                        const auto n = number();
                        if (!what || !n)
                            return std::unexpected(GroupFileError::Syntax);
                        member.paints.push_back({ .what = std::string(*what), .index = *n });
                    }
                    else if (is(*key, "RideIntensity"))
                    {
                        const auto n = number();
                        if (!n)
                            return std::unexpected(GroupFileError::Syntax);
                        member.ride_intensity = *n;
                    }
                    else
                        return std::unexpected(GroupFileError::Syntax);
                }
                group.members.push_back(std::move(member));
            }
            else
                return std::unexpected(GroupFileError::Syntax);
        }
        if (group.members.empty() || !led || group.leader < 0 || static_cast<usize>(group.leader) >= group.members.size())
            return std::unexpected(GroupFileError::NoMembers);
        return group;
    }

    std::vector<std::byte> write_group(const GuestGroupFile* group)
    {
        // 1. The text, spaced as the shipped file is.
        std::string t;
        const auto line = [&](std::string_view s) {
            t += s;
            t += "\r\n";
        };
        line("Version  " + std::to_string(group->version) + " ");
        line("");
        if (group->name)
        {
            line("Name  \"" + *group->name + "\" ");
            line("");
        }
        for (const GroupMember& m : group->members)
        {
            line("Member  \"" + m.name + "\" ");
            line("");
            line("{");
            line("    Type " + m.type);
            line("    SubType " + m.sex);
            for (const GroupPart& p : m.parts)
                line("    Part " + p.part + "  \"" + p.symbol + "\"   " + std::to_string(p.number) + " ");
            for (const GroupPaint& p : m.paints)
                line("    Palette " + p.what + "  " + std::to_string(p.index) + " ");
            line("    RideIntensity  " + std::to_string(m.ride_intensity) + " ");
            line("    ");
            line("}");
            line("");
        }
        line("Leader  " + std::to_string(group->leader) + " ");

        // 2. Its bytes.
        std::vector<std::byte> out;
        if (std::ranges::all_of(t, [](char c) { return static_cast<u8>(c) < 0x80; }))
        {
            for (const char c : t)
                out.push_back(static_cast<std::byte>(c));
            return out;
        }
        out = { std::byte { 0xFF }, std::byte { 0xFE } };
        for (const char16_t c : strings::to_utf16(t))
        {
            out.push_back(static_cast<std::byte>(c & 0xFF));
            out.push_back(static_cast<std::byte>(c >> 8));
        }
        return out;
    }

} // namespace rct3::park::person
