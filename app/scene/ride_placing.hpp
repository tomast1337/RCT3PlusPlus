// SPDX-License-Identifier: GPL-3.0-or-later
//
// Placing a ride whole (a flat ride) picked in the build lists: its see-through ghost follows the pointer
// over the ground, the turn keys turn it a quarter, and a click places it there if it fits (park/ride/placement.hpp),
// levelling the ground under it and paying its price. Then its entrance and its exit are placed in turn
// round its rim. A right click deletes what is under the pointer and Escape puts the tool away; a ride left
// without an entrance or exit stays built but takes no riders. The ride is fenced round its rim as it is placed, and the fence opens for each door as it
// goes in, beside it; the doors take the fence's colours. The ground under the ride is paved (park/ground/paths.hpp).
//
// A ride placed with both is run by the simulation from the first frame its entrance has a path behind it.
// A tracked ride's entrance or exit, asked for from its window or brought by a design, is placed the same way
// beside its station, walled and paved as a flat ride's; with both, it runs on the track built for it as the
// flat rides do. A new ride of either kind takes its theme's fence.
//
// Scenery picked in the lists is placed the same way, one item a click until the tool is put away (a right click
// there deletes what is under the pointer, as the delete menu's tool does, and leaves the tool out): centred
// on the tile pointed at, in the quarter of it pointed at for quarter-tile items, on the ground or on top of
// the thing pointed at, which is how roofs go onto walls. While Shift is held the item stays on its tile and
// rises and sinks with the pointer; while Ctrl is held it goes at the height of the item placed last, or of the
// item the pointer was on when Ctrl went down. Its price floats over its ghost. An item may not take room another solid item or a path fills,
// nor stand on land the park does not own; in a sandbox it may stand anywhere on the map and through rides, track
// and paths, though not through other scenery (park/scenery_fit.hpp). A drag from where the button went down
// places a run of the item, along its edge for a wall and over the area for others; and while the panel's scatter
// tab is on, holding the button down sprinkles items round the pointer instead (park/scenery_runs.hpp). While the
// tool is out, the undo key takes back what was put down last, a whole run or stroke at once, and refunds it. A round
// panel in the bottom-left corner shows the item alone, slowly turning, with a tab that turns it and, for
// items that take colours, one that paints them; the colours start as the item's own each time it is picked.
// A ride placed whole gets the same panel, as in the game: turning it, its details (its name to type, its tune and
// why it may not stand where it is, open at first), its colours and the levelling tabs; it takes the name, tune and
// colours once placed. It rises with Shift the same way; raised, it and its doors leave the ground under them as it
// is.
//
// A stall is placed as a ride placed whole is, but has no doors and no fence: it serves the tile it faces, and
// a click places one, puts the tool away and opens its window. It sells everything its kind offers, and the
// simulation takes it on once a path runs past the tile it faces.
#pragma once

#include "core/types.hpp"
#include "park/attraction_objects.hpp"
#include "park/build_catalogue.hpp"
#include "park/camera.hpp"
#include "park/moving_meshes.hpp"
#include "park/object/mesh.hpp"
#include "park/path/clearance.hpp"
#include "park/ride/placement.hpp"
#include "park/ride/styles.hpp"
#include "park/scenery_runs.hpp"
#include "random/generator.hpp"
#include "render/device.hpp"
#include "scene/objects.hpp"
#include "scene/tool_input.hpp"
#include "ui/key_map.hpp"
#include "ui/widget.hpp"
#include "units/units.hpp"

#include <cstddef>
#include <map>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::scene
{

    /// The placing panel's round view: a whole turn every ten seconds, looking down a little, near enough for
    /// small items to fill it.
    inline constexpr f32 kPreviewTurn = 2 * std::numbers::pi_v<f32> / 10;
    inline constexpr f32 kPreviewPitch = 0.5f;
    inline constexpr f32 kPreviewClosest = 1.5f;

    namespace park
    {
        struct ParkScene;
    }

    /// How a placed prop is taken up again from its panel: another of its item placed (an eyedropper), or the
    /// prop itself moved.
    enum class Pick : u8
    {
        Copy,
        Move,
    };

    struct RidePlacing
    {
        enum class Step : u8
        {
            Ride,
            Entrance,
            Exit,
            Scenery,
        };
        std::optional<rct3::park::BuildItem> item; ///< Being placed; none while idle
        std::string picture { };                   ///< Of a billboard: the player's picture it shows, as parks name it
        Step step = Step::Ride;
        rct3::park::ModelTurn turn;
        std::optional<rct3::park::ride::RideSite> site;     ///< Pointed at, then where the ride was placed
        std::optional<rct3::park::ride::DoorSpot> door;     ///< The entrance or exit pointed at
        std::optional<rct3::park::ride::DoorSpot> entrance; ///< Placed; of a tracked ride getting a door, its other door
        i32 quadrant = 0;                                   ///< Of the tile, for scenery that takes a quarter of one
        i32 ground = 0;                                     ///< Height of the ground under the site, of scenery or a ride
        bool absolute = false;                              ///< Scenery on a raised path, at the deck's height
        /// While Shift is held: where the pointer met the park when it went down, and the height then.
        struct Lift
        {
            glm::vec3 at { 0.0f };
            i32 height = 0;
        };
        std::optional<Lift> lift;
        /// The height scenery goes at while Ctrl is held: that of the item placed last, or of the one the pointer was
        /// on when Ctrl went down.
        std::optional<i32> held_height;
        bool control = false; ///< Ctrl was down last frame
        rct3::park::ride::SiteProblem problem = rct3::park::ride::SiteProblem::None;
        bool affordable = true;
        rct3::park::ride::Flatten flatten = rct3::park::ride::Flatten::Off; ///< How a ride's ground is levelled, as the panel's tabs set it
        rct3::park::ground::GroundCuts levelling;                           ///< The ground levelled under the ride pointed at, when it may be
        units::Money levelling_cost;
        rct3::park::AttractionRef placed { }; ///< Once placed
        rct3::park::object::ObjectMesh ghost_mesh;
        std::array<i32, 3> colours { }; ///< Of the scenery or ride: its own when picked, then those the player paints
        /// Of a ride placed whole: the name typed in its panel, at first the one it would get, and the tune picked
        /// there (0 none, else one past its place in the install's music). The ride takes them, and the colours,
        /// once placed.
        std::u16string title;
        usize tune = 0;
        /// Of a prop copied or picked up: its colours, which the scenery takes in place of its item's own
        std::optional<std::array<i32, 3>> picked_colours;
        /// The prop picked up to move, which stands where it was until it is set down elsewhere, at no cost
        std::optional<save::model::PlacedObjectIndex> moving;
        /// A drag of scenery going on: the item where the button went down, and those of the run it spans now that fit
        struct Drag
        {
            save::model::PlacedObject first;
            std::vector<save::model::PlacedObject> fitting;
        };
        std::optional<Drag> drag;
        bool held = false;                                      ///< The button was down last frame
        rct3::park::Scatter scatter = rct3::park::Scatter::Off; ///< As the placing panel's scatter tab sets it
        std::vector<glm::vec2> scattered;                       ///< Where the scatter stroke going on put items, in tiles
        std::optional<random::RandomState> scatter_stream;      ///< Started from the park's seed at the first scatter
        /// Scenery put down at once (by a click, a run or a scatter stroke) and what each item of it cost
        struct Placed
        {
            std::vector<u64> ids;
        };
        std::vector<Placed> placed_scenery;          ///< Newest last, for the undo key to take back
        std::optional<usize> stroke_from;            ///< Where in placed_scenery the press going on began
        std::string panel_item;                      ///< The scenery the placing panel is set up for
        std::string panel_shown;                     ///< The scenery the panel shows: the one picked, or the one pointed at in its list
        std::string panel_shown_overlay;             ///< And its overlay
        bool expose = false;                         ///< The panel's first tab was pressed, to open the list of the item again
        rct3::park::object::ObjectMesh preview_mesh; ///< The scenery alone, for the panel's round view
        /// Of scenery with bones, the same a piece per bone, moved as it moves; preview_bones gives each piece's bone.
        rct3::park::MovingMeshes preview_moving;
        std::vector<i32> preview_bones;
        rct3::park::ParkCamera preview_camera;
        render::TextureHandle preview_target;
        u32 preview_pixels = 0;
        std::map<std::string, TrackModels, std::less<>> models;
        rct3::park::path::SolidTiles solids;
        rct3::park::path::SolidTiles scenery_room;                               ///< The part of the solids scenery may not share, by the park's rules
        rct3::park::ground::GroundHolds holds;                                   ///< What keeps the ground still, worked out with the solids
        std::optional<usize> solids_of;                                          ///< The scene's object count when worked out
        std::vector<save::model::RideIndex> unjoined;                            ///< Rides placed here that the simulation does not run yet
        std::vector<save::model::StallIndex> unjoined_stalls;                    ///< The same of the stalls placed here
        std::vector<std::pair<save::model::RideIndex, u32>> unjoined_facilities; ///< The same of the facilities placed here, with their kinds
        /// Every show trick the game names, read from its main file when the first show ride is placed.
        std::optional<std::vector<std::string>> trick_names;
        /// Of a tracked ride getting a door: its station pieces, which the door stands beside
        std::vector<save::model::TrackPiece> stations;
        /// Of those, a base standing on ground of its own (a tower's): the ground it covers, which the door goes round
        std::optional<rct3::park::ride::RideSite> base;
    };

    /// The point of the ground under `at`, in a view of `size`, in tile units: column and row with fractions.
    [[nodiscard]] std::optional<glm::vec2> ground_spot(const park::ParkScene* scene, ui::Point at, ui::Point size);
    /// The highest id the park's objects, rides and stalls use; a new one takes the next.
    [[nodiscard]] u64 last_id(const park::ParkScene* scene);
    /// The tile of the ground under `at`, in a view of `size`.
    [[nodiscard]] std::optional<save::model::Tile> ground_tile(const park::ParkScene* scene, ui::Point at, ui::Point size);

    /// The height of something raised or sunk with Shift, the pointer's ray now being `ray`: its `height` when
    /// Shift went down with the pointer meeting the park at `at`, moved as far as the ray has moved up or down an
    /// upright plane through `at`, square to the view. Nothing while the view looks straight down.
    [[nodiscard]] std::optional<i32> lifted_height(const rct3::park::Ray* ray, glm::vec3 at, i32 height);

    /// Starts placing `item`, in place of anything being placed before. Items other than rides placed
    /// whole, stalls and scenery are left alone; false for those.
    bool start_ride_placing(park::ParkScene* scene, const rct3::park::BuildItem* item);

    /// Starts placing the entrance, or the `exit`, of the ride `ride` as `item` (the ride's) has it: of a tracked
    /// ride beside its `stations`, of a placed flat ride (no stations) round its ground; one placed before moves.
    /// False without stations on a tracked ride or a door in the item.
    bool start_door_placing(park::ParkScene* scene, save::model::RideIndex ride, const rct3::park::BuildItem* item, std::vector<save::model::TrackPiece> stations, bool exit);
    /// Draws again what the actions applied changed of the park's looks (simulation::actions::Changed), and empties
    /// those lists.
    void show_changed_looks(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets);
    /// Draws again the scenery the actions applied put down, moved or took away (simulation::actions::Changed), with
    /// the walls paths do not join across, carries the placing tool on (its undo, a moved prop's end) and empties
    /// those lists.
    void show_changed_scenery(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets);
    /// Draws again what the actions applied built (simulation::actions::Changed): attractions set down, with their
    /// fences, and the doors placed for them; carries the placing tool on to a ride's doors, or puts it away and
    /// opens the attraction's window; and empties those lists.
    void show_changed_attractions(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets);
    /// Has the simulation run the rides placed here whose entrances now have a path behind them, and the stalls and
    /// facilities placed here that now face one. Done as the park's actions apply, on the tick they apply at.
    void join_placed_rides(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets);

    /// The scenery of the build lists that `object` was placed from; none until the lists are read, or when they hold
    /// no such item.
    [[nodiscard]] std::optional<const rct3::park::BuildItem&> listed_scenery(const park::ParkScene* scene, const save::model::PlacedObject* object);

    /// Starts placing another of the prop `index`'s item, turned as the prop is and in its colours; or, to
    /// `Pick::Move`, the prop itself, which leaves where it stood once set down. False when the build lists hold no
    /// such scenery.
    bool start_picked_placing(park::ParkScene* scene, save::model::PlacedObjectIndex index, Pick pick);

    void stop_ride_placing(park::ParkScene* scene);

    [[nodiscard]] bool ride_placing(const park::ParkScene* scene);

    /// Each frame: follows the pointer at `at` (of a view `size`, not over the interface), the game's
    /// `commands` and the placing panel, and has the simulation take on the rides placed here as their entrances
    /// join the paths. Shift held raises and lowers scenery.
    void update_ride_placing(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets, ui::Point at, ui::Point size, ToolInput input, std::span<const ui::PlayCommand> commands);

    /// A click on the park while placing: places what the ghost shows. False when not placing.
    bool ride_placing_click(const render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets);

    /// The arrow a stall being placed shows on the side it serves from (see park/build_arrows.hpp); empty while
    /// no stall's ghost shows.
    [[nodiscard]] rct3::park::TerrainMesh stall_arrow(const park::ParkScene* scene);

    void draw_ride_placing_ghost(render::Device* device, const park::ParkScene* scene, glm::mat4 transform, const render::SceneLight* light);

} // namespace rct3::scene
