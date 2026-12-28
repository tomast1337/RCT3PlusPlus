// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/find_game.hpp"

#include "assets/embedded_files.hpp"
#include "image/picture_file.hpp"
#include "logging/log.hpp"
#include "platform/folder_picker.hpp"
#include "strings/unicode.hpp"
#include "ui/fallback_font.hpp"
#include "ui/game_style.hpp"
#include "ui/scale.hpp"
#include "ui/translation_file.hpp"
#include "ui/widgets/panel.hpp"

#include <array>
#include <chrono>
#include <format>
#include <map>
#include <utility>
#include <vector>

namespace rct3::scene
{

    namespace
    {

        constexpr std::string_view kBannerSkin = "find-game-banner";
        constexpr std::string_view kBannerName = "banner";
        constexpr std::string_view kPickerTitle = "Rct3pp_FindGame_PickerTitle";
        constexpr f32 kFolderIconSize = 30; ///< Units, in the window's corner disc

        /// The em of each role's text in units: near the game's fonts, which are not at hand.
        struct RoleSize
        {
            ui::font::FontRole role = ui::font::FontRole::Small;
            f32 em = 0;
        };
        constexpr std::array kRoleSizes = { RoleSize { ui::font::FontRole::Small, 13 }, RoleSize { ui::font::FontRole::Medium, 15 }, RoleSize { ui::font::FontRole::Large, 19 } };

        // The fonts rendered again at `scale` pixels per unit, so they stay sharp on a scaled interface.
        std::expected<void, std::string> render_fonts(render::Device* device, FindGameScene* scene, f32 scale)
        {
            ui::destroy_textures(device, &scene->font_pages);
            for (const RoleSize& size : kRoleSizes)
            {
                auto baked = ui::bake_truetype(&scene->font_file, size.em * scale, ui::kFallbackRanges);
                if (!baked)
                    return std::unexpected(baked.error());
                std::map<std::string, ovl::texture::RgbaImage, std::less<>> named;
                for (usize i = 0; i < baked->pages.size(); ++i)
                    named.emplace(std::format("font{}#{}", size.em, i), std::move(baked->pages[i]));
                auto uploaded = ui::upload_textures(device, &named);
                if (!uploaded)
                    return std::unexpected(uploaded.error());
                std::vector<ui::font::Font::Page> pages;
                for (usize i = 0; i < named.size(); ++i)
                {
                    const ui::UiTexture& t = uploaded->at(std::format("font{}#{}", size.em, i));
                    pages.push_back({ ui::texture_id(t.handle), t.width, t.height });
                }
                scene->font_pages.merge(*uploaded);
                scene->fonts.set(size.role, ui::font_from_baked(&*baked, pages, scale));
            }
            scene->fonts_scale = scale;
            return { };
        }

        // The banner across the room above the window, the window under it, both centred.
        void place(FindGameScene* scene, ui::Rect view)
        {
            ui::screens::find_game::FindGameWindow& window = *scene->window;
            const ui::Rect& size = window.placement.offsets;
            const auto layout = ui::screens::find_game::screen_layout(view, size.width(), size.height(), &scene->style);
            window.placement = ui::top_left(layout.window.x0, layout.window.y0, layout.window.width(), layout.window.height());
            if (auto banner = scene->desktop.root().find(kBannerName))
            {
                banner->visible = !layout.banner.empty();
                banner->placement = ui::top_left(layout.banner.x0, layout.banner.y0, layout.banner.width(), layout.banner.height());
            }
            scene->desktop.layout(view);
        }

    } // namespace

    std::expected<FindGameScene, std::string> create_find_game_scene(render::Device* device, const config::game::InstallPlaces* places, std::optional<config::game::InstallProblem> problem, const std::filesystem::path* folder, std::string_view language, std::optional<f32> scale, const ui::Palette* palette)
    {
        FindGameScene scene;
        scene.scale = scale;
        scene.palette = *palette;
        auto strings = ui::own_strings(language);
        if (!strings)
            return std::unexpected(std::format("strings: {}", strings.error()));
        scene.strings = std::make_unique<ui::StringTable>(std::move(*strings));

        const auto font_bytes = assets::embedded_file(ui::kBuiltInFont);
        if (!font_bytes)
            return std::unexpected(std::format("{} is not built in", ui::kBuiltInFont));
        const auto* first = reinterpret_cast<const u8*>(font_bytes->data());
        auto font = ui::read_truetype({ first, first + font_bytes->size() });
        if (!font)
            return std::unexpected(std::format("{}: {}", ui::kBuiltInFont, font.error()));
        scene.font_file = std::move(*font);

        auto renderer = ui::create_ui_renderer(device);
        if (!renderer)
            return std::unexpected(renderer.error());
        scene.renderer = *renderer;

        // The banner is ours (assets/icon); without it the window shows alone.
        if (const auto png = assets::embedded_file("icon/banner.png"))
        {
            if (auto image = image::decode_picture(*png))
            {
                std::map<std::string, ovl::texture::RgbaImage, std::less<>> named;
                named.emplace(std::string(kBannerSkin), std::move(*image));
                if (auto uploaded = ui::upload_textures(device, &named))
                {
                    scene.banner = std::move(*uploaded);
                    const ui::UiTexture& t = scene.banner.begin()->second;
                    const ui::skin::SkinRef banner { { ovl::GuiSkinKind::Rect, { 0, t.width }, { 0, t.height }, 2, 2 }, ui::texture_id(t.handle), t.width, t.height, { } };
                    scene.skins.add(std::string(kBannerSkin), &banner);
                }
            }
            else
                logging::logger("ui").warning("banner: {}", image.error());
        }
        ui::game_skins::use_coded_skins(&scene.skins, &scene.palette);
        scene.skins.set_coded(ui::screens::find_game::kFolderIcon, ui::screens::find_game::folder_icon(&scene.palette, kFolderIconSize));
        scene.style = ui::game_skins::find_game_style(&scene.palette);

        ui::Widget& root = scene.desktop.root();
        auto& backdrop = root.add<ui::widgets::Panel>("backdrop", std::string { });
        backdrop.colour = scene.style.backdrop;
        root.add<ui::widgets::Panel>(std::string(kBannerName), std::string(kBannerSkin));
        scene.window = &root.add<ui::screens::find_game::FindGameWindow>("find_game", &scene.style, &*scene.strings, config::game::install_candidates(places), std::move(problem), folder);
        scene.desktop.tooltip_style = ui::game_skins::tooltip_style(&scene.palette);
        scene.desktop.set_keyboard_focus(&scene.window->folder_box());
        return scene;
    }

    f32 find_game_scale(const render::Device* device, const FindGameScene* scene)
    {
        return ui::interface_scale(static_cast<f32>(device->extent().height), scene->scale, device->render_scale());
    }

    FindGameChoice update_find_game_scene(render::Device* device, FindGameScene* scene, const ui::PointerState* pointer_pixels, const ui::KeyboardState* keyboard, units::Seconds elapsed)
    {
        const f32 scale = find_game_scale(device, scene);
        if (scale != scene->fonts_scale)
        {
            if (auto rendered = render_fonts(device, scene, scale); !rendered)
                logging::logger("ui").warning("font {}: {}", ui::kBuiltInFont, rendered.error());
            scene->fonts_scale = scale; // Not tried again every frame
        }

        // 1. The system's folder window, once it closes.
        ui::screens::find_game::FindGameWindow& window = *scene->window;
        if (scene->picking.valid() && scene->picking.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
        {
            auto picked = scene->picking.get();
            window.set_choosing(false);
            window.set_picker_problem(picked ? std::nullopt : std::optional(strings::to_utf16(picked.error())));
            if (picked && *picked)
                window.set_folder(&**picked);
        }

        // 2. The pointer and keys, on the screen laid out for the window's size.
        const render::Extent extent = device->extent();
        const ui::Rect view { 0, 0, static_cast<f32>(extent.width) / scale, static_cast<f32>(extent.height) / scale };
        place(scene, view);
        ui::PointerState pointer = *pointer_pixels;
        pointer.position = { pointer.position.x / scale, pointer.position.y / scale };
        scene->desktop.update(pointer, keyboard, { elapsed, &scene->fonts });
        place(scene, view); // The window fits its rows again as it updates

        // 3. What the player asked for.
        if (window.take_choose() && !scene->picking.valid())
        {
            window.set_choosing(true);
            const std::string title = strings::to_utf8(scene->strings->get(kPickerTitle));
            scene->picking = std::async(std::launch::async, [title] { return platform::pick_folder(&title); });
        }
        return { .accepted = window.take_accepted(), .quit = window.take_quit() };
    }

    void draw_find_game_scene(render::Device* device, FindGameScene* scene)
    {
        scene->list.clear();
        scene->list.set_scale(find_game_scale(device, scene));
        ui::DrawContext context { scene->list, scene->skins, scene->fonts, scene->palette };
        scene->desktop.draw(&context);
        ui::render_draw_list(device, scene->renderer, &scene->list);
    }

    void destroy_find_game_scene(render::Device* device, FindGameScene* scene)
    {
        // An open folder window is left to close on its own: the future's destructor waits for it.
        ui::destroy_textures(device, &scene->banner);
        ui::destroy_textures(device, &scene->font_pages);
        ui::destroy_ui_renderer(device, &scene->renderer);
    }

} // namespace rct3::scene
