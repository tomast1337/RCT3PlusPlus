// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/picture_browsing.hpp"

#include "config/environment.hpp"
#include "image/picture_file.hpp"
#include "scene/advert_boards.hpp"
#include "scene/park/scene.hpp"
#include "strings/unicode.hpp"
#include "ui/game_style.hpp"
#include "ui/money_text.hpp"
#include "ui/screens/build/pictures.hpp"
#include "ui/screens/build/rows.hpp"
#include "ui/ui_renderer.hpp"

#include <algorithm>
#include <format>
#include <utility>

namespace rct3::scene
{

    namespace
    {
        constexpr std::string_view kBrowserName = "picture_browser";

        void clear_entries(render::Device* device, PictureBrowsing* b)
        {
            for (PictureBrowsing::Entry& e : b->entries)
                if (e.thumbnail)
                    device->destroy_texture(*e.thumbnail);
            b->entries.clear();
            b->picked.reset();
        }

        /// The folder shown, as the game titles it: its whole path, ending in a separator. Under the home folder it
        /// starts with "~", which keeps the player's name out of the title; without our data folder it is "My
        /// Pictures\<folders>\".
        std::u16string folder_title(const park::ParkScene* scene, const std::filesystem::path* folder)
        {
            if (!scene->saves.data)
            {
                std::string title(rct3::park::kPicturesFolder);
                for (const std::filesystem::path& part : *folder)
                    title += '\\' + part.string();
                return strings::to_utf16(title + '\\');
            }
            std::string title = (scene->saves.data->folder(config::UserFolder::Pictures) / *folder / "").make_preferred().string();
            if (const auto home = config::Environment::from_process().path(config::EnvVar::Home))
            {
                const std::string prefix = home->string();
                if (!prefix.empty() && title.size() > prefix.size() && title.starts_with(prefix) && title[prefix.size()] == std::filesystem::path::preferred_separator)
                    title = "~" + title.substr(prefix.size());
            }
            return strings::to_utf16(title);
        }

        /// Lists `b->folder` in the browser: its folders and pictures from every pictures folder, each name once,
        /// each picture with a small copy.
        // shortcut: every picture is read as the folder opens; read them beside the frame if big folders stall it.
        void show_folder(render::Device* device, const park::ParkScene* scene, const ui::StringTable* strings, PictureBrowsing* b, ui::screens::build::PictureBrowser* browser)
        {
            clear_entries(device, b);
            std::vector<rct3::park::PictureEntry> found;
            for (const std::filesystem::path& root : picture_roots(scene))
            {
                const std::filesystem::path folder = root / b->folder;
                for (rct3::park::PictureEntry& e : rct3::park::picture_entries(&folder))
                    if (!std::ranges::any_of(found, [&](const rct3::park::PictureEntry& f) { return f.folder == e.folder && f.path.filename() == e.path.filename(); }))
                        found.push_back(std::move(e));
            }
            std::ranges::stable_sort(found, [](const rct3::park::PictureEntry& l, const rct3::park::PictureEntry& r) { return l.folder && !r.folder; });
            found.resize(std::min(found.size(), rct3::park::kMostPictureEntries));
            // "Up a level" leads no higher than the pictures folders, but is offered there too, as the game does.
            std::vector<ui::screens::build::PictureTile> tiles;
            tiles.push_back({ .name = std::u16string(strings->get("AdMenu_DirUp")), .folder = true, .up = true });
            for (rct3::park::PictureEntry& e : found)
            {
                PictureBrowsing::Entry& entry = b->entries.emplace_back(PictureBrowsing::Entry { .entry = std::move(e) });
                ui::screens::build::PictureTile& tile = tiles.emplace_back(ui::screens::build::PictureTile { .name = strings::to_utf16(entry.entry.path.filename().string()), .folder = entry.entry.folder });
                if (entry.entry.folder)
                    continue;
                auto picture = image::load_picture(&entry.entry.path);
                if (!picture || picture->width == 0 || picture->height == 0)
                {
                    tile.name = std::u16string(strings->get("AdMenu_InvalidImage"));
                    continue;
                }
                entry.width = picture->width;
                entry.height = picture->height;
                // The small copy, nearest pixels, no side over the tile's.
                const u32 side = static_cast<u32>(ui::screens::build::picture_browser::kThumbnail);
                const f32 scale = std::min(1.0f, static_cast<f32>(side) / static_cast<f32>(std::max(picture->width, picture->height)));
                const u32 w = std::max(1u, static_cast<u32>(static_cast<f32>(picture->width) * scale));
                const u32 h = std::max(1u, static_cast<u32>(static_cast<f32>(picture->height) * scale));
                std::vector<u8> small(static_cast<usize>(w) * h * 4);
                for (u32 y = 0; y < h; ++y)
                    for (u32 x = 0; x < w; ++x)
                    {
                        const usize from = (static_cast<usize>(y * picture->height / h) * picture->width + x * picture->width / w) * 4;
                        std::copy_n(picture->pixels.begin() + static_cast<std::ptrdiff_t>(from), 4, small.begin() + static_cast<std::ptrdiff_t>((static_cast<usize>(y) * w + x) * 4));
                    }
                if (auto texture = device->create_texture({ w, h, render::TextureFormat::Rgba8, std::as_bytes(std::span(small)), "picture thumbnail" }))
                {
                    entry.thumbnail = *texture;
                    tile.picture = ui::texture_id(*texture);
                    tile.width = w;
                    tile.height = h;
                }
            }
            browser->show_folder(folder_title(scene, &b->folder), std::move(tiles));
        }

        void show_queue(const PictureBrowsing* b, ui::screens::build::PictureBrowser* browser)
        {
            std::vector<std::u16string> names;
            for (const std::string& name : b->queue)
                names.push_back(strings::to_utf16(name));
            browser->show_queue(std::move(names));
        }
    } // namespace

    void open_picture_browser(park::ParkScene* scene, const ui::InterfaceAssets* assets, std::optional<u64> board)
    {
        ui::Widget& root = scene->desktop->root();
        if (auto open = root.find(kBrowserName))
            root.remove(&*open);
        // The layout was checked when the program started.
        auto held = ui::screens::build::build_picture_browser(scene->layout, &assets->palette);
        if (!held)
            return;
        // Our pictures folder is made for the player to fill.
        if (scene->saves.data)
            (void)scene->saves.data->make_folder(config::UserFolder::Pictures);
        const ui::StringTable& strings = *assets->strings;
        const auto style = ui::game_skins::picture_browser_style(&assets->palette);
        auto& browser = root.add<ui::screens::build::PictureBrowser>(std::string(kBrowserName), &style, std::move(*held), std::u16string(strings.get("AdMenu_QueueImage")), std::u16string(strings.get("AdMenu_UnQueueImage")), std::u16string(strings.get(board ? "AdMenu_SuitableAdverts" : "AdMenu_SuitableScenery")));
        const ui::Rect& r = root.rect();
        browser.placement = ui::top_left((r.width() - browser.placement.offsets.width()) / 2, (r.height() - browser.placement.offsets.height()) / 2, browser.placement.offsets.width(), browser.placement.offsets.height());
        PictureBrowsing& b = scene->picture_browsing;
        b.board = board;
        b.folder.clear();
        b.queue.clear();
        b.stale = true;
    }

    void update_picture_browsing(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets, i32 currency)
    {
        PictureBrowsing& b = scene->picture_browsing;
        if (std::exchange(scene->build.custom_image, false))
            open_picture_browser(scene, assets, std::nullopt);
        auto browser = scene->desktop->root().find_as<ui::screens::build::PictureBrowser>(kBrowserName);
        if (!browser)
        {
            // The small copies go with the window.
            if (!b.entries.empty())
                clear_entries(device, &b);
            return;
        }
        if (std::exchange(b.stale, false))
        {
            show_folder(device, scene, &*assets->strings, &b, &*browser);
            show_queue(&b, &*browser);
        }
        if (const auto opened = browser->take_opened())
        {
            if (*opened == 0)
            {
                b.folder = b.folder.parent_path();
                show_folder(device, scene, &*assets->strings, &b, &*browser);
            }
            else if (const usize at = *opened - 1; at < b.entries.size() && b.entries[at].entry.folder)
            {
                b.folder /= b.entries[at].entry.path.filename();
                show_folder(device, scene, &*assets->strings, &b, &*browser);
            }
            else if (at < b.entries.size() && b.entries[at].width > 0)
            {
                // shortcut: every billboard is offered, whatever the picture's shape; keep to those it suits once
                // the game's choice is known.
                b.picked = at;
                const PictureBrowsing::Entry& e = b.entries[at];
                const std::u16string size = strings::to_utf16(std::format("{}x{} ({})", e.width, e.height, rct3::park::shape_text(rct3::park::picture_shape(e.width, e.height))));
                std::vector<ui::screens::build::PickerRow> signs;
                if (!b.board && items_loaded(&scene->build))
                {
                    const ui::Currency money = ui::currency(&*assets->strings, currency);
                    signs = ui::screens::build::picker_rows(rct3::park::BuildList::Billboards, loaded_items(&scene->build), &scene->build.offer, &*assets->strings, &money);
                    std::ranges::stable_sort(signs, { }, &ui::screens::build::PickerRow::cost);
                }
                browser->show_picture(e.thumbnail ? ui::texture_id(*e.thumbnail) : 0, e.width, e.height, strings::to_utf16(e.entry.path.filename().string()), size, std::move(signs));
            }
        }
        const auto picked_name = [&] {
            const std::filesystem::path relative = b.folder / b.entries[*b.picked].entry.path.filename();
            return rct3::park::saved_picture_name(&relative);
        };
        if (browser->take_queue() && b.picked && *b.picked < b.entries.size())
        {
            b.queue.push_back(picked_name());
            show_queue(&b, &*browser);
            // shortcut: a billboard shows the first picture queued; cycle through the queue once boards do.
            if (b.board)
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::ShowAdvert { .object = *b.board, .picture = b.queue.front() });
        }
        if (const auto unqueue = browser->take_unqueue(); unqueue && *unqueue < b.queue.size())
        {
            b.queue.erase(b.queue.begin() + static_cast<std::ptrdiff_t>(*unqueue));
            show_queue(&b, &*browser);
        }
        if (const auto sign = browser->take_sign(); sign && b.picked && *b.picked < b.entries.size() && *sign < loaded_items(&scene->build).size())
        {
            scene->build.asked = loaded_items(&scene->build)[*sign];
            scene->build.asked_picture = b.queue.empty() ? picked_name() : b.queue.front();
            scene->desktop->root().remove(&*browser);
            clear_entries(device, &b);
        }
    }

    void destroy_picture_browsing(render::Device* device, PictureBrowsing* browsing)
    {
        clear_entries(device, browsing);
    }

} // namespace rct3::scene
