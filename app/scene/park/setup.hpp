// SPDX-License-Identifier: GPL-3.0-or-later
//
// Loading a park into its scene (scene/park/scene.hpp), and what the scene's other files share from it: the
// names of the windows it puts up, and uploading meshes and pictures.
#pragma once

#include "config/game/install.hpp"
#include "core/types.hpp"
#include "park/asset_index.hpp"
#include "park/ground/textures.hpp"
#include "park/object/mesh.hpp"
#include "park/person/outfit.hpp"
#include "render/device.hpp"
#include "ui/ui_textures.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::scene::park
{

    struct ParkScene;

    /// Names of the windows the scene puts up.
    inline constexpr std::string_view kGuideName = "tutorial";
    inline constexpr std::string_view kBarName = "bar";
    inline constexpr std::string_view kToolsName = "tools";
    inline constexpr std::string_view kMessagesName = "messages";
    inline constexpr std::string_view kHeightsName = "heights";
    inline constexpr std::string_view kMoneyName = "money";
    using rct3::park::person::kColourCells;
    inline constexpr std::string_view kInfoName = "info";
    inline constexpr std::string_view kRideCameraName = "ride_camera";       ///< The panel shown while riding along
    inline constexpr std::string_view kDartCamSightsName = "dartcam_sights"; ///< Over the view while in the DartCam
    inline constexpr std::string_view kPlacingName = "placing";              ///< The round panel of the scenery being placed
    inline constexpr std::string_view kDesignPlacingName = "design_placing"; ///< The round panel of a ride's design being placed

    template<typename T> std::expected<render::BufferHandle, std::string> upload(render::Device* device, render::BufferUsage usage, const std::vector<T>* items, std::string_view label)
    {
        return device->create_buffer({ usage, std::as_bytes(std::span(*items)), label });
    }

    /// The relief map uploaded beside picture `name` (park/relief_maps.hpp), or none.
    render::TextureHandle relief_of(const ui::UiTextures* textures, std::string_view name);

    /// Shrinks the park's pictures to the texture detail it loaded with (ovl::texture::texture_halvings), before upload.
    void fit_texture_detail(const ParkScene* scene, rct3::park::ground::GroundImages* images);

    /// Paints and uploads the pictures of `batches` the scene does not have yet.
    void add_textures(render::Device* device, ParkScene* scene, std::span<const rct3::park::object::ObjectBatch> batches);

    /// Adds to `index` the install's overlays its overlays take assets from, and those they take from in turn.
    void add_referenced(rct3::park::AssetIndex* index, const config::game::GameInstall* install);

} // namespace rct3::scene::park
