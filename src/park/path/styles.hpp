// SPDX-License-Identifier: GPL-3.0-or-later
//
// The path and queue styles a player can lay, as the install offers them. Each style has a folder of its own
// under the install's path or queue folder, and in it a small overlay ending in "_Stub" that describes the
// style: its name, the strings key of the name it shows, the picture that stands for it in the interface and
// one scenery item per piece. The pieces carry the price of laying one on the ground; every piece of a style
// costs the same in the files seen, so the first piece's price stands for the style.
//
// A path style names its ground pictures, then each piece four times over (the four names are the same in
// every file seen); a queue style names its pieces once each.
#pragma once

#include "ovl/overlay.hpp"
#include "ovl/piece_set.hpp"
#include "save/model/world.hpp"
#include "units/units.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::park::path
{

    struct PathStyle
    {
        std::string name;        ///< The style's own name, which the park's paths name it by
        std::string name_text;   ///< Key of its name in the strings
        std::string icon;        ///< Skin that stands for it in the interface
        units::Money piece_cost; ///< Of one piece laid on the ground
        bool queue = false;
        std::vector<std::string> pieces; ///< Symbols of the pieces raised paths are drawn with, in the order named
        /// The describing overlay, as a park names the overlay of a placed piece: relative to the install,
        /// without its ".common.ovl" ending. Empty when not read from a folder.
        std::string overlay;
        /// The support set its pieces name. What a ride, stall or door paved in it stands on once placed, too.
        std::string support_group { };
        /// Names a research category, as the plain path and queue do: research never invents it, and a park offers
        /// it whenever it makes it available.
        bool names_category = false;
    };

    /// The install's folders of path styles and of queue styles, relative to its root.
    inline constexpr std::string_view kPathStyleFolder = "Path";
    inline constexpr std::string_view kQueueStyleFolder = "Queue";
    /// The overlays the styles' pictures come from, relative to the install's root.
    inline constexpr std::string_view kPathIconFile = "Path/PathIcons.common.ovl";
    inline constexpr std::string_view kQueueIconFile = "Queue/QueueIcons.common.ovl";

    [[nodiscard]] PathStyle path_style(const ovl::PathType& type);
    [[nodiscard]] PathStyle queue_style(const ovl::QueueType& type);

    /// The path styles, then the queue styles, that the overlay describes; unreadable ones are left out.
    [[nodiscard]] std::vector<PathStyle> path_styles(const ovl::Overlay& overlay);

    /// The styles described in the folders under `folder` (the install's path or queue folder): by every common
    /// file in each folder whose loaders include path or queue types, in name order. Folders without a readable
    /// description are skipped.
    [[nodiscard]] std::vector<PathStyle> folder_path_styles(const std::filesystem::path& folder);

    /// Of `styles`, the one `path` was laid in: a queue's style for a queue, a path's for a path, by its name.
    [[nodiscard]] std::optional<const PathStyle&> laid_style(std::span<const PathStyle> styles, const save::model::PathTile& path);

} // namespace rct3::park::path
