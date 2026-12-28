// SPDX-License-Identifier: GPL-3.0-or-later
//
// The land menu's tools that work on the ground itself.
//
// Shape ground and paint ground open the land panel (ui/screens/build/land.hpp) in the bottom-left corner.
// Shaping's tabs hold the tile tools and the smoothing, raising and lowering brushes.
//
// Tile tools: press on the ground and move the pointer up or down to move it: the ground follows the pointer, up
// and down an upright plane through the point pressed, so it stays under it at any distance;
// seen from steeply overhead it moves less than the pointer (park/tile_shaping.hpp). The tools stand in pairs: the first of each works on the one
// tile under the pointer, where the pointer's place in it picks the whole tile, an edge or a corner; the second
// on a square of tiles as wide as the brush. The pairs, in order: snap to the heights of the tiles round, move freely,
// move in whole units. Only the tiles' own corners move, so cliffs open at their sides. A tile is only shaped
// on land the park owns outright, and only as far as what stands on it lets it (park/ground/holds.hpp); a tile
// refused keeps its corners for the rest of the stroke. Scenery standing on the ground moves with it. A lake on
// ground that moves settles on it (see Water below); a waterfall beside it goes.
//
// Raising and lowering, a tab each: ridge, mountain, mesa and hill raise; canyon, trough and crater lower. Dragged: press on the ground and move the pointer up to raise a ridge, mountain, mesa or
// hill there, or down to sink a canyon, trough or crater: once past a short dead zone the ground moves evenly
// with the pointer (park/ground/shapes.hpp). Moved the other way, each makes its shape upside down: a mountain dragged down digs
// a pit, a crater dragged up builds a mound. The shape reaches as far as the brush's radius from where the pointer pressed;
// a ridge and a canyon run the way the pointer was going over the ground before it pressed (across the view
// when it had not moved), and the rugged shapes come out rough. Ground the park does not own outright or that what stands on it holds stays;
// a cliff under the brush moves with the ground and keeps its height. Each unit a tile's corner moves is paid for, once.
// Sprayed, a raising brush only raises and a lowering one only lowers, under the pointer as it moves.
//
// The mode tab sets how the raising, lowering and smoothing brushes are worked, for all of them at once:
//   - Drag: press and move the pointer up or down; the ground under the brush goes with
//     it, both ways, and comes back when the pointer does. Good for fine work.
//   - Spray (as the panel opens): hold the button and the ground under the pointer goes one way, a little every moment, at the
//     spray speed set by the tab's number (1 to 9); moving the pointer while holding leaves a trail. Good for
//     big changes.
//
// Smoothing (park/ground/smoothing.hpp) is strongest at the brush's middle and falls off to its edge. Sprayed,
// it works the ground under the pointer for as long as the button is held; dragged, it works the ground round
// where the pointer pressed further the further the pointer is dragged, either way. Its tools by their place in the tab: average, level to
// the height under the pointer as it moves, level to the height where the stroke began, level to that height's
// whole unit (a flat pad for rides and scenery), join the tiles' edges, and square them. The game's data also holds pictures for roughening and a second whole-unit
// level, but they are not usable (one picture is malformed, the other repeats a third), so those are left out.
// The ground moved is paid for as it goes.
//
// Paint ground: the panel's surface tab shows the land surfaces the game's terrain files list, each by its
// own picture. Pressing the ground and moving over it paints the tile under the pointer and those with
// a corner within the brush's radius (park/ground/brush.hpp), with the surface chosen, on land the park owns
// outright. The cliff tab paints the faces of the cliffs on the tiles under the brush
// the same way, with the cliff faces the terrain files list. Closing the panel puts the tool away.
//
// Water: a click on the ground pours a lake up to the height clicked, rounded up to a whole unit, so clicking
// higher up a bank fills it deeper; it spreads over every tile it can reach below that (park/water/fill.hpp)
// and takes in the lakes it meets. A click on a lake takes it away, with its waterfalls. Shaping the ground
// under or beside a lake leaves it what the new ground holds: risen tiles dry, dug ones flood, a bank cut open
// lowers it a whole unit at a time, and it goes only when no level holds. Water only goes on land
// the park owns outright without paths on the ground, and never under a higher lake; a message says when it
// cannot. Water is free.
//
// Waterfalls: click one lake, then another; water pours from the higher over its nearest straight edge into the
// lower (park/waterfall_making.hpp), or a message says why it cannot. A right click on a waterfall deletes it;
// anywhere else it puts the tool away.
//
// While a tool is out, marks on the ground show what it would work on: a ring as wide as the brush (and the tiles
// it would paint), the tile being poured on, the tiles to buy, or the one tile, edge or corner a tile tool
// picks. The brush is a radius in world units round the point under the pointer, 1 to 64, set by the number
// on the panel's disc and shared by shaping, smoothing and painting.
//
// Buying land: the park window's buy land and buy rights buttons open the panel with a tab of the two. Pressing
// the ground and moving over it buys the tiles on sale under the brush's square (park/land_buying.hpp), each
// paid for, and a message says when money ran short. The park's fence and where its staff may walk follow.
//
// Painting is free too; shaping is paid for as it goes, the stroke's cost shown as one sum that grows. A
// dragged brush short of cash goes as far as the cash pays for. A right click or Escape puts either tool away.
//
// A shaping stroke rumbles from press to release, softly while the ground stays still and loudest as it moves.
#pragma once

#include "core/types.hpp"
#include "park/camera.hpp"
#include "park/ground/brush.hpp"
#include "park/ground/holds.hpp"
#include "park/ground/shapes.hpp"
#include "park/ground/smoothing.hpp"
#include "park/ground/textures.hpp"
#include "park/land_buying.hpp"
#include "park/tile_shaping.hpp"
#include "render/device.hpp"
#include "scene/tool_input.hpp"
#include "simulation/actions/world.hpp"
#include "ui/widget.hpp"
#include "units/units.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <unordered_set>
#include <utility>
#include <vector>

namespace rct3::ui
{
    struct InterfaceAssets;
}

namespace rct3::scene
{

    namespace park
    {
        struct ParkScene;
    }

    // NOLINTNEXTLINE(clang-analyzer-optin.performance.Padding): one per scene, fields grouped by the tool they serve
    struct LandTools
    {
        enum class Tool : u8
        {
            None,
            Shape,
            Paint,
            Water,
            Waterfall,
            Buy,
        };
        Tool tool = Tool::None;
        std::optional<save::model::Tile> tile;                   ///< Being shaped, or last painted, while the button is held
        f32 press_y = 0;                                         ///< Of a brush stroke, on the view
        glm::vec3 press_at { 0 };                                ///< Of a tile tool's stroke: the point of the ground pressed on
        rct3::park::ParkCamera press_camera;                     ///< The view as the stroke began
        f32 press_height = 0;                                    ///< What the pointer read there as the stroke began
        usize tile_tool = 0;                                     ///< The tile tool chosen, by its place in its tab
        rct3::park::TileStroke stroke;                           ///< Of a tile tool
        std::vector<glm::vec3> marked;                           ///< Where the marks on the ground were made, to make them again only on a change
        rct3::park::ground::GroundHolds holds;                   ///< Gathered as a stroke starts
        std::unordered_set<u32> refused;                         ///< Tiles the stroke may not move, as GroundHolds keys them
        std::vector<rct3::park::ground::GroundSurface> surfaces; ///< Read once, as the paint tool opens or the enclosures are first weighed
        bool surfaces_read = false;
        usize surface = 0;                                          ///< Chosen, of `surfaces`
        std::vector<rct3::park::ground::GroundSurface> cliffs;      ///< The cliff faces, read with the surfaces
        std::optional<usize> cliff;                                 ///< Chosen, of `cliffs`, in place of a surface
        i32 brush = rct3::park::ground::kDefaultBrush;              ///< The brushes' radius, in world units
        std::optional<rct3::park::ground::GroundShape> shape;       ///< The raising or lowering brush chosen; none for the tile tool
        rct3::park::ground::GroundBefore before;                    ///< The ground as a brush stroke found it
        glm::vec2 middle { 0 };                                     ///< Of a brush stroke, in tile units
        glm::vec2 along { 1, 0 };                                   ///< Of a ridge or a canyon: the way it runs
        std::optional<glm::vec2> travel;                            ///< The way the pointer last went over the ground, in tile units
        std::optional<std::pair<glm::vec2, glm::vec2>> travel_from; ///< Where that was last read: on the view, and on the ground
        f32 amount = 0;                                             ///< Of the brush stroke so far, in height units
        std::optional<save::model::TerrainGrid> start;              ///< The ground as the stroke found it
        u64 strokes = 0;                                            ///< Begun, each step of one asked under its count
        simulation::actions::GroundStroke shaping;                  ///< The ground and water as the stroke the actions apply found them
        std::optional<glm::vec3> cost_at;                           ///< Where the stroke's cost is shown, once it has paid
        bool spray = true;                                          ///< The brushes spray while held, rather than follow a drag
        i32 spray_speed = rct3::park::ground::kDefaultSpray;
        std::optional<usize> smoothing;                    ///< The smoothing brush chosen, by its place in its tab
        f32 target = 0;                                    ///< Of a levelling stroke
        u64 passes = 0;                                    ///< Of smoothing, the seed of each pass
        std::optional<usize> upper_lake;                   ///< Of a waterfall: the lake picked first, of the park's water
        save::model::Tile upper_tile;                      ///< Where it was picked
        std::optional<save::model::Tile> lake_asked;       ///< A tile of the lake the player was asked whether to remove, waterfalls and all
        std::vector<save::model::WorldPoint3> falls_asked; ///< Where the waterfalls pour from that the player was asked whether to remove, to raise a lake
        rct3::park::LandBuy buying = rct3::park::LandBuy::Land;
        std::optional<f32> rumble; ///< While a shaping stroke goes: how loud its ground is heard moving, 0..1
    };

    /// Picks `tool` from the land menu, or puts it away when it is already out.
    void toggle_land_tool(park::ParkScene* scene, LandTools::Tool tool, const ui::InterfaceAssets* assets);
    /// Takes out the tool that buys `what` of the land on sale, opening the panel on it.
    void buy_land_tool(park::ParkScene* scene, rct3::park::LandBuy what, const ui::InterfaceAssets* assets);
    void stop_land_tools(park::ParkScene* scene);

    /// Reads the land surfaces and cliff faces of the game's terrain files into `l`, once.
    void read_ground_surfaces(LandTools* l, const ui::InterfaceAssets* assets);

    /// The fence round the park's land built again, and the staff kept to that land, after it changed.
    void land_owned_changed(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets);

    /// Takes the lake holding `tile` away, its waterfalls with it, putting back the ground they cut.
    void remove_lake(park::ParkScene* scene, save::model::Tile tile);

    /// Takes away the waterfalls pouring from `tops`, putting back the ground they cut.
    void remove_falls(park::ParkScene* scene, std::span<const save::model::WorldPoint3> tops);
    [[nodiscard]] bool land_tool(const park::ParkScene* scene);

    /// A right click at `at` (of a view `size`) with the waterfall tool out: deletes the waterfall there; whether
    /// there was one.
    bool delete_waterfall(park::ParkScene* scene, ui::Point at, ui::Point size);

    /// Shows the ground and water the actions changed (simulation::actions::Changed::ground) as they are now, with
    /// what each cost floating up.
    void show_changed_ground(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets);

    /// Each frame: follows the pointer at `at` (of a view `size`, not over the interface) while the left
    /// button is down.
    void update_land_tools(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets, ui::Point at, ui::Point size, ToolInput input, units::Seconds elapsed);

} // namespace rct3::scene
