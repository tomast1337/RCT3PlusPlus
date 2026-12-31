// SPDX-License-Identifier: GPL-3.0-or-later
//
// The scenery menu's structure tools (park/structure_placement.hpp), in a smaller menu of their own.
//
// Picking out: a drag over the ground marks the tiles it spans, or unmarks them when it starts on a marked
// tile, so several drags make any shape. The panel over the tool row clears the marks or saves the scenery on
// them as a structure, through a save window on the structures folder that asks for its name. Its other two
// buttons place what stands on the marked tiles straight away, as a structure would be: copies, paid for, or the
// items themselves, moved together for nothing and set down once.
//
// Placing: a load window lists the structures, ours and the original game's. The one picked follows the
// pointer as a see-through ghost, centred on the tile pointed at, on the ground there; the turn keys and the
// panel's button turn it a quarter, and Shift raises and sinks it. A click builds every item if it fits and the
// park can pay what they cost together, and the tool stays out for another. A right click or Escape puts it away.
#pragma once

#include "core/types.hpp"
#include "park/object/mesh.hpp"
#include "park/path/clearance.hpp"
#include "park/structure_placement.hpp"
#include "save/model/structure.hpp"
#include "scene/objects.hpp"
#include "scene/save_browser.hpp"
#include "scene/tool_input.hpp"
#include "ui/key_map.hpp"
#include "ui/screens/dialogs/files.hpp"
#include "units/units.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace rct3::scene
{

    namespace park
    {
        struct ParkScene;
    }

    // NOLINTNEXTLINE(clang-analyzer-optin.performance.Padding): one per scene, fields grouped by the tool they serve
    struct StructureTools
    {
        enum class Tool : u8
        {
            None,
            Grab,
            Place,
        };
        Tool tool = Tool::None;
        // Picking out
        std::vector<u8> marks;                   ///< Of every tile of the park, row after row: 1 where marked
        std::optional<save::model::Tile> corner; ///< Of the drag going on, where it began
        std::optional<save::model::Tile> other;  ///< And where it is now
        bool unmarking = false;                  ///< The drag began on a marked tile
        bool marks_changed = false;              ///< The marks shown are not the marks
        // Placing
        std::optional<save::model::Structure> structure; ///< Picked out to save, or being placed
        std::vector<u64> moving;                         ///< Of the items it is, piece by piece, when they are being moved
        rct3::park::ModelTurn turn;
        std::optional<save::model::Tile> pointed_tile;
        i32 ground = 0; ///< The ground's height there
        i32 height = 0; ///< The lowest item's, the ground's unless raised with Shift
        std::optional<glm::vec3> lift_at;
        i32 lift_height = 0;
        std::vector<save::model::PlacedObject> ghost_items;
        rct3::park::StructureProblem problem = rct3::park::StructureProblem::None;
        units::Money cost; ///< Of all the items
        bool affordable = true;
        rct3::park::object::ObjectMesh ghost_mesh;
        std::map<std::string, TrackModels, std::less<>> models;
        rct3::park::path::SolidTiles solids;
        std::optional<usize> solids_of; ///< The scene's object count when worked out
        // The windows that save and load them
        std::optional<ui::screens::dialogs::FileDialogMode> asked; ///< A window to open, until the owner opens it
        SaveBrowser browser;
        usize windows_opened = 0;
    };

    /// Takes out the tool, or puts it away when it is out.
    void toggle_structure_tool(park::ParkScene* scene, StructureTools::Tool tool, const ui::InterfaceAssets* assets);
    void stop_structure_tools(park::ParkScene* scene);
    /// Starts placing the structure in `file`, ours or the original game's; false when it does not read.
    bool start_structure_placing(park::ParkScene* scene, const std::filesystem::path* file, const ui::InterfaceAssets* assets);

    /// Each frame, after the area delete tool: the pointer at `at` (of a view `size`), the buttons and keys held,
    /// the game's `commands`, and the panels.
    void update_structure_tools(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets, ui::Point at, ui::Point size, ToolInput input, std::span<const ui::PlayCommand> commands);

    /// A click on the park: asks for the structure placed to be built. False when no structure is being placed.
    bool structure_tools_click(park::ParkScene* scene);

    void draw_structure_ghost(render::Device* device, const park::ParkScene* scene, glm::mat4 transform, const render::SceneLight* light);

} // namespace rct3::scene
