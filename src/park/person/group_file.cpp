// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/person/group_file.hpp"

#include "core/types.hpp"
#include "strings/ascii.hpp"
#include "strings/unicode.hpp"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <iterator>
#include <string_view>
#include <system_error>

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
            case GroupFileError::TooBig:
                return "too big";
        }
        return "unknown";
    }

    std::expected<GuestGroupFile, GroupFileError> read_group(std::span<const std::byte> data)
    {
        if (data.size() > kMostGroupFileBytes)
            return std::unexpected(GroupFileError::TooBig);
        const auto name_of = [](std::string_view w) {
            usize n = std::min(w.size(), kMostNameBytes);
            while (n < w.size() && n > 0 && (static_cast<u8>(w[n]) & 0xC0) == 0x80) // Not in the middle of a character
                --n;
            return std::string(w.substr(0, n));
        };

        // 1. The text as UTF-8: UTF-16 or UTF-8 after a byte order mark, else one character a byte.
        std::string text;
        if (data.size() >= 2 && data[0] == std::byte { 0xFF } && data[1] == std::byte { 0xFE })
        {
            std::u16string wide;
            for (usize i = 2; i + 1 < data.size(); i += 2)
                wide.push_back(static_cast<char16_t>(std::to_integer<u16>(data[i]) | std::to_integer<u16>(data[i + 1]) << 8));
            text = strings::to_utf8(wide);
        }
        else if (data.size() >= 3 && data[0] == std::byte { 0xEF } && data[1] == std::byte { 0xBB } && data[2] == std::byte { 0xBF })
            text.assign(reinterpret_cast<const char*>(data.data()) + 3, data.size() - 3);
        else
            for (const std::byte b : data)
                strings::append_utf8(&text, std::to_integer<char32_t>(b));

        // 2. Its words, read one at a time: runs between spaces and line ends, or between quotes.
        usize at = 0;
        const auto next = [&]() -> std::optional<std::string_view> {
            while (at < text.size() && (text[at] == ' ' || text[at] == '\t' || text[at] == '\r' || text[at] == '\n'))
                ++at;
            if (at >= text.size())
                return std::nullopt;
            const std::string_view all(text);
            if (text[at] == '"')
            {
                const usize end = std::min(text.find('"', at + 1), text.size());
                const std::string_view word = all.substr(at + 1, end - at - 1);
                at = std::min(end + 1, text.size());
                return word;
            }
            const usize end = std::min(text.find_first_of(" \t\r\n\"", at), text.size());
            const std::string_view word = all.substr(at, end - at);
            at = end;
            return word;
        };

        // 3. The group, word by word.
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
        usize line = 1; // Of the text up to `counted`, for nameless blocks
        usize counted = 0;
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
                group.name = name_of(*name);
            }
            else if (is(*word, "Member") || *word == "{")
            {
                // A block with no Member line before it, as where files were pasted together, is kept with no name.
                GroupMember member { };
                if (*word == "{")
                {
                    line += static_cast<usize>(std::ranges::count(std::string_view(text).substr(counted, at - counted), '\n'));
                    counted = at;
                    if (group.nameless_lines.size() < kMostGroupMembers)
                        group.nameless_lines.push_back(line);
                }
                else
                {
                    const auto name = next();
                    const auto open = next();
                    if (!name || !open || *open != "{")
                        return std::unexpected(GroupFileError::Syntax);
                    member.name = name_of(*name);
                }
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
                        if (member.parts.size() < kMostMemberLines)
                            member.parts.push_back({ .part = std::string(*part), .symbol = std::string(*symbol), .number = *n });
                    }
                    else if (is(*key, "Palette"))
                    {
                        const auto what = next();
                        const auto n = number();
                        if (!what || !n)
                            return std::unexpected(GroupFileError::Syntax);
                        if (member.paints.size() < kMostMemberLines)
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
                if (group.members.size() < kMostGroupMembers)
                    group.members.push_back(std::move(member));
                else
                    ++group.dropped;
            }
            else
                return std::unexpected(GroupFileError::Syntax);
        }
        const usize read = group.members.size() + group.dropped;
        if (group.members.empty() || !led || group.leader < 0 || static_cast<usize>(group.leader) >= read)
            return std::unexpected(GroupFileError::NoMembers);
        if (static_cast<usize>(group.leader) >= group.members.size())
            group.leader = 0;
        return group;
    }

    GroupFolder read_group_folder(const std::filesystem::path* folder, usize most)
    {
        namespace fs = std::filesystem;
        std::error_code error;
        std::vector<fs::path> paths;
        for (const auto& entry : fs::directory_iterator(*folder, error))
            if (entry.is_regular_file(error) && strings::equals_ignoring_case(entry.path().extension().string(), ".txt"))
                paths.push_back(entry.path());
        std::ranges::sort(paths);
        GroupFolder read { .left = paths.size() - std::min(paths.size(), most) };
        paths.resize(paths.size() - read.left);
        for (const fs::path& path : paths)
        {
            GroupFolderFile& file = read.files.emplace_back(GroupFolderFile { .file_name = path.filename().string() });
            if (fs::file_size(path, error) > kMostGroupFileBytes)
            {
                file.group = std::unexpected(GroupFileError::TooBig);
                continue;
            }
            std::ifstream in(path, std::ios::binary);
            const std::vector<char> chars { std::istreambuf_iterator<char>(in), { } };
            file.group = read_group(std::as_bytes(std::span(chars)));
        }
        return read;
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
