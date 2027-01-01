// SPDX-License-Identifier: GPL-3.0-or-later
//
// The 3D models of the things placed in a park. An asset's scenery item lists its visuals; a visual lists
// levels of detail, from the finest, each a static shape, a bone shape or a flat billboard, and each with
// the farthest distance it is drawn at. Trees and plants list a flat visual first and a modelled one after
// it, which lives in folders of their own: with 3D plants on the model takes the last visual that can be
// read, otherwise the first. Bone shapes are in their resting pose. Each part is painted with one texture,
// by name; its picture is kept as palette indices, as a placed object may recolour it (see
// flexi_colours.hpp).
//
// The models' coordinates are the game's: Y up, the ground at 0, a full-tile item centred on its tile.
#pragma once

#include "core/types.hpp"
#include "math/glm.hpp"
#include "ovl/ride_car.hpp"
#include "ovl/ride_train.hpp"
#include "ovl/scenery_item.hpp"
#include "park/asset_index.hpp"
#include "park/bone_poses.hpp"
#include "park/flexi_colours.hpp"
#include "park/item_category.hpp"
#include "park/model_lights.hpp"
#include "park/ride/walks.hpp"
#include "park/support/footprint.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rct3::ovl
{
    class Overlay;
    struct SceneryVisual;
    struct StaticShape;
} // namespace rct3::ovl

namespace rct3::park::object
{

    /// How a part is blended with what is behind it.
    enum class PartBlend : u8
    {
        Opaque,
        Cutout,  ///< Pixels are either drawn or not, by their alpha
        Blended, ///< See-through, drawn after everything solid
        /// Writes depth only, after everything solid and before water and see-through parts, so what those draw
        /// behind it stays hidden: a boat's lid keeps the water its hull sits in out of the boat.
        DepthOnly,
    };

    /// How a mesh with `transparency` (0 opaque, 1 cut out, 2 blended) and texture style `style` is blended. A
    /// style that fills depth (SIFillZ) draws depth only, whatever its transparency says.
    [[nodiscard]] PartBlend part_blend(u32 transparency, std::string_view style);

    struct ModelVertex
    {
        glm::vec3 position { 0.0f };
        glm::vec3 normal { 0.0f, 1.0f, 0.0f };
        glm::vec2 uv { 0.0f };
        /// Of a model moved by bones, at its rig's level: up to four bones of the rig that move the vertex, and
        /// how much each does, out of 255. Zero weights mean nothing.
        std::array<u8, 4> bones { };
        std::array<u8, 4> weights { };
    };

    struct ModelPart
    {
        std::string texture; ///< Key of the part's picture, empty for none
        u32 slots = 0;       ///< Colour slots the picture recolours (bit k: slot k)
        PartBlend blend = PartBlend::Opaque;
        bool one_sided = false; ///< Only the side its triangles face is drawn; the file marks the rest as both
        std::vector<ModelVertex> vertices;
        std::vector<u32> indices; ///< Three per triangle
        /// Of a car on an arm, at every level: the arm's joint that carries it; of a car whose moving part is drawn
        /// apart (ObjectModel::car_part), 0 for that part; -1 for the car itself.
        i32 bone = -1;
        bool board = false;  ///< A board for words (ovl::kMeshFlagBoard)
        bool advert = false; ///< A billboard's face, which shows the picture the board is given (ovl::kMeshFlagAdvertisement)
        /// Its picture slides along it: a lift piece's chain as the lift runs (chain_lifts.hpp), or a slide's
        /// flowing water (water/flow.hpp, whose parts the scene tells by their picture)
        bool chain = false;
        /// Of a slide's flowing water strip (water/flow.hpp), by vertex: how far along the strip it is the way the
        /// water runs, 0 to 1, by the water's spline nodes; empty for other parts.
        std::vector<f32> flow { };
        f32 flow_last = 0; ///< Of such a strip, the share of it from its last node but one to its end
    };

    /// A car's part that moves on it about a pivot, such as a tub or a hanging seat (ovl::RideCar::moves).
    struct CarPart
    {
        ovl::PartMoves moves { };
        glm::mat4 pivot { 1.0f };     ///< Car model space: the car's bone named "pivot", which the part's own lines up with
        glm::vec3 axis { 1, 0, 0 };   ///< Pivot space: the line it turns about, for a part that turns about one
        glm::vec3 up { 0, 1, 0 };     ///< Pivot space: the part's own up
        units::Mass hung { };         ///< Of the further moving parts hung on it
        bool held_at_stops = false;   ///< ovl::RideCar::swing_held_at_stops
        bool turned_by_track = false; ///< Its ride's track turns it (simulation::SwingingPart::turned_by_track): it rests as it sits on its car
    };

    /// How a car's part spins on it, or the whole car spins (ovl::RideCar::moves and the spin fields beside them).
    struct CarSpin
    {
        ovl::PartMoves moves { };
        /// Car model space, from the spinning part's pivot to the middle of its weight across its up: its shape's
        /// bone named "cog", or half a metre behind its origin where it has none.
        glm::vec3 lever { 0, 0, -0.5f };
        u32 stops = 1;
        bool settles = false;
        bool held_on_chains = false;
    };

    /// A flat picture standing upright on the item's anchor, turned to face the viewer round the vertical.
    struct Billboard
    {
        std::string texture; ///< Key of the picture, empty for none
        u32 slots = 0;       ///< Colour slots the picture recolours
        f32 width = 0;
        f32 height = 0;
        glm::vec2 uv_min { 0.0f }; ///< Texture coordinates of the top left corner
        glm::vec2 uv_max { 1.0f }; ///< And of the bottom right
    };

    /// One level of detail: shape parts, or a billboard.
    struct ModelLevel
    {
        f32 distance = 0; ///< Farthest distance from the viewer this level is drawn at
        std::vector<ModelPart> parts;
        std::optional<Billboard> billboard;
    };

    /// The slot of a train's car designs that holds the link coupling its cars, where it has one.
    inline constexpr usize kLinkSlot = 5;

    /// How a car sits on its track, in its own space, where it faces +z.
    struct CarFit
    {
        f32 length = 0;       ///< From its front to its rear, which is how far apart cars of a train stand
        f32 front_wheels = 0; ///< How far behind its front its front wheels are
        f32 rear_wheels = 0;  ///< How far behind its front its rear wheels are
        /// The point midway between its front and rear wheels, which stands on the track.
        glm::vec3 on_track { 0.0f };
        /// How far behind its front a link ahead of it couples on, and one behind it: its bones named
        /// "linkfront" and "linkrear", or else its front and its rear.
        f32 link_front = 0;
        f32 link_rear = 0;
        /// How high over its on_track point those points are, on average; of a link, its own ends, which meet them.
        f32 link_height = 0;
        /// A link (kLinkSlot) between the cars either side: `length` is how far along the track it reaches from
        /// where the car ahead couples on to where the car behind does, and its on_track point stands midway.
        bool link = false;
    };

    /// A car's named points in its own space: its front and rear, by axle where its wheels are (none: midway along
    /// the car), and where links couple on (none: its front and its rear).
    struct CarPoints
    {
        glm::vec3 front { 0.0f };
        glm::vec3 rear { 0.0f };
        std::array<std::optional<glm::vec3>, 2> wheels { };
        std::optional<glm::vec3> link_front { };
        std::optional<glm::vec3> link_rear { };
        bool link = false; ///< A link (kLinkSlot)
    };

    /// A car's moving part as it rests on its car: where its shape goes on the car's, and, for one drawn apart (it
    /// swings, is held level or spins), how it moves there.
    struct CarPartRest
    {
        glm::mat4 place { 1.0f };
        std::optional<CarPart> moving { };
    };

    /// How a part moving as `moves` says rests on its car: `car_pivot` is the car shape's bone named "pivot", and
    /// `part_pivot` the point of the part's own bone of that name, which the two line up by.
    [[nodiscard]] CarPartRest car_part_rest(std::optional<const ovl::PartMoves&> moves, const glm::mat4* car_pivot, glm::vec3 part_pivot);

    /// How a car with these points sits on its track, its lengths taken along the line from its rear to its front.
    [[nodiscard]] CarFit fit_car(const CarPoints* points);

    /// The cameras a car may have: on its nose, which only the train's first car shows, at its front seat
    /// and at its rear seat. The rear one never looks ahead.
    enum class RideEye : u8
    {
        Nose,
        Front,
        Rear,
    };

    /// Which paths an item may stand on, as its scenery data says.
    struct PathRules
    {
        bool level_only = false;  ///< Against a side of a sloped path only at the slope's ends
        bool off_queues = false;  ///< Never on a queue
        bool queues_only = false; ///< Only on a queue
    };

    /// A place on a car that sprays water as it splashes through, or leaves a wake behind it running on.
    struct SplashPoint
    {
        glm::vec3 position { 0.0f }; ///< Model space
        u8 strength = 0;             ///< How big a spray: 0 low, 1 medium, 2 high
        bool wake = false;           ///< A wake's, not a splash's
    };

    /// Where a pool slide's water pours off its open end: the ends of the water's two edges, model space, and the
    /// way it runs there.
    struct SlidePour
    {
        glm::vec3 left { };
        glm::vec3 right { };
        glm::vec3 way { };
    };

    struct ObjectModel
    {
        u16 positioning = 0; ///< How the item sits on its tile (see object/placement.hpp)
        /// Of a ride car, how its riders sit (ovl::RideCar::kind's low byte); nothing when the ride says.
        std::optional<u8> seating;
        u32 category = 0;                    ///< What kind of item it is (see item_category.hpp)
        std::array<i32, 2> squares { 1, 1 }; ///< Tiles it covers along its own X and Z
        f32 sway = 0;                        ///< How much it sways in the wind; above 0 for trees and plants only
        /// Places for riders: the most bones named "peep" and a number that any level has.
        u32 seats = 0;
        std::string support_group; ///< The set of supports it stands on, or the set a support belongs to
        /// Track sections that lay this piece from its far end, as a right-hand curve lays the left-hand one's:
        /// its chain and water run the other way on them (chain_lifts.hpp).
        std::vector<std::string> runs_back;
        i32 lowest_level = 0;                    ///< Lowest level its footprint takes, from its base height
        bool water_only = false;                 ///< A ride that stands only on water
        bool fenced_round = false;               ///< A track piece fenced round its footprint, a tower's base
        bool paved_under = false;                ///< A track piece whose footprint is paved, a tower's base
        bool flows = false;                      ///< A track piece water flows along (water/flow.hpp)
        PathFeature feature = PathFeature::None; ///< What a path feature is for
        std::optional<f32> water_capacity { };   ///< A flower bed's water when full; none for what is not watered
        bool no_entry = false;                   ///< A sign that can be set to forbid entry
        bool ground_height = true;               ///< On the ground, it stands at the ground's height there
        bool fits_ground = false;                ///< A plant on the ground, its shape bends to follow it
        PathRules path_rules { };                ///< Which paths a path item may stand on
        bool holds_ground = false;               ///< A ride, stall or the like the ground under is not reshaped
        std::array<i32, 3> default_colours { };  ///< Colours it takes when nothing names its own
        /// For rides fenced round an outline, not their whole footprint: per square, row by row (X fastest),
        /// whether it is inside the outline. Empty for every other item.
        std::vector<bool> fence_outline;
        std::optional<support::SupportFootprint> supports; ///< What it asks of the columns under it
        /// Per square, row by row (X fastest): the lowest level over its base it fills solid and the one over the highest, or
        /// nothing where nothing collides.
        std::vector<std::optional<std::array<i32, 2>>> solid;
        std::vector<ModelLevel> levels; ///< Finest first, never empty
        /// How it looks once vandals have broken it, level for level as `levels`: the visual the item lists
        /// named after it with "_Broken" (a bench has one, a bin or a lamp not). Empty when it has none.
        std::vector<ModelLevel> broken_levels;
        /// How it looks worn but whole, level for level as `levels`: the visual it lists ending "Damage1" (an enclosure
        /// fence's panel has one, then "Damage2" for broken through, taken as its broken look). Empty when it has none.
        std::vector<ModelLevel> damaged_levels;
        /// How it looks over a step in the ground, level for level as `levels`: the visual named as its first with a
        /// "2" after (an enclosure fence's pieces have one). Empty when it has none.
        std::vector<ModelLevel> step_levels;
        i32 price = 0;        ///< To build one, hundredths of the currency unit
        i32 removal_cost = 0; ///< To pull one down, hundredths; below zero it pays back
        /// Of an animated model, the length in seconds of each animation its finest level lists, in the order
        /// listed; 0 for one that cannot be read. Flat rides list theirs as standing, starting, running and
        /// stopping.
        std::vector<f32> animation_seconds;
        std::vector<std::string> animation_names; ///< Of those animations, in the same order
        /// Where each rider sits, model space, by seat number, from the first level with seats.
        std::vector<glm::mat4> seat_places;
        /// Of a model its bones move: the bones and their motions, from the first level listing motions,
        /// whose vertices each name the bones that move them.
        std::optional<BoneRig> rig;
        usize rig_level = 0;
        std::vector<i32> seat_bones; ///< By seat number, the rig's bone the seat is, when it has one
        /// Of a water cannon: the rig's bones that aim it.
        struct AimBones
        {
            i32 turret { }; ///< Its gun, which turns to aim
            i32 nozzle { }; ///< At its muzzle
        };
        std::optional<AimBones> aim_bones;
        /// Of a jumping fountain: its nozzles, points named kNozzle and more, model space.
        std::vector<glm::vec3> nozzles;
        /// Of a shape loaded on its own (ModelLoader::load_shape): its named points, model space, as it names them.
        std::vector<std::pair<std::string, glm::mat4>> marks;
        /// Of a flat ride, its own fixed cameras, bones named "camera" and a number: model space, by number,
        /// looking along +Z with +Y up, and the rig's bone each is, when it has one. Of a photo section of track,
        /// the points so named beside it that photograph its riders.
        std::vector<glm::mat4> view_places;
        std::vector<i32> view_bones;
        /// Of a car whose riders sit on an arm: the arm's joints at rest, model space, from the base out. The
        /// first turns about its own up, the others about their own sideways.
        std::vector<glm::mat4> arm_joints;
        /// Of a car whose moving part swings about one line, or is held level about it (its furthest turn 0), or spins
        /// about its up: that part, drawn apart.
        std::optional<CarPart> car_part;
        /// Of a car with a second part spinning on `car_part`, as a sky rider's seat on its arm: that part, drawn apart
        /// after it.
        std::optional<CarPart> second_car_part;
        /// Of a car with a part spinning on it (then drawn apart as `car_part`), or that spins whole (no `car_part`):
        /// how it spins.
        std::optional<CarSpin> car_spin;
        /// Of a car with bones named "carfront" and "carrear" at its ends: how it sits on its track. Its wheels
        /// are its wheel bones, or both midway between its ends, on its own centre line, where it has none.
        std::optional<CarFit> car_fit;
        /// Of a lift car: the track it carries, in its own space from where a train boards it to where it is let
        /// go, from the rails named after its train with "L_spline" and "R_spline"; and up for it at each point.
        std::vector<glm::vec3> carried { };
        std::vector<glm::vec3> carried_ups { };
        /// Of a car that rides through water: its bones named "watersplash" or "wake", a strength ("low", "med",
        /// "high") and a number.
        std::vector<SplashPoint> splash_points;
        /// Of a car a rider can look out of: the eyes of each kind of camera it has, by RideEye, model space,
        /// looking along +Z with +Y up, as its camera bones have them. A car hung under its track has them
        /// turned over. Its nose's are the front seat's where it has no nose camera.
        std::array<std::optional<glm::mat4>, 3> ride_eyes;
        bool ride_eyes_on_part = false;  ///< They are on `car_part`, so move with it
        ovl::RideCameraTuning ride_look; ///< How they move, as the car's train sets it
        /// What it is heard making as it moves (audio/sound_scripts.hpp): per entry of its item's sound table, the
        /// sounds one of which plays, by name, and a script for each of its animations in the order listed.
        struct Sound
        {
            std::vector<std::string> names { };
            std::vector<std::vector<ovl::SoundStep>> scripts { };
        };
        std::vector<Sound> sounds;
        ovl::BoatHandling boat_handling; ///< How it handles out on open water, as the car's train sets it
        f32 mass = 0;                    ///< Of a car, kilograms, empty
        f32 rolling = 0;                 ///< Of a car, how its train is held back, as the train's file has it (ovl::RideTrain)
        f32 resting = 0;
        f32 air = 0;
        /// Of a pool slide's car, how it swings in the trough, how far up from the car's origin its shape's
        /// pivot stands, the point it is drawn swung about, and how far the swinging shape hangs under it: the
        /// height of that shape's own pivot (a car of one shape, its car's).
        std::optional<ovl::TroughRide> trough;
        f32 swing_pivot = 0;
        f32 swing_arm = 0;
        /// Of a car that is itself a stand-in rider, a dummy with a bone of that name, shown riding while the ride is
        /// tested: a real rider takes its place, so it is not drawn under one.
        bool stand_in = false;
        /// Of a pool slide's open end piece, where its water pours off: the ends of its water's two edges.
        std::optional<SlidePour> pour;
        /// Of a rowing boat whose rig moves its oars: its motions rowing straight on, turning to its left and to
        /// its right (ovl::RideCar::rowing).
        std::optional<std::array<usize, 3>> rowing;
        /// Of a ride's car, how long its doors take to open at a station, its restraints to open, its restraints to
        /// close and its doors to close, seconds: its motions for them (ovl::RideCar::station_motions); 0 for none.
        std::array<f32, 4> station_motions { };
        /// Of a flat ride, the walkways its riders take to and from their seats, model space; empty for most.
        ride::Walkways walkways;
        /// The lamps it carries, from the finest level that marks any (see model_lights.hpp). A lamp on a bone
        /// names the rig's bone, or the arm's joint for a car on an arm.
        std::vector<ModelLight> lights;
        /// The particle effects it shows, found as its lamps are.
        std::vector<ModelEffect> effects;
        /// Of a firework launcher, its tubes, found as its lamps are.
        std::vector<ModelEffect> tubes;
        /// Of a stall or a ride's entrance, where its seller stands, model space, facing +Z: its point or bone
        /// named "vendor".
        std::optional<glm::mat4> vendor_place;
        /// Of an animal house, the middle of its door, model space: of its points whose names start with "door", one
        /// for each leaf, at the finest level with any.
        std::optional<glm::vec3> door_place;
    };

    /// How many pieces of `model` are drawn apart from it, each moved on its own: its arm's joints, or its car's
    /// moving parts.
    [[nodiscard]] usize pieces_apart(const ObjectModel* model);

    /// The colour slots any picture of `model` recolours, at any level (bit k: slot k).
    [[nodiscard]] u32 colour_slots(const ObjectModel* model);

    /// How far an item's levels reach, as shares of the distances its model gives them: `detail` for every level
    /// but the last, so how long the finer levels hold, and `distance` for the last, beyond which it is not drawn.
    /// Walls and fences, which can run long, take their last level from `walls_coarse_beyond` on, in world units,
    /// when it is given (the Geometry imposter distance option).
    struct LevelScale
    {
        f32 detail = 1;
        f32 distance = 1;
        std::optional<f32> walls_coarse_beyond { };

        bool operator==(const LevelScale&) const = default;
    };
    /// By DetailKind.
    using LevelScales = std::array<LevelScale, kDetailKinds>;
    /// Every kind at the distances its models give.
    inline constexpr LevelScales kUnscaledLevels { };

    /// How far level `level` of `model` reaches with `scale`; never past where the last level ends.
    [[nodiscard]] f32 level_reach(const ObjectModel* model, usize level, LevelScale scale);

    /// The level of `model` to draw at `distance` with `scale`: the first that reaches that far. Nothing when the
    /// item is too far away for all of them.
    [[nodiscard]] std::optional<usize> level_at(const ObjectModel* model, f32 distance, LevelScale scale = { });

    using ModelPictures = std::map<std::string, PaletteImage, std::less<>>;

    /// Key of the picture given to parts drawn as water: their texture style is SIWater and the texture they
    /// name is in no file, so the look is ours.
    inline constexpr std::string_view kWaterPicture = "rct3pp:water";

    /// A water cannon's bones: its gun, which turns to aim, and the nozzle ahead of it the water leaves from.
    inline constexpr std::string_view kCannonTurret = "ik_watergunturret";
    inline constexpr std::string_view kCannonNozzle = "nozzle";
    /// How a jumping fountain's nozzle points are named: this and a word for the corner.
    inline constexpr std::string_view kNozzle = "noz";

    /// Key of the picture given to chrome parts: their look is the surroundings mirrored in them, which the
    /// scene draws from the install's chrome picture, whatever texture they name (most name none in any file).
    inline constexpr std::string_view kChromePicture = "rct3pp:chrome";

    /// Whether texture style `style` draws a mirror-like chrome surface whose own texture is not read
    /// (SIOpaqueChrome). The kinds that read theirs, for holes (SIAlphaMaskChrome) or to multiply
    /// (SIOpaqueChromeModulate), are not: they draw as that texture.
    [[nodiscard]] bool chrome_style(std::string_view style);

    /// Keys given to parts painted like the ground they stand on, such as the terrain blocks: they name no
    /// picture of their own but these two, one for the land's surface and one for its cliffs. The object mesh
    /// gives them the pictures of the tile under the object (see object/mesh.hpp).
    inline constexpr std::string_view kGroundSurfaceTexture = "useterraintexture";
    inline constexpr std::string_view kGroundCliffTexture = "useclifftexture";
    inline constexpr std::string_view kGroundSurfacePicture = "rct3pp:ground surface";
    inline constexpr std::string_view kGroundCliffPicture = "rct3pp:ground cliff";

    /// How far those parts are lifted: they lie on the basin they fill, and would fight it for depth. Our own
    /// value, small enough not to show.
    inline constexpr f32 kWaterLift = 0.03f;

    /// A see-through, faintly rippled picture for those parts, in the colour of the park's lakes, its ripples
    /// as they are `seconds` on. It tiles at any time.
    [[nodiscard]] PaletteImage water_picture(f32 seconds = 0);

    /// Loads models through an asset index, reading each overlay once. Keep it while loading a park's models,
    /// then drop it to free the files.
    class ModelLoader
    {
    public:
        explicit ModelLoader(const AssetIndex* index);
        ~ModelLoader();
        ModelLoader(const ModelLoader&) = delete;
        ModelLoader& operator=(const ModelLoader&) = delete;

        /// The model of the scenery item `symbol` (its name without the tag), looked for in the overlay the
        /// park names (`overlay`) first. `modelled_plants` picks the item's last readable visual instead of
        /// its first. With no such item, the visual of that name, drawn as it is. Nothing when the item or
        /// every level it could show is missing.
        [[nodiscard]] std::optional<ObjectModel> load(std::string_view symbol, std::string_view overlay, bool modelled_plants = true);

        /// The model of car `slot` (0 to 5) of the ride train `train` (its name without the tag), looked for in
        /// `overlay` first. Nothing when the train, the car or every level of its visual is missing.
        [[nodiscard]] std::optional<ObjectModel> load_car(std::string_view train, std::string_view overlay, usize slot);

        /// A model of the one static shape `shape` (its name without the tag), as carried items are drawn,
        /// looked for in `overlay` first. Nothing when it is missing.
        [[nodiscard]] std::optional<ObjectModel> load_shape(std::string_view shape, std::string_view overlay);

        /// Gives the first part of `model`, a carried item's shape, the picture of texture `name`, looked for in
        /// `overlay` first: an item that names a picture of its own wears it there. False, and nothing changed, when
        /// the picture is missing.
        bool retexture_first_part(ObjectModel* model, std::string_view name, std::string_view overlay);

        /// The pictures the loaded models' parts name, by key.
        [[nodiscard]] const ModelPictures& pictures() const
        {
            return pictures_;
        }

    private:
        struct Files;

        const AssetIndex& index_;
        std::unique_ptr<Files> files_;
        ModelPictures pictures_;
        std::map<std::string, bool, std::less<>> tried_pictures_;

        std::string texture_key(std::string_view name, std::string_view near);
        /// Gives `part` the picture of texture `name` near `near`, or the water picture when `style` asks for it.
        void set_texture(ModelPart* part, std::string_view name, std::string_view style, std::string_view near);
        /// Adds the levels of `visual`, held in the file at `visual_path`, to `model`.
        void add_levels(ObjectModel* model, const ovl::SceneryVisual* visual, std::string_view visual_path);
        /// Adds the meshes of static shape `name`, looked for near `near`, to `level`; false when it is missing.
        const ovl::StaticShape* add_static(ModelLevel* level, std::string_view name, std::string_view near);
        /// Adds to every level of `model` the water running down it, when it is a track piece of the file at
        /// `path` that carries water (see water/flow.hpp).
        void add_flow(ObjectModel* model, std::string_view symbol, std::string_view path);
    };

} // namespace rct3::park::object