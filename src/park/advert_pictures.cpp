// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/advert_pictures.hpp"

#include "image/picture_file.hpp"
#include "strings/ascii.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <ranges>
#include <system_error>

namespace rct3::park
{

    namespace fs = std::filesystem;

    std::string saved_picture_name(const fs::path* relative)
    {
        std::string name(kPicturesFolder);
        for (const fs::path& part : *relative)
        {
            name += '\\';
            name += part.string();
        }
        return name;
    }

    std::optional<fs::path> find_saved_picture(std::string_view saved, std::span<const fs::path> roots)
    {
        // The name comes from a park file: each folder of it is checked before it is joined to a root.
        fs::path relative;
        bool first = true;
        for (const auto piece : std::views::split(saved, '\\'))
        {
            const std::string_view part(piece.begin(), piece.end());
            if (std::exchange(first, false) && strings::equals_ignoring_case(part, kPicturesFolder))
                continue;
            if (part.empty() || part == "." || part == ".." || part.find_first_of(":/") != std::string_view::npos)
                return std::nullopt;
            relative /= fs::path(part);
        }
        if (relative.empty())
            return std::nullopt;
        for (const fs::path& root : roots)
        {
            std::error_code error;
            if (fs::path found = root / relative; fs::is_regular_file(found, error))
                return found;
        }
        return std::nullopt;
    }

    i32 picture_shape(u32 width, u32 height)
    {
        constexpr i32 kWidest = 3;
        if (width == 0 || height == 0)
            return 0;
        return std::clamp(static_cast<i32>(std::lround(std::log2(static_cast<f64>(width) / height))), -kWidest, kWidest);
    }

    std::string shape_text(i32 shape)
    {
        if (shape >= 0)
            return std::format("~{}:1", 1 << shape);
        return std::format("~1:{}", 1 << -shape);
    }

    std::vector<PictureEntry> picture_entries(const fs::path* folder)
    {
        std::vector<PictureEntry> out;
        std::error_code error;
        for (fs::directory_iterator it(*folder, error), end; !error && it != end && out.size() < kMostPictureEntries; it.increment(error))
        {
            if (it->is_directory(error))
                out.push_back({ .path = it->path(), .folder = true });
            else if (it->is_regular_file(error) && image::is_picture_file(&it->path()))
                out.push_back({ .path = it->path() });
        }
        std::ranges::sort(out, [](const PictureEntry& a, const PictureEntry& b) {
            if (a.folder != b.folder)
                return a.folder;
            return a.path.filename() < b.path.filename();
        });
        return out;
    }

} // namespace rct3::park
