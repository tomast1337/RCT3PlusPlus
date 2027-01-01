// SPDX-License-Identifier: GPL-3.0-or-later
//
// The player's own pictures on billboards. A park names each picture by its path under the player's pictures
// folder, written "My Pictures\<folders>\<file>" with backslashes, as the original game writes it: a park saved
// there finds its pictures here when the same files sit under our pictures folder (config::UserFolder::Pictures)
// or under the game's own, which is only ever read.
//
// A picture suits a board by its shape: the nearest of seven, from eight times as wide as high, through square,
// to eight times as high as wide.
#pragma once

#include "core/types.hpp"

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::park
{

    /// What a park's picture names start with: the pictures folder in the player's Documents.
    inline constexpr std::string_view kPicturesFolder = "My Pictures";

    /// The name a park keeps for the picture at `relative` under a pictures folder.
    [[nodiscard]] std::string saved_picture_name(const std::filesystem::path* relative);

    /// Where the picture `saved` names is on this machine: under the first of `roots` that holds it. Names that
    /// do not start with kPicturesFolder are taken as under it. Nothing when no root holds it, or when the name is
    /// a whole path or climbs out of the folder.
    [[nodiscard]] std::optional<std::filesystem::path> find_saved_picture(std::string_view saved, std::span<const std::filesystem::path> roots);

    /// The nearest shape to `width` over `height`: 0 square, 1 twice as wide, 2 four times, 3 eight times, and
    /// negative for as many times as high. 0 for an empty picture.
    [[nodiscard]] i32 picture_shape(u32 width, u32 height);

    /// A shape written as the browser shows it, "~4:1".
    [[nodiscard]] std::string shape_text(i32 shape);

    /// One entry of a folder of pictures, as the browser lists it: a folder to open, or a picture.
    struct PictureEntry
    {
        std::filesystem::path path { };
        bool folder = false;
    };

    /// The folders in `folder`, then the pictures in it, each by name. At most kMostPictureEntries; empty when
    /// the folder cannot be read.
    [[nodiscard]] std::vector<PictureEntry> picture_entries(const std::filesystem::path* folder);

    /// Folders beyond this many entries show only their first; a thumbnail is decoded for each.
    inline constexpr usize kMostPictureEntries = 300;

} // namespace rct3::park
