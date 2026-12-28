// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/interface_assets.hpp"

#include "core/types.hpp"
#include "logging/log.hpp"
#include "ui/game_style.hpp"
#include "ui/language.hpp"
#include "ui/screens/dialogs/about.hpp"
#include "ui/skin/set.hpp"
#include "ui/translation_file.hpp"
#include "ui/truetype_font.hpp"

#include <format>
#include <utility>

namespace rct3::ui
{

    std::expected<InterfaceAssets, std::string> load_interface_assets(render::Device* device, const config::game::GameInstall* install, const std::string* language, const std::filesystem::path* fallback_font, const Palette* palette, std::span<const std::string_view> more_skins)
    {
        const auto log = logging::logger("ui");
        // Our own strings; a key the language lacks falls back to English.
        auto strings = own_strings(*language);
        if (!strings)
            return std::unexpected(std::format("strings: {}", strings.error()));
        const auto main_ovl = install->find(game_skins::kMainOverlay);
        if (!main_ovl)
            return std::unexpected(std::format("{} not found", game_skins::kMainOverlay));
        auto set = skin::load_skin_set(&*main_ovl, game_skins::kWholeTextures);
        if (!set)
            return std::unexpected(set.error());
        for (const std::string_view name : more_skins)
        {
            const auto path = install->find(name);
            if (!path)
            {
                // Older releases lack the newer files (the first one has no updated front screen logo).
                log.info("skins {}: not in this install", name);
                continue;
            }
            auto more = skin::load_skin_set(&*path);
            if (!more)
            {
                log.warning("skins {}: {}", name, more.error());
                continue;
            }
            set->skins.merge(more->skins);
            set->images.merge(more->images);
        }

        InterfaceAssets assets;
        assets.palette = *palette;
        assets.install = *install;
        assets.fonts.language = *language;
        if (auto fallback = load_truetype(fallback_font))
            assets.fonts.fallback = std::move(*fallback);
        else
            log.warning("fallback font {}: {}; characters the game fonts lack will not show (run ./nob fetch)", fallback_font->string(), fallback.error());

        auto renderer = create_ui_renderer(device);
        if (!renderer)
            return std::unexpected(renderer.error());
        assets.renderer = *renderer;

        auto textures = upload_textures(device, &set->images);
        if (!textures)
        {
            destroy_interface_assets(device, &assets);
            return std::unexpected(textures.error());
        }
        assets.textures = std::move(*textures);
        assets.skins = skin_library(&set->skins, &assets.textures);
        game_skins::use_coded_skins(&assets.skins, &assets.palette);

        *assets.strings = std::move(*strings);
        // The credits and copyright lines stay the game's own words, read from the install: the language's,
        // else English's.
        for (const std::string& name : { *language, std::string(kDefaultLanguage) })
        {
            const auto path = install->find(text_overlay(name));
            if (!path)
                continue;
            if (auto game = StringTable::load(&*path))
            {
                screens::dialogs::add_game_credits(&*assets.strings, &*game);
                break;
            }
        }
        return assets;
    }

    const font::FontSet& fonts_for(render::Device* device, InterfaceAssets* assets, f32 view_width)
    {
        return fonts_for(device, &*assets->install, &assets->fonts, view_width);
    }

    void destroy_interface_assets(render::Device* device, InterfaceAssets* assets)
    {
        destroy_textures(device, &assets->textures);
        destroy_interface_fonts(device, &assets->fonts);
        destroy_ui_renderer(device, &assets->renderer);
        *assets = { };
    }

} // namespace rct3::ui
