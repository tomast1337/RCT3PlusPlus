// SPDX-License-Identifier: GPL-3.0-or-later
//
// A park played: its ground drawn in 3D under a camera the player moves, and the interface over it. For now
// it shows the ground, water, paths and queues with their supports and railings, and the placed objects of
// a park file, the land round it, the mountains on the horizon and the sky and, for a tutorial park, the
// window that leads through the tutorial. Leaving the tutorial asks first; the owner then goes back to the
// front end.
//
// The camera moves as the control mode option says. In the normal mode the right button drags the ground
// along, the middle button (or both) turns and tilts, the wheel zooms, and the keys the player bound to the
// game's camera commands do the same from the keyboard. The isometric mode looks down from one of the map's
// four diagonals at a fixed tilt, and right with left (or the turn keys) turns it a quarter at a time. Free
// look flies the eye about: the right button looks round, the middle button and the keys fly it. The
// advanced mode turns round the point a drag starts on and shares the buttons out as the camera controls
// option picks. With
// the option on, the pointer at an edge of the screen slides the view that way. Nothing moves
// the camera while the pointer is over a window. A click on an attraction opens the
// round panel that tells about it; a click on open water starts a ripple there. The Files menu's options and
// about items are left for the owner to open (scene/park/files_menu.hpp).
//
// The scene borrows the interface's skins, strings and fonts from the front end, which must outlive it.
#pragma once

#include "config/game/options.hpp"
#include "core/job_thread.hpp"
#include "core/types.hpp"
#include "ovl/texture/image.hpp"
#include "park/attraction_objects.hpp"
#include "park/bone_poses.hpp"
#include "park/camera.hpp"
#include "park/camera_path.hpp"
#include "park/car_splashes.hpp"
#include "park/moving_meshes.hpp"
#include "park/object/chunks.hpp"
#include "park/object/mesh.hpp"
#include "park/object/pick.hpp"
#include "park/person/mesh.hpp"
#include "park/person/outfit.hpp"
#include "park/pools/pools.hpp"
#include "park/ride/cars.hpp"
#include "park/sky/mesh.hpp"
#include "park/terrain_mesh.hpp"
#include "park/track/course.hpp"
#include "park/track/rules.hpp"
#include "park/water/jet.hpp"
#include "park/weather_look.hpp"
#include "physics/racer.hpp"
#include "random/generator.hpp"
#include "render/device.hpp"
#include "save/model/park.hpp"
#include "save/model/people.hpp"
#include "save/model/rides.hpp"
#include "save/model/tutorial.hpp"
#include "scene/advert_boards.hpp"
#include "scene/build_menus.hpp"
#include "scene/land_tools.hpp"
#include "scene/led_signs.hpp"
#include "scene/park/camera_recorder.hpp"
#include "scene/park/deleting.hpp"
#include "scene/park/developer_editor.hpp"
#include "scene/park/fireworks.hpp"
#include "scene/park/footpaths.hpp"
#include "scene/park/glow.hpp"
#include "scene/park/holding.hpp"
#include "scene/park/lens.hpp"
#include "scene/park/map_view.hpp"
#include "scene/park/mixmaster.hpp"
#include "scene/park/occlusion.hpp"
#include "scene/park/particles.hpp"
#include "scene/park/rain.hpp"
#include "scene/park/supports.hpp"
#include "scene/park/view.hpp"
#include "scene/park/water.hpp"
#include "scene/park/waterfalls.hpp"
#include "scene/picture_browsing.hpp"
#include "scene/ride_looks.hpp"
#include "scene/ride_placing.hpp"
#include "scene/save_browser.hpp"
#include "scene/structure_tools.hpp"
#include "scene/track/building.hpp"
#include "scene/wild_birds.hpp"
#include "scene/zoo_animals.hpp"
#include "simulation/actions/queue.hpp"
#include "simulation/animal_care.hpp"
#include "simulation/animal_looks.hpp"
#include "simulation/boat.hpp"
#include "simulation/components.hpp"
#include "simulation/day_clock.hpp"
#include "simulation/objectives.hpp"
#include "simulation/park/finance.hpp"
#include "simulation/park/graphs.hpp"
#include "simulation/park/state.hpp"
#include "simulation/research.hpp"
#include "simulation/rides.hpp"
#include "simulation/sim_world.hpp"
#include "simulation/swimming.hpp"
#include "ui/desktop.hpp"
#include "ui/draw_list.hpp"
#include "ui/interface_assets.hpp"
#include "ui/key_map.hpp"
#include "ui/layout.hpp"
#include "ui/park_cursor.hpp"
#include "ui/screens/info/animal.hpp"
#include "ui/screens/info/attraction.hpp"
#include "ui/screens/info/party.hpp"
#include "ui/screens/info/person.hpp"
#include "ui/screens/info/scenery.hpp"
#include "ui/screens/management/pages.hpp"
#include "ui/screens/options/session.hpp"
#include "ui/screens/park_view/tool_menus.hpp"
#include "ui/screens/park_view/tool_row.hpp"
#include "ui/screens/park_view/top_bar.hpp"
#include "ui/ui_textures.hpp"
#include "units/units.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <numbers>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace rct3::scene::park
{

    /// The mouse buttons holding a drag of the camera.
    enum class DragButtons : u8
    {
        None,
        Right,
        Both, ///< Right and left
        Middle,
    };

    /// What the view looks out from on a flat ride.
    enum class FlatEye : u8
    {
        Seat,  ///< A rider's seat
        Fixed, ///< One of the ride's own fixed cameras
    };

    /// How AnimalCam looks at its animal, in the order its type button goes round them.
    enum class AnimalEye : u8
    {
        Follow,  ///< From behind and over it, turning as it turns
        Static,  ///< From a fixed spot near it, turning to keep it in view
        Head,    ///< From its head, looking where it looks
        DartCam, ///< From a helicopter circling an escaped animal, aiming tranquiliser darts at it
    };

    /// How the view rides along with the racer, in the order the camera buttons go round them.
    enum class RacerEye : u8
    {
        Chase,     ///< From behind and a little over it, turning as it turns
        ChaseHigh, ///< From behind and higher, looking down on it
        ChaseFar,  ///< From farther behind and higher still
        Seat,      ///< From its driver's seat
    };
    inline constexpr usize kRacerEyes = 4;

    /// The racer's models and its shape from them.
    struct RacerLooks
    {
        rct3::park::object::ObjectModel hull;
        rct3::park::object::ObjectModel wheel;
        physics::RacerShape shape;
        /// How each wheel's model is turned to sit in the hull's, in RacerShape's order: by the hull's point for it.
        std::array<glm::mat4, 4> wheel_turns { };
    };

    /// The DartCam's sights, chosen to match the original's feel: how far across the view takes in at their widest
    /// and narrowest, how long they take to narrow fully while held, and the farthest the pointer aims them off the
    /// animal, either way.
    inline constexpr f32 kDartCamWide = std::numbers::pi_v<f32> / 4;
    inline constexpr f32 kDartCamNarrow = std::numbers::pi_v<f32> / 16;
    inline constexpr units::Seconds kDartCamZooming { 0.375f };
    inline constexpr units::Radians kDartCamAim { 0.35f };
    /// A tranquiliser dart flies off this fast, falls this much a second, and is gone this long after if it hits
    /// nothing.
    inline constexpr units::Pace kDartSpeed { 100 };
    inline constexpr f32 kDartFall = 2;
    inline constexpr units::Seconds kDartLife { 10 };

    /// A dart fired from the DartCam, in flight.
    struct Dart
    {
        glm::vec3 at { 0.0f };
        glm::vec3 velocity { 0.0f }; ///< World units a second
        units::Seconds left { };     ///< Till it is gone, hitting nothing
    };

    /// The pointer and the keys that act for as long as they are held, in framebuffer pixels.
    struct ParkInput
    {
        ui::PointerState pointer;
        bool right = false;
        bool middle = false;
        bool shift = false;   ///< Either Shift key held down
        bool control = false; ///< Either Control key held down
        bool left_key = false;
        bool right_key = false;
        bool up_key = false;
        bool down_key = false;
        bool zoom_in_key = false;
        bool zoom_out_key = false;
        bool turn_left_key = false;
        bool turn_right_key = false;
        bool tilt_up_key = false;
        bool tilt_down_key = false;
        bool righting_key = false;             ///< Space: a racer turned over rolls back onto its wheels while it is held
        bool in_window = false;                ///< The pointer is over the focused window, so it may push at its edges
        std::vector<ui::PlayCommand> commands; ///< The game's commands bound to the keys pressed
    };

    /// The object buffers are built again at most this often while the view moves.
    inline constexpr units::Seconds kObjectRebuildInterval { 0.25f };
    /// The eye moves this far before the objects' levels are planned again. Chosen by eye: far below the steps
    /// between levels, so no level shows late, and a still view plans nothing.
    inline constexpr units::Distance kPlanEyeStep { 0.5f };
    /// Of a frame, spent at most putting newly built chunks of objects in their buffers (at least one a frame).
    /// Chosen by eye: a pan's chunks show within a few frames without a frame standing out.
    inline constexpr units::Seconds kChunksShownBudget { 0.002f };
    inline constexpr i32 kVandalismPenalty = 10;                  ///< Of the rating for each thing broken.
    inline constexpr i32 kLitterWarning = 20;                     ///< Old pieces of litter that make the player be told.
    inline constexpr units::Seconds kStillBrokenReminder { 300 }; ///< In game time, a ride stays broken between reminders.
    inline constexpr f32 kLowReliability = 0.4f;                  ///< Under it the player is told once, and again after it climbs back.

    /// A ride the player has been told is broken down.
    /// How a guest's food or drink looks in their hand: as handed over, and as the empty left once it is gone;
    /// either missing when its shape is.
    struct CarriedLook
    {
        std::optional<rct3::park::object::ObjectModel> full;
        std::optional<rct3::park::object::ObjectModel> empty;
    };

    struct BrokenRide
    {
        entt::entity ride = entt::null;
        units::Seconds unrepaired { }; ///< In game time, since the player was last told
    };
    inline constexpr units::Seconds kLivePageInterval { 1.0f }; ///< Between showings of a page that follows the running park

    /// Behind the ground when the sky cannot be read.
    inline constexpr render::Color kParkSky = render::hex("#8cb3d9");
    /// How far the sky is drawn from the eye: inside the camera's far limit.
    inline constexpr f32 kSkyRadius = rct3::park::kFar * 0.9f;

    /// Between posing the riders again; their cars carry them every frame between.
    inline constexpr units::Seconds kRidersRebuildInterval { 1.0f / 15.0f };

    /// What stands still in the park drawn from the sun into a shadow map, kept while the view and the park stay.
    struct ShadowDrawing
    {
        render::TextureHandle still;  ///< For its depth
        std::array<f32, 20> view { }; ///< How it was drawn, a row of render::SceneLight::shadow_view
        glm::vec3 sun { 0.0f, 1.0f, 0.0f };
        glm::mat4 drawn { 0.0f }; ///< The view it was last drawn from; 0 when not drawn yet
        u32 changes = 0;          ///< ParkScene::still_changes when drawn
    };

    /// Objects' shapes and billboards at some levels.
    struct ObjectShapes
    {
        rct3::park::object::ObjectMesh mesh;
        rct3::park::object::Billboards billboards;
    };

    /// One chunk's objects built for new levels: those drawn at one level apart from those crossing between two,
    /// at each.
    struct ChunkShapes
    {
        usize chunk = 0; ///< In ParkScene::object_chunks
        ObjectShapes steady;
        ObjectShapes finer;
        ObjectShapes coarser;
        rct3::park::object::ShapeBox box;
    };

    /// The objects' meshes for new levels, built away from the frame, for the chunks whose levels changed.
    struct ObjectBuild
    {
        rct3::park::object::LevelPlan plan;
        usize chunk_count = 0;
        /// Every chunk was built, for other objects than those shown: shown all at once, so no chunk shows an
        /// object that is gone, or one twice beside ParkScene::fresh_objects.
        bool whole = false;
        std::vector<ChunkShapes> chunks;
    };

    /// A vertex of an object crossing between two levels: as GroundVertex, then its object's anchor and the
    /// distances its band starts and ends at, and its side (render::Shader::LitCrossing).
    struct CrossingVertex
    {
        rct3::park::GroundVertex ground;
        glm::vec4 band { 0.0f };
        glm::vec2 side { 0.0f };
    };

    /// A mesh built for the frame, copied into the frame's memory once and drawn from there by every pass.
    struct FrameUpload
    {
        const rct3::park::object::ObjectMesh* mesh = nullptr;
        render::BufferSlice vertices { };
        render::BufferSlice indices { };
        std::optional<usize> first_texture { }; ///< Where its batches' pictures start in FrameUploads::textures, once looked up
    };

    /// The meshes copied for the frame so far, and their batches' pictures, looked up once a frame however many
    /// passes draw them.
    struct FrameUploads
    {
        std::vector<FrameUpload> meshes { };
        std::vector<render::TextureHandle> textures { };
    };

    /// The enclosure list's fence tool out (scene/enclosure_tools.hpp): a drag marks tiles into an enclosure, or
    /// with the delete tool out of one. Or an animal from the animal list, put down where the button goes up.
    struct EnclosureTool
    {
        std::optional<rct3::park::BuildItem> item; ///< The fence, delete tool or animal picked; none while put away
        std::optional<save::model::Tile> corner;   ///< Of the area marked, where the drag began
        std::optional<save::model::Tile> other;    ///< And the opposite corner, where it is now
        std::optional<std::array<i32, 4>> drawn;   ///< Columns and rows the marks show now
        std::vector<bool> kept { };                ///< Tiles the drag may not take in or out, row by row; filled as it begins
        /// What letting go would do: the enclosures it would leave, and what that costs (below 0 when the fence
        /// taken down pays back more than any put up), for the columns and rows marked.
        struct Marked
        {
            std::array<i32, 4> area { };
            save::model::EnclosureMap enclosures { };
            units::Money cost;
        };
        std::optional<Marked> marked { };
    };

    /// The pool list's tool out (scene/pool_tools.hpp): a drag lays squares of a pool, or takes them up; a
    /// click puts an extra in.
    struct PoolTool
    {
        std::optional<rct3::park::BuildItem> item;                                ///< The tool picked; none while put away
        std::optional<save::model::Tile> corner;                                  ///< Of the area marked, where the drag began
        std::optional<save::model::Tile> other;                                   ///< And the opposite corner, where it is now
        std::optional<std::array<i32, 4>> drawn;                                  ///< Columns and rows the marks show now
        std::optional<i32> drawn_look;                                            ///< And how: the part of the tile marked, and the colour
        std::optional<i32> height;                                                ///< Of the surface, when the pool panel does not snap it to the ground
        bool grid = false;                                                        ///< The pool panel's grid switch, as last seen
        rct3::park::pools::PoolEdge edge = rct3::park::pools::PoolEdge::Straight; ///< The pool panel's edge setting, for the squares laid
        /// The squares worked on now, from where the drag began to where it is, or the square under the pointer.
        std::optional<std::pair<save::model::Tile, save::model::Tile>> working;
        units::Money cost; ///< Of the work, below zero for money back
        bool ok = false;   ///< Whether the work may be done
        /// The work's pieces, drawn see-through from a copy of the pools: the park changes only once it is let go.
        rct3::park::object::ObjectMesh work;
        rct3::park::Side side { };                  ///< Of an extra, changing room or high diving board, as the turn keys turn it
        std::optional<f32> press_y;                 ///< Where on the screen the drag began
        i32 board = rct3::park::pools::kBoardLevel; ///< A high diving board's or a staircase's height, from the drag
        i32 worked_board = 0;                       ///< And the turn and height of the work shown
        rct3::park::Side worked_side { };
        /// While Shift is held: where the pointer was when it went down, in tiles, and the surface there then
        struct Lift
        {
            glm::vec2 spot { 0.0f };
            i32 surface = 0;
        };
        std::optional<Lift> lift;
        std::optional<i32> lifted;        ///< The surface Shift raised or lowered the squares to, or the deck of the slide platform a path starts beside, until let go
        std::optional<i32> worked_lifted; ///< And the one of the work shown
        bool faces = true;                ///< The work shown is no high diving board facing away from the water
        /// The extra, changing room or next pool path piece where it would go, drawn see-through, and whether it may go there.
        std::optional<save::model::PlacedObject> ghost_of;
        bool ghost_ok = false;
        rct3::park::object::ObjectMesh ghost;
        rct3::park::TerrainMesh arrow; ///< Over the paths page's next piece, the way its trail goes on
        /// The extra or changing room alone, for the pool panel's disc, and the view of it there.
        std::string preview_of;
        rct3::park::object::ObjectMesh preview;
        rct3::park::ParkCamera preview_camera;
        render::TextureHandle preview_target;
        u32 preview_pixels = 0;
        rct3::park::FootpathBuilder trail; ///< The paths page's: the heading, the slope and the pool paths laid along it
    };

    /// By batch, its picture and relief map, looked up by name once rather than at each draw, and again when the
    /// scene's pictures change.
    struct BatchTextures
    {
        std::vector<std::array<render::TextureHandle, 2>> handles;
        u32 of = 0; ///< ParkScene::texture_changes when looked up
    };

    /// Objects' shapes in buffers for drawing, and their billboards, turned whenever the eye moves. For crossing
    /// objects, the buffers hold CrossingVertex, and `bands` each billboard corner's band and side.
    struct ShownObjects
    {
        std::vector<rct3::park::object::ObjectBatch> batches;
        render::BufferHandle vertices;
        render::BufferHandle indices;
        rct3::park::object::Billboards billboards;
        std::vector<std::pair<glm::vec4, glm::vec2>> bands;
        BatchTextures textures; ///< By batch
    };

    /// The objects standing in one chunk of the map (rct3::park::object::ChunkGrid, kGroundChunk tiles square),
    /// in buffers of their own, and the box round them.
    struct ObjectChunk
    {
        ShownObjects steady;  ///< Objects drawn at one level
        ShownObjects finer;   ///< Those crossing between two, at the finer
        ShownObjects coarser; ///< The same at the coarser
        rct3::park::object::ShapeBox box;
    };

    /// Each of an ObjectChunk's sets, steady, finer and coarser.
    inline constexpr std::array<ShownObjects ObjectChunk::*, 3> kChunkSets { &ObjectChunk::steady, &ObjectChunk::finer, &ObjectChunk::coarser };

    /// What the object builds read that changes only with the objects and the rides' track, kept between builds.
    struct ObjectInputs
    {
        rct3::park::object::Chains chains;
        rct3::park::object::FlowFades fades;
        std::vector<usize> apart;              ///< Drawn apart, moving, and the twins the save keeps of them, which would stand still
        usize boned = 0;                       ///< ParkScene::boned_rides when gathered: more move once a ride is seated
        std::vector<std::vector<u32>> members; ///< By chunk, its objects (rct3::park::object::chunk_members)
    };

    /// A batch of one chunk's objects.
    struct ChunkBatch
    {
        u32 chunk = 0;
        u32 batch = 0;
    };

    /// The still people's mesh for new levels, built away from the frame.
    struct PeopleBuild
    {
        rct3::park::object::ObjectLevels levels;
        rct3::park::object::ObjectMesh mesh;
        bool simulate = false; ///< Whether it left out the simulated guests
    };

    /// The riders posed away from the frame: their mesh, and what carries each piece of it.
    struct RidersBuild
    {
        rct3::park::MovingMeshes riders;
        std::vector<std::optional<usize>> cars; ///< As ParkScene::rider_cars
    };

    /// Ways of going on foot, as simulation::Gait numbers them.
    inline constexpr usize kGaits = 5;

    /// A person as the park shows it.
    struct ShownPerson
    {
        rct3::park::person::PlacedPerson pose;
        f32 saved_time = 0; ///< Into its motion, when the park was saved
        f32 speed = 1;      ///< How fast its motion plays
        /// Ground its legs cover in a second of each way of going on foot (by simulation::Gait); 0 unknown
        std::array<f32, kGaits> paces { };
        bool walking = false;                                   ///< Walkers stand still in their stride until people move
        bool staff = false;                                     ///< A member of staff rather than a guest
        usize saved = 0;                                        ///< Of the guests or of the staff in the saved people
        entt::entity guest = entt::null;                        ///< The simulated guest it shows, for guests the simulation walks
        u32 thoughts_seen = 0;                                  ///< Of the simulated guest's thoughts, those already in the saved person
        const rct3::park::person::PartSet* swim_body = nullptr; ///< Worn in place of the body and legs at a pool, if any
        const rct3::park::person::PartSet* swim_legs = nullptr;
        bool swimwear = false;                                  ///< Shown in their swimwear: as saved, or as the simulation has them
        bool changing = false;                                  ///< Out of sight in a changing room when last looked at
        simulation::PoolEdge edge = simulation::PoolEdge::None; ///< A swimmer over the water's edge when last looked at
        simulation::DiveStep dive = simulation::DiveStep::None; ///< How far with a dive when last looked at
    };

    /// A guest a vendor within reach of `at` serves, or takes money from, with the vendor's motion and how far
    /// into it they are.
    struct ServingSpot
    {
        glm::vec3 at { 0.0f };
        i32 motion = 0;
        f32 time = 0;
    };

    using rct3::park::person::Outfit;

    /// A photo of a player's guest to draw: where from, and the start of its file name.
    struct PhotoShot
    {
        rct3::park::ParkCamera camera;
        std::string name;
    };

    /// Tiles across a square of the ground built and drawn on its own: a change builds again only the
    /// squares it reaches. Chosen by eye: small enough to build in a few milliseconds, few enough to draw.
    inline constexpr i32 kGroundChunk = 32;

    /// One square of the ground, or the land round the park.
    struct GroundChunk
    {
        render::BufferHandle vertices;
        render::BufferHandle indices;
        std::vector<rct3::park::GroundBatch> batches { };
        glm::vec3 low { 0.0f }; ///< Corners of the box round it
        glm::vec3 high { 0.0f };
        std::vector<rct3::park::WaterVertex> water { }; ///< Its lakes' surfaces, with the rest drawn as one
        BatchTextures textures { };                     ///< By batch
    };

    /// The window that saves a tracked ride's design, in the player's folder of coaster designs.
    struct DesignFiles
    {
        std::optional<save::model::RideIndex> asked; ///< A ride whose design is to be saved, until its window opens
        std::optional<save::model::RideIndex> ride;  ///< The one the open window saves
        SaveBrowser browser;
        usize windows_opened = 0;
    };

    /// Whether an animal is in its crate or loose, as its window last showed: the window shows it again once either
    /// changes. Not its every job, which would show the page again every few seconds as it strolls.
    struct AnimalDoing
    {
        bool crated = false;
        bool escaped = false;
        f32 thought_at = 0; ///< When the newest thought about it was had
        usize adopters = 0;
        i64 fee = 0;
        bool operator==(const AnimalDoing&) const = default;
    };

    /// What `animal`'s window shows of the animal `a` that changes as the park runs.
    [[nodiscard]] inline AnimalDoing animal_doing(const entt::registry* r, entt::entity animal, const simulation::Animal* a)
    {
        const auto* thoughts = r->try_get<simulation::AnimalThoughts>(animal);
        const auto* adoption = r->try_get<simulation::Adoption>(animal);
        return {
            .crated = a->job == simulation::AnimalJob::Crated,
            .escaped = a->escaped,
            .thought_at = thoughts != nullptr && !thoughts->recent.empty() ? thoughts->recent.front().time.value : 0,
            .adopters = adoption != nullptr ? adoption->adopters.size() : 0,
            .fee = adoption != nullptr ? adoption->fee.value : simulation::Adoption { }.fee.value,
        };
    }

    // NOLINTNEXTLINE(clang-analyzer-optin.performance.Padding): one per scene, fields grouped by the tool they serve
    struct ParkScene
    {
        ui::screens::park_view::ToolRowEdge tool_row_edge { }; ///< Where the tool row lies; windows opened later keep clear of it
        ui::ActionTable* interface_actions = nullptr;          ///< What the interface's widgets asked for, run once a frame (see scene/park/actions.hpp)
        save::model::TerrainGrid grid;
        random::Seed seed;
        const ui::InterfaceLayout* layout = nullptr; ///< The interface's arrangement, for what is built while the park is open
        rct3::park::ParkCamera camera;
        rct3::park::ParkCamera opening_camera; ///< The view the park opened with, which the reset key goes back to
        /// A keyed flight of the overhead camera, a script's or the flying camera's, and how far into it the view is, in
        /// seconds of the frames drawn (fixed while recording); none while no flight plays.
        struct CameraFlight
        {
            std::vector<rct3::park::CameraKey> keys { };
            units::Seconds at { };
            bool paused = false; ///< Held where it is
        };
        std::optional<CameraFlight> camera_flight;
        std::vector<GroundChunk> ground_chunks; ///< kGroundChunk tiles square, row by row, then the land round the park
        render::PipelineHandle ground_pipeline;
        /// The ground drawn see-through while building under it: its depth alone, then its colour faded over
        /// what is behind, so only its nearest layer shows.
        render::PipelineHandle ground_depth_pipeline;
        render::PipelineHandle ground_faded_pipeline;
        ParkWater water;
        ParkWaterfalls waterfalls; ///< At the Waterfall detail option's level
        ParkGlow glow;
        ParkLens lens; ///< Water on the camera's lens
        /// The 3D view drawn at a 3D render scale below 1, or with the Upscaling option, copied out to be stretched
        /// or upscaled over the screen.
        render::TextureHandle small_world;
        render::Extent small_world_size;
        render::TextureHandle upscaled_world; ///< small_world grown to the screen's size, to be sharpened onto it
        render::Extent upscaled_world_size;
        std::optional<f32> sharpen;                             ///< With the Upscaling option, how strongly the view is sharpened (0 to 1)
        ParkParticles particles;                                ///< The effects scenery and rides show
        ParkFireworks fireworks;                                ///< The park's firework displays
        ParkMixMaster mixmaster;                                ///< The windows the displays are made in
        ParkCameraRecorder recorder;                            ///< The park's camera flights and the window they are made in
        ParkRain rain;                                          ///< Rain falling round the camera
        rct3::park::WeatherLook weather_look;                   ///< How the weather shows now
        random::RandomState weather_dice = random::seeded({ }); ///< Looks only: when lightning strikes
        bool thunder = false;                                   ///< A stroke's thunder is to be heard this frame
        bool bloom = false;                                     ///< The Bloom option: glow round bright parts
        bool light_shafts = false;                              ///< The Light shafts option
        ParkOcclusion occlusion;
        bool ambient_occlusion = false; ///< The Ambient occlusion option
        i32 surface_detail = 0;         ///< The Surface detail option (render::SceneLight::surface_detail)
        /// Relief maps are made for the pictures loaded, as the Surface detail option was when the park loaded:
        /// they cost memory and loading time, so a park loaded without them gets them only when loaded again.
        bool relief_maps = false;
        f32 texture_detail = 1; ///< As the option was when the park loaded (fit_texture_detail)
        /// How quickly far land fades into haze, per world unit beyond its start. The default leaves the hills
        /// round the park about half hidden; weather can raise it for misty or rainy days, or set 0 for none.
        f32 haze_rate = 0.0004f;
        bool wireframe = false;           ///< Developer switch: outline the world's triangles
        bool tint_crossing = false;       ///< Developer switch: objects crossing levels show the finer blue, the coarser red
        bool free_camera = false;         ///< Developer switch: no camera limits, and the camera leaves the ground
        bool show_ground = true;          ///< Developer switch: off leaves the ground and the paths on it undrawn
        bool show_interface = true;       ///< Developer switch: off leaves the game's interface undrawn
        std::optional<f32> rain_strength; ///< Developer switch: the rain falls this hard, 0 to 1, whatever the weather
        bool designs_unlocked = false;    ///< Developer switch: every saved design builds, whatever the career has done
        /// Developer switch: the motion the person the info panel shows plays in place of their own, and `clock` when
        /// it began; or every motion in turn, and for every person.
        struct HeldMotion
        {
            i32 motion = 0;
            f32 since = 0;
            bool in_turn = false;
            bool everyone = false;
        };
        std::optional<HeldMotion> held_motion;
        bool debug_tab_asked = false; ///< A script asked to bring the developer windows' Debug tab to the front
        ui::UiTextures ground_textures;
        render::TextureHandle blank;     ///< For ground without a picture
        render::TextureHandle variation; ///< Noise the ground's shade wanders by (park/ground/variation.hpp)
        std::vector<save::model::PlacedObject> objects;
        /// By id, each object's place in `objects` as it was when every person was last posed (refresh.cpp keeps
        /// it then, as no posing reads it). A change since may leave a place wrong: placed_object checks it.
        std::unordered_map<u64, usize> object_places;
        usize object_places_of = 0; ///< How many objects `object_places` was filled for
        rct3::park::object::ObjectModels models;
        rct3::park::object::ModelPictures pictures; ///< For painting the batches new levels bring
        rct3::park::object::Leans leans;            ///< Of the built pieces that follow a slope
        rct3::park::object::Fitted fitted;          ///< Of the built pieces placed off the tile grid
        rct3::park::object::Broken broken_objects;  ///< Path items vandals have broken, drawn so
        std::vector<u64> fence_panels;              ///< The objects of the fence round the park's land, as last built
        /// By ride id, the objects of the fence the park built round the ride and beside its doors, as last built.
        std::unordered_map<u64, std::vector<u64>> ride_fence_pieces;
        save::model::EnclosureMap enclosures;                          ///< The animal enclosures' tiles and fences
        std::vector<u64> enclosure_panels;                             ///< The objects of their fences, as last built
        rct3::park::object::Broken broken_panels;                      ///< Those of `enclosure_panels` broken through
        rct3::park::object::Broken damaged_panels;                     ///< Those worn but whole
        rct3::park::object::Broken stepped_panels;                     ///< Those over a step in the ground
        bool fences_stale = false;                                     ///< To be built again, for the gates where safari tracks cross them
        std::vector<bool> animal_walkable;                             ///< By tile of the enclosure map, whether animals may walk there
        bool walk_stale = true;                                        ///< animal_walkable to be worked out again
        bool gates_stale = false;                                      ///< Their gates are to be made to swing again
        rct3::park::pools::PoolMap pools;                              ///< The swimming pools the player laid
        usize pools_seen = 0;                                          ///< A fingerprint of `pools` as the simulation last took them in
        std::vector<rct3::park::pools::PoolExtra> scenery_pool_extras; ///< Pool extras a park from the game placed as scenery, for its swimmers to use
        std::vector<rct3::park::pools::PoolWave> machine_waves;        ///< The pools' wave machines', as `pools` was last taken in
        std::vector<rct3::park::pools::PoolWave> drawn_waves;          ///< Drawn on the pools' water with the pointer, oldest first
        std::vector<rct3::park::pools::PoolWave> rings;                ///< Spreading where people fell into the pools' water, oldest first
        std::vector<u64> pool_pieces;                                  ///< Their pieces' objects, as last built
        std::vector<rct3::park::pools::PoolOpening> pool_openings;     ///< Where the rides joined them when their pieces were last built
        usize saved_pool_water = 0;                                    ///< footpaths.pools of the park's own file; the pools' follow
        usize entrance_centred = 0;                                    ///< Of the park's entrances, the one the view last went to
        std::vector<glm::vec3> anchors;
        std::vector<rct3::park::Lamp> lamps; ///< The objects' lamps at full strength; packed again when `lamps_due`
        bool lamps_due = true;
        bool car_lamps = false;               ///< Some ride car carries lamps, so they are packed again each frame
        std::vector<rct3::park::Lamp> bursts; ///< The fired effects glowing this frame, kept to reuse its memory
        f32 darkness = 0;                     ///< How dark the sky is, 0 by day to 1 at night (rct3::park::sky::sky_darkness)
        render::TextureHandle lamp_texture;   ///< render::SceneLight::lamps
        u32 lamp_rows = 0;                    ///< Of that texture
        std::optional<f32> lamp_strength;     ///< The strength it was packed with; none before the first packing
        /// Where the objects stand, and the boxes they are clicked in, brought up to date (place_objects) after a
        /// change or when objects are added.
        mutable rct3::park::object::ObjectPlaces places;
        mutable std::vector<rct3::park::object::PickBox> pick_boxes;
        mutable usize pick_boxes_of = 0;      ///< How many objects they were brought up to date for
        rct3::park::object::LevelPlan levels; ///< Those the object buffers hold
        /// Of a level's distance, how far before its edge objects start blending into the next; 0 jumps. Set
        /// from the options each frame, and handed to each build.
        f32 blend_band = 0;
        rct3::park::object::LevelScales level_scales { }; ///< Each kind's detail and draw distance; set as blend_band is
        units::Seconds since_rebuild;                     ///< Since the levels were last looked at
        /// What the levels were last planned from; planned again only once the eye moves kPlanEyeStep from it, the
        /// options change or the objects do.
        struct PlannedFor
        {
            glm::vec3 eye { 0.0f };
            f32 band = 0;
            rct3::park::object::LevelScales scales { };
        };
        std::optional<PlannedFor> planned_for;
        ObjectInputs object_inputs; ///< Gathered when the levels are let go (gather_object_inputs)
        /// Meshes for levels that differ from those shown, while being built. Building only reads what is
        /// set when the park loads, so it may run beside the frame; it must be waited for before the scene
        /// goes.
        std::future<std::optional<ObjectBuild>> object_build;
        std::vector<ObjectChunk> object_chunks;
        /// By set (kChunkSets), every chunk's batches in the order one mesh of all of them would have, by picture
        /// then chunk: draws of a picture come together and share what they bind.
        std::array<std::vector<ChunkBatch>, 3> object_order;
        std::vector<char> chunks_seen; ///< By chunk, whether the pass being drawn sees it
        /// A build's chunks not shown yet: a few are put in their buffers each frame, so taking a build on does
        /// not hold up one frame. The worker waits until all are.
        std::optional<ObjectBuild> objects_pending;
        usize objects_shown = 0; ///< How many objects those were built from
        /// Objects added since the shown ones were built, drawn on their own until a build takes them in, so a
        /// piece laid shows at once.
        rct3::park::object::ObjectMesh fresh_objects;
        std::array<usize, 2> fresh_for { };                   ///< objects_shown and the objects' count it was built for
        std::optional<glm::vec3> billboards_eye;              ///< The eye they face, none when not turned yet
        render::PipelineHandle object_pipeline;               ///< Opaque parts
        render::PipelineHandle cutout_pipeline;               ///< Parts with holes
        render::PipelineHandle crossing_pipeline;             ///< Opaque parts of crossing objects
        render::PipelineHandle crossing_cutout_pipeline;      ///< Their parts with holes
        render::PipelineHandle crossing_see_through_pipeline; ///< Their blended parts
        render::PipelineHandle see_through_pipeline;          ///< Blended parts, drawn last without writing depth
        render::PipelineHandle depth_only_pipeline;           ///< Parts that write depth only
        render::PipelineHandle crossing_depth_only_pipeline;  ///< Those of crossing objects
        render::PipelineHandle chrome_pipeline;               ///< Parts drawn with rct3::park::kChromePicture
        render::PipelineHandle crossing_chrome_pipeline;      ///< Those of crossing objects
        /// By the id of each object pipeline above, the same pipeline drawing only the front of one-sided parts.
        std::map<u32, render::PipelineHandle> front_only;
        ui::UiTextures object_textures;
        /// Counts changes to object_textures and ground_textures: the batches look their pictures up again on one.
        u32 texture_changes = 1;
        u32 ripple_frame = 0;                    ///< Of the still water of objects, the picture shown (rct3::park::object::water_picture)
        rct3::park::object::ObjectMesh jet_mesh; ///< The jets' water (park/water/jet.hpp), built again each frame as it runs
        /// The water running off a pool slide's open end: it sprays off the lip and falls, and where it comes down
        /// rings spread on a pool's water or it splashes.
        struct SlidePour
        {
            glm::vec3 left { 0.0f };    ///< One end of the lip
            glm::vec3 right { 0.0f };   ///< The other
            glm::vec3 landing { 0.0f }; ///< Where the water comes down
            bool water = false;         ///< On water rather than ground
        };
        /// The pools slides' open ends pour off, how many objects the park had when they were found, and park_clock
        /// when they next spray and ring.
        std::vector<SlidePour> slide_pours;
        usize pours_found = 0;
        f32 pours_next = 0;
        /// Water a park object shoots: a cannon a guest fires, a jumping fountain at the next, or a launcher in a
        /// fountain show.
        struct Jet
        {
            save::model::PlacedObjectIndex object { };
            std::optional<save::model::PlacedObjectIndex> to;               ///< Of a jump, the fountain it lands in
            f32 pours = 0;                                                  ///< Of a jump, park_clock until which water leaves the nozzle
            f32 lands = 0;                                                  ///< And when it lands
            bool landed = false;                                            ///< A jump's landing handed on to the next fountain
            rct3::park::water::WaterJet water { 1.6f, 0.08f, 0.15f, 1.0f }; ///< Chosen by eye: a cannon's, an arm-thick stream that breaks into spray
            f32 heading = 0;                                                ///< Where the cannon points now, round the vertical, 0 along +Z, as Pose's
            f32 yaw = 0;                                                    ///< Its gun's turn from standing, round the vertical
            f32 pitch = 0.35f;                                              ///< And up
            f32 splashed = 0;                                               ///< park_clock at its last splash
            bool fed = false;                                               ///< Aimed this frame; one that is not stops
            entt::entity sprayed = entt::null;                              ///< Of a cannon, the guest it sprays
            glm::vec3 was { };                                              ///< And where they were last frame
            std::optional<particles::JetPattern> pattern;                   ///< Of a fountain show's shot, what it shoots
            f32 shot_at = 0;                                                ///< And park_clock when it was shot
            usize tube = 0;                                                 ///< Its launcher's firing point
            usize launcher = 0;                                             ///< Of a fountain show's shot, in its display's launchers
            particles::Aim aim { };                                         ///< And that launcher's aim, followed while the show plays
            usize display = 0;                                              ///< Of a fountain show's shot, its display in the park's
        };
        std::vector<Jet> jets;
        f32 jets_clock = 0;                                 ///< park_clock when the jets last moved
        f32 jumps_ended = 0;                                ///< park_clock when the jumping fountains last had a jump in the air
        std::vector<std::pair<f32, glm::vec3>> splashdowns; ///< Pool slide riders in the air: park_clock when they reach the water, and where
        render::PipelineHandle jet_pipeline;                ///< Their pictures, each with its second added
        rct3::park::sky::SkyModels sky;
        rct3::park::object::ObjectMesh sky_mesh; ///< Built again each frame round the eye
        ui::UiTextures sky_textures;
        render::PipelineHandle sky_pipeline;      ///< Drawn first, behind everything, without depth
        render::Color horizon = kParkSky;         ///< What shows below the sky
        std::vector<glm::vec4> horizon_band;      ///< Of the sky's picture, for the horizon at each time of day
        rct3::park::object::ObjectMesh mountains; ///< Round the map; empty when not shown
        f32 clock = 0;                            ///< Seconds the park has been shown
        /// Park seconds the park has been shown: at the speed picked, stopped while paused. Everything in the
        /// park moves by it, so a pause freezes it all; the interface and its previews go by `clock`.
        f32 park_clock = 0;
        f32 people_clock = 0;              ///< park_clock as the people live it, slower in slow motion
        std::vector<f32> chain_shifts;     ///< By ride, how far its lift chain has moved (park/chain_lifts.hpp)
        simulation::park::ParkState park;  ///< Money, guests, rating, weather, date and speed as they are now
        BuildMenus build;                  ///< The lists of rides, shops and scenery to build
        save::model::ParkModel park_model; ///< As saved: finances, objectives, research; read by the management windows
        simulation::DayClock day_clock;
        save::model::RideModel rides;
        std::vector<save::model::RideShow> shows; ///< What the show rides put on, by ride id
        save::model::PeopleModel people;          ///< Guests, staff and litter as saved; read for the weekly rating
        simulation::SimWorld sim;                 ///< The paths, shops and guests the simulation runs
        simulation::actions::ActionQueue actions; ///< What the player asked of the park, waiting for its tick
        bool info_after_actions = false;          ///< Show the info panel's page again once the actions asked apply
        bool prop_after_actions = false;          ///< Show the shown prop's window again, its tabs too, once the actions asked apply
        bool simulate = true;                     ///< Run the simulation and show its guests; off only to see the park as saved
        f32 sim_time = 0;                         ///< Park seconds the simulation has still to step
        /// Ride cars, drawn apart from the objects so the simulation can move them round their rides' courses.
        std::vector<save::model::PlacedObject> cars;
        std::vector<rct3::park::ride::CarSpot> car_spots; ///< By car, as the park kept them
        rct3::park::object::Fitted saved_cars;            ///< Where the park kept each car, by id
        std::vector<glm::mat4> car_places;                ///< Where each car stands now, by car
        std::vector<rct3::park::CarWater> car_waters;     ///< Of each car, the water it runs through
        /// What each car's drawing asks of it every frame, worked out once whenever `cars` change.
        struct CarFacts
        {
            std::optional<const rct3::park::object::ObjectModel&> model; ///< None where its model is missing
            bool first_seated = false;                                   ///< The first car with seats of its train
            std::optional<usize> arm;                                    ///< Its place in `arm_cars`, if it is one
        };
        std::vector<CarFacts> car_facts; ///< By car
        std::optional<usize> riding;     ///< The car the view rides along in, of `cars`
        /// The flat ride and the rider seat or fixed camera on it the view looks out from; never with `riding`.
        std::optional<std::pair<save::model::RideIndex, usize>> riding_flat;
        FlatEye flat_eye = FlatEye::Seat; ///< On a flat ride, from a seat or one of its own fixed cameras
        /// Of `shown_people`, the person the view goes with, from their eyes or from behind them; never with
        /// `riding` or `riding_flat`.
        std::optional<usize> riding_person;
        bool person_behind = false; ///< Following the person from behind rather than from their eyes
        /// The zoo animal AnimalCam goes with, out of its crate; never with the other kinds of riding along.
        std::optional<entt::entity> riding_animal;
        AnimalEye animal_eye = AnimalEye::Follow;
        /// The racer a guest's name cheat dropped in for the player to drive, till the next one or the park is left.
        /// shortcut: not saved, runs into nobody and has no sound or lights; upgrade if players keep driving it.
        std::optional<physics::Racer> racer;
        bool riding_racer = false; ///< The view rides along with `racer`; never with the other kinds of riding along
        RacerEye racer_eye = RacerEye::Chase;
        units::Radians racer_heading { };     ///< The way the chase views look, following the racer's
        std::optional<glm::vec3> animal_spot; ///< Where the static AnimalCam stands, once placed
        units::Radians dartcam_round { };     ///< How far the DartCam's helicopter has gone round its animal
        f32 dartcam_zoom = 0;                 ///< The DartCam's sights, 0 at their widest to 1 at their narrowest
        std::vector<Dart> darts;              ///< Fired from the DartCam, still flying
        u32 darts_fired = 0;                  ///< Each heard as it goes (scene/park/sounds.hpp)
        u32 darts_hit = 0;                    ///< Animals darts put to sleep, each heard as it strikes
        f32 ride_pull = 0;                    ///< How far the wheel has pulled the view back off its mount, in notches
        /// Of a person in `shown_people`, a new name asked by a script, given as the name box gives one.
        std::optional<std::pair<usize, std::u16string>> rename_requested;
        std::vector<usize> named_arrivals;                                           ///< Shown people of the player's own groups come in since, whose names may be cheats
        std::optional<usize> person_requested;                                       ///< Of a person in `shown_people`, their window asked by a script
        DeveloperEditor editor;                                                      ///< The developer windows' guest and park editor
        std::optional<u64> prop_requested;                                           ///< Of a placed object, by id, its window asked by a script
        std::optional<entt::entity> animal_requested;                                ///< Of a zoo animal, its window asked by a script
        rct3::park::Seat seat;                                                       ///< Its rider's eyes, while riding
        f32 seat_across = rct3::park::kRideWideView;                                 ///< How far across the screen the rider's view takes in
        rct3::park::object::RideEye riding_eye = rct3::park::object::RideEye::Front; ///< The kind of camera ridden
        glm::vec2 ride_turn { };                                                     ///< How far the rider looks round from ahead, yaw and pitch
        bool ride_dragging = false;                                                  ///< A drag over the view is turning the rider's head
        rct3::park::RideView ride_view;                                              ///< How the rider's view moved, while riding
        random::RandomState ride_dice = random::seeded({ });                         ///< For the shake of the rider's view
        std::vector<std::string> hidden_for_ride;                                    ///< The windows put away while riding, to show again after
        bool paused_for_ride = false;                                                ///< The park was paused, so riding set it going
        rct3::park::MovingMeshes car_meshes;                                         ///< At car_mesh_places
        /// A car whose riders sit on an arm or in a part swinging or held level on it: its place in `cars`, its arm's
        /// joints at rest or the part's pivot, the part, and how the last joint or the part, the riders' seat, is
        /// moved now in the car's own space.
        struct ArmCar
        {
            usize car = 0;
            std::vector<glm::mat4> joints;
            std::optional<rct3::park::object::CarPart> part { };
            std::optional<rct3::park::object::CarPart> spun_on_part { }; ///< ObjectModel::second_car_part
            glm::mat4 seats { 1.0f };
        };
        std::vector<ArmCar> arm_cars;
        /// Of the arm car placed last, the angles its ride's pieces hold, kept to reuse its memory.
        std::vector<std::optional<rct3::park::track::ArmAngles>> held_angles;
        /// A car whose bones move as it goes, as a rowing boat's oars do: its place in `cars`, drawn apart from
        /// the other cars, a piece per bone, and the stroke it rows. Each stroke is rowed to its end before the next.
        struct BonedCar
        {
            usize car = 0;
            rct3::park::MovingMeshes mesh;
            std::optional<simulation::Stroke> stroke; ///< None while it rests
            f32 since = 0;                            ///< scene.park_clock when the stroke began
        };
        std::vector<BonedCar> boned_cars;
        std::vector<glm::mat4> car_mesh_places;                             ///< car_places, then each arm car's joints from the base out
        std::vector<std::optional<rct3::park::track::TrackCourse>> courses; ///< By ride, of those whose track is known whole
        std::vector<rct3::park::track::TrackRules> track_rules;             ///< By ride, what its kind asks of its track; defaults past the end
        std::vector<entt::entity> ride_entities;
        std::vector<simulation::RideGroup> ride_groups;     ///< By ride, for the scenario's coaster goals and the awards
        std::optional<i32> awards_month;                    ///< The calendar month the awards were last looked at in
        std::optional<i64> goals_day;                       ///< The calendar day the scenario's goals were last checked on
        std::vector<simulation::GoalReading> goal_readings; ///< By place in the park's goals, as last checked
        /// The park's running totals as the week began (week_totals), for its weekly graphs, and its cash. A week
        /// begun before a saved park was loaded began below nought, the simulation counting again from there.
        struct
        {
            i64 intake = 0, income = 0, cash = 0;
        } week_began;
        /// The cars of each simulated ride, by their places in `cars`, front to back.
        std::map<entt::entity, std::vector<usize>> ride_cars; ///< In the simulation, by ride; null when not there
        /// Of tracked rides whose trains were made here (the actions on trains), by ride: how each car of a train
        /// sits on the track, by car.
        std::map<save::model::RideIndex, std::vector<rct3::park::object::CarFit>> car_fits;
        /// Of tracked rides whose car models were loaded (before their trains or their kind of train are changed), by
        /// ride: the kind of train each is to run, as the actions on trains read it.
        std::map<save::model::RideIndex, simulation::TrainKind> train_kinds;
        /// Tracked rides put to test or opened since the last update, whose trains are made ready to run then.
        std::vector<save::model::RideIndex> readying;
        /// Tracked rides readied whose trains were asked for: each joins the paths once given them.
        std::vector<save::model::RideIndex> readied;
        /// Of tracked rides whose window has shown or built them, by ride: how many cars their trains may have.
        /// Their trains can be changed while they are not open.
        std::map<save::model::RideIndex, ui::screens::info::TrainLimits> train_limits;
        /// Of the same rides: the trains their kind's file offers, by name, the first theirs at first.
        std::map<save::model::RideIndex, std::vector<std::string>> train_choices;
        /// The object each simulated flat ride stands as, the one with seats.
        std::map<entt::entity, save::model::PlacedObjectIndex> ride_seats;
        /// How the riders of each simulated flat ride sit, where its item says (see rct3::park::person::rider_motions).
        std::map<entt::entity, u8> ride_seatings;
        /// A rider's last change of reaction as their pose shows it: from what to what, and scene.park_clock then.
        struct RiderTurn
        {
            entt::entity guest = entt::null;
            simulation::RideReaction was = simulation::RideReaction::Waiting;
            simulation::RideReaction now = simulation::RideReaction::Waiting;
            f32 since = 0;
        };
        /// Of the riders posed last, sorted by guest; and the list the next posing fills, kept for its memory.
        std::vector<RiderTurn> rider_turns, next_rider_turns;
        /// A flat ride its bones move, or scenery its bones move on its own (animatronics): drawn apart from the
        /// other objects, a piece per bone.
        struct BonedRide
        {
            entt::entity ride = entt::null; ///< Null for scenery, which loops its first motion
            save::model::PlacedObjectIndex object { };
            glm::mat4 placed { 1.0f };
            rct3::park::MovingMeshes mesh;
            std::vector<i32> bones;       ///< By piece of `mesh`
            usize first_seat = 0;         ///< Its first seat's place in seat_carriers
            usize seats = 0;              ///< Of seat_carriers it owns; none for gates and scenery
            std::vector<glm::mat4> views; ///< Of a ride, how its fixed cameras' bones have moved, by number
            f32 reach = 0;                ///< Of scenery, about how far it reaches from its place
            /// Of a ride's entrance or exit, its motions shut, opening, open and shutting (rct3::park::kGateShut...): it
            /// opens while the ride's riders walk through, on or off as `exit` says.
            std::optional<std::array<usize, 4>> gate;
            bool exit = false;
            usize step = rct3::park::kGateShut; ///< Which of the gate's motions plays
            f32 since = 0;                      ///< scene.park_clock when that motion began
            f32 open_until = 0;                 ///< scene.park_clock till which the gate is to stay open
            rct3::park::MotionAt playing { };   ///< Its motion when last drawn, and how far in, for its sounds
        };
        std::vector<BonedRide> boned_rides;
        rct3::park::BoneMoves posed_bones;  ///< Of the boned ride or car posed last, kept to reuse its memory
        std::vector<glm::mat4> bone_places; ///< Where that one's pieces stand, kept likewise
        /// Where each boned ride's seat bones carry their seats now, all rides' seats in turn.
        std::vector<glm::mat4> seat_carriers;
        std::optional<rct3::park::person::PersonLibrary> person_models;                   ///< Of the park's people
        std::map<const rct3::park::person::PartSet*, std::array<f32, kGaits>> walk_paces; ///< Of each legs set measured so far, 0 for none
        /// Umbrellas guests hold up, for adults and teens, then for children; empty when missing.
        std::array<std::optional<rct3::park::object::ObjectModel>, 2> umbrellas;
        /// The tools handymen hold at work, by shape name (see simulation::WorkLook::tool); those missing are left out.
        std::map<std::string, rct3::park::object::ObjectModel, std::less<>> staff_tools;
        /// How litter and sick look lying on the paths, then the three sizes of the animals' dung; each missing when
        /// its shape is.
        std::array<std::optional<rct3::park::object::ObjectModel>, 5> litter_looks;
        /// How the animals' toys look, by the toy's symbol; those whose shape is missing are left out.
        std::map<std::string, rct3::park::object::ObjectModel, std::less<>> toy_looks;
        /// The ring lazy river riders float in, about its middle; missing when its car is.
        std::optional<rct3::park::object::ObjectModel> swim_ring;
        std::optional<RacerLooks> racer_looks; ///< Missing when its models or their wheel points are
        /// What guests carry from stalls, by its carried item's symbol (as `Burger:cid`).
        std::map<std::string, CarriedLook, std::less<>> carried_looks;
        /// Balloons by their item's symbol, in each of the colours a stall may give one, by its number; one whose
        /// picture takes no colour has only the first.
        std::map<std::string, std::array<std::optional<rct3::park::object::ObjectModel>, rct3::park::kFlexiColourCount>, std::less<>> balloon_looks;
        std::vector<ShownPerson> shown_people;
        std::vector<ServingSpot> serving_spots;                      ///< Filled each frame by find_serving_spots
        std::vector<entt::entity> bodies_seen;                       ///< The bodies of killed animals already marked by the kill's particles
        std::vector<entt::entity> staff_walkers;                     ///< By place in people.staff, the simulated worker of each; null for one not walked
        std::vector<ui::screens::management::StaffLook> staff_looks; ///< Of each worker, for the staff window; filled each frame
        std::vector<Outfit> wardrobe;                                ///< What guests coming in at the gate wear
        std::unordered_set<entt::entity> known_guests;               ///< The simulated guests the shown people were made for
        usize costumes_given = 0;                                    ///< To entertainers hired, each the next costume in turn
        random::RandomState looks;                                   ///< For the colours of people's clothes left to pick
        rct3::park::object::ObjectLevels people_levels;              ///< Of each shown person, as the still people's mesh holds them
        rct3::park::object::ObjectMesh still_people;
        rct3::park::object::ObjectMesh moving_people; ///< The people in motion in view, as last posed
        units::Seconds since_people_levels = kObjectRebuildInterval;
        std::future<PeopleBuild> people_build; ///< Like object_build, for the still people
        /// Kept for moving_build, the only one to touch it, so its memory is reused. Declared first, so it
        /// outlives a build still running when the scene goes.
        rct3::park::person::PersonRuns moving_runs { };
        /// Whom moving_build poses, kept like moving_runs.
        std::vector<rct3::park::person::PlacedPerson> moving_placed;
        std::future<rct3::park::object::ObjectMesh> moving_build; ///< The people in motion, posed away from the frame
        rct3::park::person::PersonRuns rider_runs { };            ///< Kept for riders_build, like moving_runs
        rct3::park::person::PersonRuns rider_gathered { };        ///< Kept for riders_build, like moving_runs
        /// A seated rider posed, with what carries them (as rider_cars), for sorting by it.
        struct SeatedRider
        {
            std::optional<usize> car { };
            rct3::park::person::PlacedPerson pose { };
        };
        std::vector<SeatedRider> seated_riders;                                      ///< Kept for pose_riders, like moving_placed
        std::vector<rct3::park::person::PlacedPerson> rider_poses;                   ///< Whom riders_build poses, by car; kept like moving_placed
        std::vector<std::span<const rct3::park::person::PlacedPerson>> rider_groups; ///< Each car's riders in rider_poses; kept likewise
        std::future<RidersBuild> riders_build;                                       ///< The riders, posed away from the frame
        /// Riders seated in the ride cars, each car's posed in the car's own space so they move with it.
        rct3::park::MovingMeshes riders;
        /// By piece of `riders`: what carries them, a car in `cars` or past those a seat in `seat_carriers`, or none
        /// where they sit still.
        std::vector<std::optional<usize>> rider_cars;
        std::vector<glm::mat4> rider_places; ///< By piece of `riders`: its car's place, put each frame
        units::Seconds since_riders;
        ui::UiTextures people_textures;
        DrawnBirds drawn_birds;                                                             ///< The wild ducks and gulls
        DrawnAnimals drawn_animals;                                                         ///< The saved zoo animals, drawn with their models
        rct3::park::AttractionObjects attractions;                                          ///< Which attraction each object belongs to, for clicks
        std::optional<rct3::park::AttractionRef> shown;                                     ///< The attraction the info panel tells about
        std::vector<ui::screens::info::AttractionTab> shown_tabs;                           ///< Its tabs in the panel's order
        ui::screens::info::AttractionTab info_tab = ui::screens::info::AttractionTab::View; ///< The tab last opened, opened again next time
        /// Tracked rides and the rest each keep the tab last opened, as in the game: this is the other one's, swapped
        /// with info_tab when the panel goes from one to the other.
        ui::screens::info::AttractionTab other_info_tab = ui::screens::info::AttractionTab::View;
        bool info_tracked = false;               ///< Whether info_tab is the tracked rides' one
        usize info_section = 0;                  ///< Of the open tab's page
        std::vector<std::u16string> tunes;       ///< The install's music, by name, for rides to play
        std::vector<std::u16string> tune_labels; ///< Each of tunes as its window lists it, with its style
        rct3::park::CarriedKinds carried;        ///< What stalls sell and its extras, read with the park's people
        bool carried_read = false;               ///< Whether their pictures are read, once a stall's window first opens
        /// Which series each ride's graph shows, by ride id, as ui::screens::info::AttractionFacts::graph_series; speed alone
        /// for those not listed. shortcut: not saved with the park; keep it with the ride once saves carry it.
        std::unordered_map<u32, u8> graph_series;
        units::Seconds since_info_page;  ///< Since a live page was shown again
        bool shown_closed = false;       ///< The park closed the ride shown, as a crash does, so its page shows again
        u32 vandalism_seen = 0;          ///< Breaks the park has been charged for
        u32 vandalism_warnings_seen = 0; ///< Warnings already posted as messages
        bool chairs_changed = true;      ///< The placed objects changed since lifeguards were last seated in their chairs
        bool themes_judged = false;      ///< The attractions' fit with their scenery judged once since the park opened
        save::model::AdvertList adverts; ///< The adverts the billboards may show
        /// The billboards among `objects`, by place, as found when there were `billboards_among` objects.
        std::vector<usize> billboards;
        usize billboards_among = 0;
        /// The animals given their species' care once since the park opened.
        bool animals_cared = false;
        /// Each enclosure's ground as its animals' habitat, by enclosure, and the simulation step it is looked over
        /// again at.
        std::vector<simulation::EnclosureSite> enclosure_sites;
        u64 sites_due = 0;
        i64 wages_seen = 0;              ///< Of the staff's pay, what has come out of the park's cash
        std::optional<i64> ledger_month; ///< Months into the calendar the newest ledger period is for (simulation::park::ledger_month)
        simulation::Research research;   ///< How far the park's research has got
        /// What is left to invent; none until the build lists are read, which says what each item is.
        std::optional<std::vector<simulation::ResearchItem>> research_items;
        std::optional<f32> research_time;                ///< The calendar's time research was last moved on to; none before the first time
        ui::screens::management::CampaignSetup campaign; ///< The kind picked on the park window's campaigns tab
        simulation::Supplies supplies_seen;              ///< Of what supplies cost, what has come out of the park's cash
        simulation::Receipts receipts_seen;              ///< Of what guests have paid, what has gone into the park's cash
        std::vector<BrokenRide> broken_rides;            ///< Rides the player has been told are broken down
        std::vector<entt::entity> unreliable_rides;      ///< Rides the player has been told are unreliable, until they recover
        /// Of each ride whose trains have crashed, the crashes and dangers (simulation::Wrecks) already taken in.
        std::unordered_map<entt::entity, std::pair<u32, u32>> crashes_seen;
        std::set<std::tuple<entt::entity, usize, usize>> wrecks_blown;    ///< By ride, train and car: wrecks shown blowing up
        std::set<std::tuple<entt::entity, usize, usize>> wrecks_splashed; ///< Likewise, wrecks shown coming down in water
        /// The attraction whose construction tab was pressed, for the construction window to take; the panel only asks.
        std::optional<rct3::park::AttractionRef> construct_requested;
        /// Whether the view rides along in a car, on a flat ride, with a person, an animal or the racer.
        [[nodiscard]] bool riding_along() const
        {
            return riding || riding_flat || riding_person || riding_animal || riding_racer;
        }
        std::optional<save::model::RideIndex> doors_requested;                           ///< A tracked ride whose circuit closed, to place its doors next, or a flat ride placing them
        std::optional<rct3::park::AttractionRef> info_requested;                         ///< Asked by a script or a finished building, opened as a click on it does
        std::string refusal;                                                             ///< String key: why the shown attraction was not opened, tested or edited
        std::optional<usize> shown_person;                                               ///< Of shown_people, the one the info panel tells about instead
        std::vector<ui::screens::info::PersonTab> person_tabs;                           ///< Their tabs in the panel's order
        ui::screens::info::PersonTab person_tab = ui::screens::info::PersonTab::General; ///< The tab last opened on a person
        std::vector<usize> shown_party;                                                  ///< Of shown_people, the party the info panel tells about instead, its leader first
        ui::screens::info::PartyTab party_tab = ui::screens::info::PartyTab::Members;    ///< The tab last opened on a party
        bool painting_patrol = false;                                                    ///< Strokes on the ground paint the shown staff member's patrol area
        i32 patrol_brush = 0;                                                            ///< Of ui::screens::info::kPatrolBrushes
        std::optional<bool> patrol_stroke;                                               ///< While a stroke goes on: whether it adds tiles, or takes them away
        std::optional<glm::ivec2> patrol_tile;                                           ///< The tile the stroke last painted round
        std::optional<HeldPerson> holding;                                               ///< The person the player has picked up
        std::vector<save::model::BinState> bins;                                         ///< Of the litter bins among the objects
        std::vector<save::model::SignState> signs;                                       ///< Of the signs among the objects
        std::optional<save::model::PlacedObjectIndex> shown_prop;                        ///< The prop the info panel tells about instead
        std::vector<ui::screens::info::SceneryTab> prop_tabs;                            ///< Its tabs in the panel's order
        std::optional<ui::screens::info::SceneryTab> prop_tab;                           ///< Its open tab; none while only its name shows
        std::optional<entt::entity> shown_animal;                                        ///< The zoo animal the info panel tells about instead
        ui::screens::info::AnimalTab animal_tab = ui::screens::info::AnimalTab::Details; ///< The tab last opened on an animal
        std::optional<AnimalDoing> shown_animal_doing;                                   ///< What its page showed it doing when last built
        ui::screens::info::ToyFacts shown_toy;                                           ///< What a toy's window showed of it when last built
        bool show_people = true;                                                         ///< Switched in the view menu
        bool show_scenery = true;                                                        ///< Objects and rides, switched in the view menu
        bool see_through_ground = false;                                                 ///< Likewise the ground drawn faded
        bool show_grid = false;                                                          ///< Likewise the tile grid over the ground
        bool show_contours = false;                                                      ///< Likewise contours over the ground
        bool show_animal_tiles = false;                                                  ///< Likewise the enclosure tiles animals may walk on
        bool show_supports = true;                                                       ///< Likewise the supports under paths and track
        bool show_path_heights = false;                                                  ///< Likewise a label of its height over each path
        bool show_ride_heights = false;                                                  ///< Likewise over each piece of track
        bool show_money = true;                                                          ///< Likewise amounts floating up where money is spent or paid back
        bool show_guest_payments = false;                                                ///< Likewise where guests pay for rides and stalls
        std::vector<FloatingMoney> money;                                                ///< The amounts floating up now
        std::unordered_map<entt::entity, i64> income_seen;                               ///< Of each attraction's takings, what has floated up
        ViewLines grid_lines;                                                            ///< The tile grid over the ground, while the view menu shows it
        ViewLines contour_lines;                                                         ///< Likewise the contours
        ViewLines animal_tiles;                                                          ///< Likewise the enclosures' tiles, tinted by whether animals walk there
        ViewLines delete_marks;                                                          ///< The tiles the area delete tool marked
        ViewLines enclosure_marks;                                                       ///< The tiles the enclosure tool marks
        ViewLines pool_marks;                                                            ///< The squares the pool tool marks
        ViewLines height_ticks;                                                          ///< Down from each end of the track being built to the ground
        ViewLines land_marks;                                                            ///< What the land tool out would work on
        ViewLines tutorial_tiles;                                                        ///< Where the tutorial step shown asks for the first piece of track
        std::optional<save::model::TutorialTrackTiles> tutorial_tiles_drawn;             ///< What tutorial_tiles holds
        rct3::park::ParkCamera view_camera;                                              ///< Of the info panel's round view, turning slowly round the attraction
        render::TextureHandle view_target;                                               ///< The round view is drawn into
        u32 view_pixels = 0;                                                             ///< Across the view's target
        std::vector<PhotoShot> photos;                                                   ///< Taken in the park, waiting to be drawn, one a frame
        render::TextureHandle photo_target;                                              ///< A photo is drawn into
        std::optional<std::string> photo_reading;                                        ///< The file name start of the photo read from the target this frame, for the app to save
        std::optional<ui::Point> press;                                                  ///< Where the left button went down over the park, until it is let go
        std::vector<glm::vec3> stroke;                                                   ///< The pool water under the pointer while pressed: world x, z and scene.clock
        std::optional<ui::Point> right_press;                                            ///< Likewise the right button
        render::SceneLight light;                                                        ///< What the day clock shows, for this frame
        std::vector<CrossingVertex> crossing_scratch;                                    ///< Crossing billboards' vertices, written into for each upload
        FrameUploads frame_uploads;                                                      ///< Meshes copied for this frame so far, cleared as it starts
        i32 shadows = 0;                                                                 ///< The Shadows option: none, static (drawn now and then), dynamic
        /// The shadow drawn at the sun's last kept direction, and the one before it, which fades out as the sun
        /// goes on towards its next step (rct3::park::sun_step_share).
        std::array<ShadowDrawing, 2> shadow_drawings;
        usize shadow_now = 0;                    ///< Which of them is the latest
        render::TextureHandle shadow_map;        ///< The latest still drawing with what moves drawn over it
        render::TextureHandle shadow_map_before; ///< The same over the drawing before, while the two blend
        render::TextureHandle shadow_views;      ///< Both drawings' views, the latest first, then the wind (render::SceneLight::shadow_view)
        f32 shadow_drawn_at = 0;                 ///< `clock` when the latest still drawing was last drawn
        /// Counts changes to what stands still in the park as the shadows draw it (Casters::Still in
        /// drawing.cpp): the ground, the objects shown and Scenery being switched. The kept shadows draw again on one.
        u32 still_changes = 0;
        bool blend_shadows = true; ///< The BlendShadows option: without it, shadows step from one drawing to the next
        // On the heap: windows keep a reference to the desktop, and the scene moves.
        std::unique_ptr<ui::Desktop> desktop = std::make_unique<ui::Desktop>();
        const ui::font::FontSet* current_fonts = nullptr;
        ui::DrawList list;
        std::optional<f32> scale;
        ui::Point last_pointer;
        f32 zoom_pending = 0;                                                   ///< Wheel zoom still to roll in, as notches towards the screen (negative away)
        bool turning = false;                                                   ///< The camera is being turned by a drag
        bool dragging = false;                                                  ///< The camera is being slid by a drag
        DragButtons drag_buttons = DragButtons::None;                           ///< Of the drag moving the camera
        rct3::park::ControlMode control_mode = rct3::park::ControlMode::Normal; ///< The camera last moved in
        /// A tutorial put the camera in its normal mode, which it keeps while the park is open, whatever the
        /// options say, as the tutorial's text speaks of that mode.
        bool tutorial_camera = false;
        i32 iso_step = 0;                ///< Isometric's diagonal, any whole number taken round the four
        units::Pixels iso_drag { };      ///< Isometric: across the turning drag has gone since it last turned
        std::optional<glm::vec3> pivot;  ///< Advanced: what the drag turns round, picked when it started
        i32 zooming = 0;                 ///< From the keys: 1 in, -1 out
        bool hover_pickable = false;     ///< A click would open a panel on what is under the pointer
        units::Seconds since_hover_pick; ///< Since that was looked at
        bool leave = false;
        bool message_alert = false;
        /// What the message drawer's list was last made from: the messages' count and newest serial, the rides', stalls' and
        /// build items' counts, and whether fireworks play. It is made again only when one of them changes.
        std::optional<std::tuple<usize, u64, usize, usize, usize, bool>> drawer_made_from;
        u32 built = 0;                                                 ///< Things put down so far, each heard as a thump (scene/park/sounds.hpp)
        u32 levels_won = 0;                                            ///< Levels of the scenario won while playing, each heard as a fanfare (scene/park/sounds.hpp)
        std::optional<usize> pool_complex_asked;                       ///< Of the pools' rooms, one whose complex the player was asked to sell
        std::optional<entt::entity> animal_sale_asked;                 ///< The animal the player was asked to sell
        std::optional<ui::screens::info::SceneryTab> room_tab;         ///< Last open in a changing room's window
        std::vector<rct3::park::AttractionRef> demolish_asked;         ///< Waiting on the question whether to pull them down
        std::optional<entt::entity> release_asked;                     ///< An animal waiting on the question whether to set it free
        std::vector<std::string> prizes;                               ///< Text keys told one box at a time, oldest first: prizes won, deletes refused
        std::vector<std::u16string> challenge_notes;                   ///< Told after those, the same way: challenges met with their prizes, hints for those taken on, and animals sold
        std::vector<std::string_view> left_out;                        ///< What loading the original park left behind, as text keys of its groups, told in a box first
        bool info_shown = false;                                       ///< The info panel showed last frame, to tell it opening
        std::optional<ui::screens::park_view::ParkTool> menu_shown;    ///< The tool row's menu open last frame, to tell one opening
        std::vector<ui::screens::park_view::ToolItem> window_requests; ///< Files menu items that open a window the owner opens (scene/park/files_menu.hpp)
        std::unique_ptr<ui::screens::options::OptionsSession> options; ///< The options window over the park, once opened
        std::filesystem::path file;                                    ///< The park file loaded, whose name saving offers
        std::vector<std::byte> base;                                   ///< The original park file the park started from, kept for saving
        usize own_objects = 0;                                         ///< `objects` from the file; those after it were made on loading or built since
        std::unordered_set<u64> placed;                                ///< Scenery the player put down since loading, by id; saved with the park
        std::optional<random::RandomState> off_map_stream;             ///< Where the trees beyond the edge left their stream; none when not grown
        bool modelled_plants = true;                                   ///< Trees and plants modelled, not flat, as the options were on loading
        std::unordered_map<u64, save::model::Tile> columns;            ///< Support pieces built, by id, and the tile their column stands on
        SupportWatch supports;                                         ///< How the park stood when its supports were last built
        SaveBrowser saves;                                             ///< Behind the save and load windows over the park
        ParkGame game;                                                 ///< Where the park's games go, and the career it counts for
        usize file_windows_opened = 0;                                 ///< Counts them, so the browser tells a new one from the last
        bool load_after_save = false;                                  ///< Saving first, as asked before loading; the load window once it closes
        std::optional<std::filesystem::path> park_to_load;             ///< Picked in the load window, until taken
        ParkMap map;                                                   ///< The map window's pictures and what they show
        ParkFootpaths footpaths;                                       ///< The path panel's styles and the paths laid with it
        track::TrackBuilding building;                                 ///< The construction panel's ride and the piece it would build
        EnclosureTool enclosing;                                       ///< The enclosure list's fence tool out, or an animal
        PoolTool pooling;                                              ///< The pool list's tool out
        DeleteTools deleting;                                          ///< The delete menu's tool out
        LandTools land;                                                ///< The land menu's shape and paint tools
        RidePlacing placing;                                           ///< The ride picked in a build list, while it is placed
        RideLooks ride_looks;                                          ///< A ride's fence or doors, while their looks are picked
        StructureTools structures;                                     ///< The scenery menu's tools that pick out and place structures
        DesignFiles designs;                                           ///< The window that saves a ride's design
        AdvertBoards advert_boards;                                    ///< The player's pictures on the billboards
        PictureBrowsing picture_browsing;                              ///< The custom image browser's folder and queue
        LedSigns led_signs;                                            ///< The scrolling boards over queues and on park entrances
        /// The threads moving_build and riders_build run on, kept so each build starts none. Last, so they finish
        /// their builds before what the builds read goes; on the heap, as the scene moves.
        std::unique_ptr<core::JobThread> moving_jobs = std::make_unique<core::JobThread>();
        std::unique_ptr<core::JobThread> rider_jobs = std::make_unique<core::JobThread>();
    };

    /// The stages of loading a park, in the order they run.
    enum class ParkLoadStage : u8
    {
        ReadFile, ///< Reading and taking apart the park file
        Ground,   ///< The ground, water, paths and queues, and their pictures
        Objects,  ///< The placed objects' models, and the supports, railings, fences and trees built round them
        Scene,    ///< What is shown at first: the objects in view, the sky, the people and the interface
    };
    inline constexpr usize kParkLoadStages = 4;

    /// Told as each stage begins, so that the owner can show how far loading has got. Loading waits for it.
    using ParkLoadReport = std::function<void(ParkLoadStage)>;

    /// Loads the park file at `path`, its objects as the game options ask. The strings must outlive the scene.
    /// Its random numbers come from `seed`: the same park and seed give the same park.
    [[nodiscard]] std::expected<ParkScene, std::string> create_park_scene(
        render::Device* device, const config::game::GameInstall* install, const ui::StringTable* strings, const ui::Palette* palette, const ui::InterfaceLayout* layout, ui::ActionTable* interface_actions, const config::game::GameOptions* options, const std::filesystem::path* path, random::Seed seed, const simulation::RatingModel* ratings, const simulation::BirdRates* bird_rates, const simulation::CrashTuning* crashes, const simulation::BalloonTuning* balloons, const simulation::MoodTuning* moods,
        const ParkLoadReport& report = { });

    /// Builds the widgets of the park view's parts of the scene's layout named in `parts` (all of them when it is
    /// empty) onto its desktop, each in place of the one it had: the tool row, the bar and the round panels. What
    /// a replaced widget showed is gone with it.
    /// shortcut: the panels that stand beside the tool row keep the edge they were made for, build them here too
    /// when a row can change its edge while a park is open.
    [[nodiscard]] std::expected<void, std::string> build_park_layout_parts(ParkScene* scene, const ui::Palette* palette, const ui::StringTable* strings, ui::ActionTable* interface_actions, std::span<const std::string_view> parts);

    /// The parts of `scene` actions read and change, lent for applying them.
    [[nodiscard]] simulation::actions::World action_world(ParkScene* scene);

    void update_park_scene(render::Device* device, ParkScene* scene, ui::InterfaceAssets* assets, const config::game::GameOptions* options, const ParkInput* input, const ui::KeyboardState* keyboard, units::Seconds elapsed);

    /// True once the player has confirmed leaving.
    [[nodiscard]] bool take_park_leave(ParkScene* scene);

    /// True once after new messages came into the park's message drawer.
    [[nodiscard]] bool take_park_alert(ParkScene* scene);

    /// The pointer's look over the park this frame (ui/park_cursor.hpp).
    [[nodiscard]] ui::CursorKind park_scene_cursor(const ParkScene* scene);

    /// Device pixels to each unit of the park's interface.
    [[nodiscard]] f32 park_interface_scale(const render::Device* device, const ParkScene* scene);

    /// Starts a ripple on the water under `at`, in interface units on a screen of `size`, if water is there. True
    /// if it did.
    bool ripple_at(ParkScene* scene, ui::Point at, ui::Point size);

    /// Each kind's detail and draw distance, from the graphics options.
    [[nodiscard]] rct3::park::object::LevelScales level_scales(const config::game::GameOptions* options);

    /// The colour to clear to before drawing the park.
    [[nodiscard]] render::Color park_background(const ParkScene* scene);

    /// Draws the park, then its interface over it unless `interface` is false (a screenshot of the park alone). The
    /// 3D view draws at `world_scale` of the screen's sides (ui::split_render_scale), stretched over the screen.
    void draw_park_scene(render::Device* device, ParkScene* scene, const ui::InterfaceAssets* assets, bool interface, f32 world_scale);

    /// The park as it stands, in our own format (see parkfile/saved_park.hpp): the original park it started
    /// from and the player's changes. Guests, staff and the simulation are not kept.
    [[nodiscard]] std::vector<std::byte> save_park(const ParkScene* scene);

    /// Whether a box, list, slider or drop-down of the park's interface has the keyboard, or selected text to copy, so
    /// keys are not the game's.
    [[nodiscard]] bool typing(const ParkScene* scene);

    /// Has the simulated flat ride `ride` seat its riders on the object that has the
    /// seats, as flat_ride_timings finds it. Nothing for other rides, or one the simulation does not run.
    void seat_flat_ride(render::Device* device, ParkScene* scene, save::model::RideIndex ride);

    /// Which of a ride's cars add_ride_cars adds.
    enum class RideCarsAdded : u8
    {
        TrainsAndLifts,
        LiftsOnly, ///< Its lift towers' cars alone, as on a track laid but not yet run
    };

    /// Adds the cars of `count` rides from `from` on to the scene, where the park keeps them; cars
    /// without a kept place are left out.
    void add_ride_cars(render::Device* device, ParkScene* scene, const config::game::GameInstall* install, save::model::RideIndex from, usize count, RideCarsAdded added = RideCarsAdded::TrainsAndLifts);

    void drop_ride_cars(ParkScene* scene, save::model::RideIndex ride);

    /// Has the scene's cars of ride `ride` be its trains' cars as they are now: those it had
    /// go and its trains' cars are added where they stand, boarded as board_tracked_ride boards them.
    void replace_ride_cars(render::Device* device, ParkScene* scene, const config::game::GameInstall* install, save::model::RideIndex ride);

    /// Has `train`, of cars of `model` weighing `mass` in all, swing in a pool slide's trough as the car does (not at
    /// all for a car that does not) and, on a pool slide, be held back as its train's file has it.
    void fit_car(simulation::Coaster* train, const rct3::park::object::ObjectModel* model, units::Mass mass, const rct3::park::track::TrackRules* rules);

    /// Loads the models of `cars` the scene does not have yet, and their pictures.
    void load_car_models(ParkScene* scene, const config::game::GameInstall* install, const rct3::park::ride::RideCars* cars);

    /// Has the simulated tracked ride `ride` carry riders in its scene cars, boarding its
    /// first train at the station. Nothing for a ride the simulation does not run.
    void board_tracked_ride(render::Device* device, ParkScene* scene, const config::game::GameInstall* install, save::model::RideIndex ride);

    /// Has `object` move on its own when its model has bones and it is scenery of no attraction,
    /// as animatronics are.
    void animate_scenery(render::Device* device, ParkScene* scene, save::model::PlacedObjectIndex object);

    /// The part every attraction has of `ref`, the ride's or the stall's; nothing when the park has no such one.
    [[nodiscard]] save::model::AttractionCommon* attraction_common(ParkScene* scene, rct3::park::AttractionRef ref);

    /// The placed object with id `id`, found by `object_places` where it is right; nothing once it is gone.
    [[nodiscard]] std::optional<const save::model::PlacedObject&> placed_object(const ParkScene* scene, u64 id);

    /// Whether the object is a prop the panel can tell about: one of the park's own.
    [[nodiscard]] bool clickable_prop(const ParkScene* scene, const save::model::PlacedObject* o);
    /// Changes the object `index` by `change`. The objects' meshes are built beside the frame from the
    /// objects, so the build in hand is dropped first and another started with the change.
    template<typename Change> void change_object(render::Device* device, ParkScene* scene, save::model::PlacedObjectIndex index, Change&& change)
    {
        if (index.value >= scene->objects.size())
            return;
        if (scene->object_build.valid())
            (void)scene->object_build.get();
        change(scene->objects[index.value]);
        // Scenery its bones move is built again, in its new colours or not at all.
        if (const auto boned = std::ranges::find_if(scene->boned_rides, [&](const ParkScene::BonedRide& b) { return b.object == index && b.ride == entt::null; }); boned != scene->boned_rides.end())
        {
            scene->boned_rides.erase(boned);
            animate_scenery(device, scene, index);
        }
        scene->levels = { };
        scene->since_rebuild = kObjectRebuildInterval;
        scene->supports.stale = true;
    }

    void destroy_park_scene(render::Device* device, ParkScene* scene);

} // namespace rct3::scene::park
