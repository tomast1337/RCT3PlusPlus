// SPDX-License-Identifier: GPL-3.0-or-later
//
// The player's pictures on the park's billboards (park/advert_pictures.hpp). A billboard given a picture shows it
// on its face, the part of its model marked for adverts, drawn again over the board with the picture in place of
// the board's own. A board whose picture is not on this machine keeps its own face.
#pragma once

#include "park/object/mesh.hpp"
#include "render/device.hpp"
#include "ui/ui_textures.hpp"

#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace rct3::scene
{

    namespace park
    {
        struct ParkScene;
    }

    struct AdvertBoards
    {
        std::vector<rct3::park::object::ObjectMesh> meshes; ///< Of each board's face, painted with its picture's name
        ui::UiTextures pictures;                            ///< By the park's name for the picture
        std::set<std::string> missing;                      ///< Pictures not found or not read, not looked for again
        usize counted = 0;                                  ///< The count of objects the faces were made for
        bool stale = true;                                  ///< Make the faces again at the next update
    };

    /// The folders a park's picture names are found under: the user's pictures, then the game's, when known.
    [[nodiscard]] std::vector<std::filesystem::path> picture_roots(const park::ParkScene* scene);

    /// Makes the faces again when objects were added or removed or a board was given a picture. Call once per
    /// update.
    void update_advert_boards(render::Device* device, park::ParkScene* scene);

    void draw_advert_boards(render::Device* device, const park::ParkScene* scene, glm::mat4 transform, const render::SceneLight* light);

    void destroy_advert_boards(render::Device* device, AdvertBoards* boards);

} // namespace rct3::scene
