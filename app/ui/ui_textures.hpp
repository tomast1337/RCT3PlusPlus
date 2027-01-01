// SPDX-License-Identifier: GPL-3.0-or-later
//
// Named images uploaded as device textures, with the sizes skins need to turn pixels into texture
// coordinates.
#pragma once

#include "core/types.hpp"
#include "ovl/texture/image.hpp"
#include "render/device.hpp"
#include "ui/skin/library.hpp"
#include "ui/skin/set.hpp"

#include <expected>
#include <map>
#include <optional>
#include <string>

namespace rct3::ui
{

    struct UiTexture
    {
        render::TextureHandle handle;
        f32 width = 0;
        f32 height = 0;
    };

    using UiTextures = std::map<std::string, UiTexture, std::less<>>;

    /// Uploads every image, with its mip levels made as `mips` says when given; on failure, destroys what it
    /// uploaded and names the image that failed.
    [[nodiscard]] std::expected<UiTextures, std::string> upload_textures(render::Device* device, const std::map<std::string, ovl::texture::RgbaImage, std::less<>>* images, std::optional<ovl::texture::MipAlpha> mips = std::nullopt);

    void destroy_textures(render::Device* device, UiTextures* textures);

    /// The skins whose texture is among `textures`, ready for widgets.
    [[nodiscard]] skin::SkinLibrary skin_library(const std::map<std::string, skin::NamedSkin, std::less<>>* skins, const UiTextures* textures);

} // namespace rct3::ui
