// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/font/images.hpp"

#include "core/types.hpp"
#include "ovl/texture/pixels.hpp"
#include "ovl/texture/texture.hpp"

#include <map>

namespace rct3::ui::font
{

    std::expected<std::vector<FontImages>, std::string> load_font_images(const std::filesystem::path* path)
    {
        auto overlay = ovl::Overlay::load(path);
        if (!overlay)
            return std::unexpected(std::string(ovl::to_string(overlay.error())));
        const ovl::texture::TexturePixels pixels = ovl::texture::TexturePixels::index(&*overlay);

        std::map<std::string, ovl::texture::Texture, std::less<>> textures;
        std::vector<FontImages> fonts;
        for (const auto part : { core::maybe(&overlay->common()), overlay->unique() })
        {
            if (!part)
                continue;
            for (const ovl::texture::TextureItem& item : ovl::texture::read_textures(&*overlay, &*part))
            {
                if (item.texture)
                    textures.emplace(std::string(item.name), *item.texture);
            }
            for (ovl::FontItem& item : ovl::read_fonts(&*overlay, &*part))
            {
                if (!item.font)
                    continue;
                FontImages f { std::string(item.name), std::move(*item.font), { }, { } };
                fonts.push_back(std::move(f));
            }
        }

        std::vector<FontImages> out;
        for (FontImages& f : fonts)
        {
            const auto texture = textures.find(f.font.texture);
            if (texture == textures.end())
                continue;
            const usize count = pixels.frame_count(&texture->second);
            for (usize i = 0; i < count; ++i)
                f.pages.push_back(pixels.frame(&texture->second, i).value_or(ovl::texture::RgbaImage { }));
            if (f.pages.empty())
                continue;
            f.face = std::string(f.font.face);
            f.font.face = { };
            f.font.texture = { };
            out.push_back(std::move(f));
        }
        return out;
    }

} // namespace rct3::ui::font
