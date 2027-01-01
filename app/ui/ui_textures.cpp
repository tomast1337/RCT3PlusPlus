// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/ui_textures.hpp"

#include "core/types.hpp"
#include "ui/ui_renderer.hpp"

#include <format>
#include <span>

namespace rct3::ui
{

    std::expected<UiTextures, std::string> upload_textures(render::Device* device, const std::map<std::string, ovl::texture::RgbaImage, std::less<>>* images, std::optional<ovl::texture::MipAlpha> mips)
    {
        UiTextures textures;
        for (const auto& [name, image] : *images)
        {
            ovl::texture::MipChain chain;
            if (mips)
                chain = ovl::texture::mip_chain(&image, *mips);
            const auto pixels = std::as_bytes(std::span(mips ? chain.pixels : image.pixels));
            auto texture = device->create_texture({ .width = image.width, .height = image.height, .pixels = pixels, .label = name, .levels = mips ? chain.levels : 1 });
            if (!texture)
            {
                destroy_textures(device, &textures);
                return std::unexpected(std::format("{}: {}", name, texture.error()));
            }
            textures.emplace(name, UiTexture { *texture, static_cast<f32>(image.width), static_cast<f32>(image.height) });
        }
        return textures;
    }

    skin::SkinLibrary skin_library(const std::map<std::string, skin::NamedSkin, std::less<>>* skins, const UiTextures* textures)
    {
        skin::SkinLibrary library;
        for (const auto& [name, skin] : *skins)
        {
            const auto texture = textures->find(skin.texture);
            if (texture != textures->end())
            {
                const ui::skin::SkinRef ref { skin.layout, texture_id(texture->second.handle), texture->second.width, texture->second.height };
                library.add(name, &ref);
            }
        }
        return library;
    }

    void destroy_textures(render::Device* device, UiTextures* textures)
    {
        for (auto& [_, texture] : *textures)
            device->destroy_texture(texture.handle);
        textures->clear();
    }

} // namespace rct3::ui
