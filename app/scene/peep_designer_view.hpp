// SPDX-License-Identifier: GPL-3.0-or-later
//
// What stands behind the peep designer on the front screen: the group files and the picture of the member.
//
// When a designer opens, the groups in our folder of guests are listed, then those in the original game's
// folder of them that none of ours shadows by name, and what each kind of person can wear is read from the
// names of the game's character files. Saving writes into our folder only, and deleting removes only our
// files: the game's are read, never changed. While a member is edited they stand turning round in the
// designer's picture, drawn with the game's people models, read the first time a designer shows one.
#pragma once

#include "config/game/install.hpp"
#include "config/user_data.hpp"
#include "core/types.hpp"
#include "park/person/models.hpp"
#include "render/device.hpp"
#include "ui/screens/front/peep_designer.hpp"
#include "ui/ui_textures.hpp"
#include "units/units.hpp"

#include <filesystem>
#include <optional>
#include <vector>

namespace rct3::scene
{

    struct PeepDesignerView
    {
        std::optional<config::UserData> data;            ///< Where our folder of guests is; without it nothing is saved
        std::optional<std::filesystem::path> game_saves; ///< The game's folder of the player's games, if found
        usize opened = 0;                                ///< The front end's count of designers when this one was filled
        // shortcut: the models and pictures stay until the front end goes, after the designer closes; let them go
        // with it if the front end's memory ever matters.
        std::optional<rct3::park::person::PersonLibrary> library;
        ui::UiTextures textures;
        usize uploaded = 0; ///< Of the library's pictures
        render::PipelineHandle solid;
        render::PipelineHandle cutout;
        render::PipelineHandle see_through;
        render::TextureHandle blank;
        render::TextureHandle target;
        u32 target_width = 0;
        u32 target_height = 0;
        f32 clock = 0; ///< Seconds the picture has turned
    };

    /// The groups, ours first, then those of the game's folder that none of ours shadows by name; a park's guests come
    /// from them too.
    [[nodiscard]] std::vector<ui::screens::front::DesignerGroup> read_designer_groups(const std::optional<config::UserData>* data, const std::optional<std::filesystem::path>* game_saves);

    /// Fills a designer `opened` anew, saves and deletes the groups it says, and moves the picture on.
    void update_peep_designer_view(PeepDesignerView* view, std::optional<ui::screens::front::PeepDesigner&> designer, usize opened, const config::game::GameInstall* install, units::Seconds elapsed);

    /// Draws the member the designer edits into its picture, `scale` pixels to the interface's unit. Call outside
    /// the interface's drawing: it draws into a target of its own between passes.
    void draw_peep_designer_view(render::Device* device, PeepDesignerView* view, std::optional<ui::screens::front::PeepDesigner&> designer, const config::game::GameInstall* install, f32 scale);

    void destroy_peep_designer_view(render::Device* device, PeepDesignerView* view);

} // namespace rct3::scene
