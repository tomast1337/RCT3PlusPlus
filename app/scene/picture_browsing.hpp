// SPDX-License-Identifier: GPL-3.0-or-later
//
// The custom image browser over the park (ui/screens/build/pictures.hpp): the player's own pictures for
// billboards, in our pictures folder and the game's (read only), shown together under the folder name the game
// gives them, "My Pictures". It opens from "Custom Image" in the billboards' list, where clicking a billboard
// starts placing it showing the picture, and from a billboard's advert page, where queueing a picture gives it to
// that billboard.
#pragma once

#include "core/types.hpp"
#include "park/advert_pictures.hpp"
#include "render/device.hpp"
#include "ui/interface_assets.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace rct3::scene
{

    namespace park
    {
        struct ParkScene;
    }

    struct PictureBrowsing
    {
        std::filesystem::path folder; ///< Under the pictures folders; empty for their top
        /// The entries listed after "up a level" when there is one, and of each its size and small copy.
        struct Entry
        {
            rct3::park::PictureEntry entry;
            u32 width = 0;
            u32 height = 0;
            std::optional<render::TextureHandle> thumbnail;
        };
        std::vector<Entry> entries;
        bool up = false;                ///< The grid starts with "up a level"
        std::optional<usize> picked;    ///< Of `entries`
        std::vector<std::string> queue; ///< As parks name the pictures
        std::optional<u64> board;       ///< The billboard the browser gives a picture to; none to place a new one
        bool stale = false;             ///< List the folder and queue again at the next update
    };

    /// Opens the browser for the billboard saved under `board`, or to place a new one.
    void open_picture_browser(park::ParkScene* scene, const ui::InterfaceAssets* assets, std::optional<u64> board);

    /// Each frame: opens the browser when "Custom Image" was picked, and answers what the player does in it; prices
    /// in the game's `currency` option.
    void update_picture_browsing(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets, i32 currency);

    void destroy_picture_browsing(render::Device* device, PictureBrowsing* browsing);

} // namespace rct3::scene
