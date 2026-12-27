// SPDX-License-Identifier: GPL-3.0-or-later
//
// The park's placed objects as meshes: every visible object's model, at the level of detail its distance
// from the viewer calls for, moved to where it stands, lit by the same fixed sun as the ground, and grouped
// into batches by picture, colours and blending. Batches come opaque first, then cut-out, then
// see-through, which is the order to draw them in. Shapes and billboards are built apart: shapes only
// change when an object's level does, billboards whenever the viewer moves. Which billboards there are and
// how they are batched also only changes with the levels, so billboards are gathered then, and only turned
// when the viewer moves.
//
// Parts painted like the ground (kGroundSurfacePicture, kGroundCliffPicture) take the surface or cliff picture
// of the tile under the object's anchor, by its ground key (ground/textures.hpp), and are laid on it as the
// terrain is: tops by their place on the map, sides by their place along the face and their height, so they
// meet the ground round them without a seam.
#pragma once

#include "core/empty.hpp"
#include "core/types.hpp"
#include "park/lamp_grid.hpp"
#include "park/object/models.hpp"
#include "park/terrain_mesh.hpp"
#include "save/model/world.hpp"

#include <cstdint>
#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::park::object
{

    /// A run of `count` indices from `first` painted with one picture in one set of colours, blended one way.
    struct ObjectBatch
    {
        std::string texture; ///< The painted picture's name (see painted_name)
        std::string picture; ///< Key of the picture it is painted from
        FlexiColours colours { };
        PartBlend blend = PartBlend::Opaque;
        u32 first = 0;
        u32 count = 0;
        bool one_sided = false; ///< Drawn only from the side its triangles face (see ModelPart)
        i32 chain = 0;          ///< Of a lift's chain parts, their run (see Chains); 0 for the rest
    };

    struct ObjectMesh
    {
        std::vector<GroundVertex> vertices;
        std::vector<u32> indices;
        std::vector<ObjectBatch> batches;
        std::vector<u32> owners; ///< By vertex, the index of the object it belongs to
        usize drawn = 0;
        usize missing = 0; ///< Visible objects without a model
    };

    /// A model's key, "overlay|symbol", as its two parts: finding a model by it builds no string.
    struct ModelRef
    {
        std::string_view overlay { };
        std::string_view symbol { };
    };

    /// Orders model keys as strings, and a ModelRef as the key it stands for.
    struct ModelKeyOrder
    {
        using is_transparent = void;
        bool operator()(std::string_view a, std::string_view b) const noexcept
        {
            return a < b;
        }
        bool operator()(ModelRef a, std::string_view b) const noexcept;
        bool operator()(std::string_view a, ModelRef b) const noexcept;
    };

    using ObjectModels = std::map<std::string, ObjectModel, ModelKeyOrder>;
    /// Colours to paint some objects in instead of the ones they picked, by object id.
    using ColourOverrides = std::map<u64, FlexiColours>;
    /// How much some objects' shapes rise per park unit along x and z away from their anchors, by object
    /// id, so a straight piece such as a fence panel follows a slope. Upright lines stay upright.
    using Leans = std::map<u64, glm::vec2>;
    /// The whole transform from model to park of some objects, by object id, for built pieces placed off
    /// the tile grid, turned any way or stretched (see support/columns.hpp). Others stand by their tile.
    using Fitted = std::map<u64, glm::mat4>;
    /// The run of the lift chains some objects show, by object id: their ride's place in the ride list plus 1,
    /// negative when the piece is laid against its section's own way (chain_lifts.hpp).
    using Chains = std::map<u64, i32>;
    /// How a piece's flowing water fades along it, by whether the pieces before and after it carry water: in from
    /// nothing where the piece before is dry, out to nothing where the piece after is, so the water seems to start
    /// and stop rather than being cut off. A pool slide's open end keeps its water to the last stretch of it.
    struct FlowFade
    {
        bool in = false;  ///< Rises from nothing at its start
        bool out = false; ///< Falls to nothing at its end
        bool end = false; ///< Falls to nothing over the last stretch between its water's nodes
    };
    /// How some objects' flowing water fades along it, by object id (water/flow.hpp).
    using FlowFades = std::map<u64, FlowFade>;
    /// Objects by id, worn or broken (by vandals, or animals for a fence); those with such a look are drawn with it.
    using Broken = std::set<u64>;

    /// The level each object is drawn at, by its index; kNotDrawn for hidden objects, objects without a model
    /// and objects too far away.
    using ObjectLevels = std::vector<i8>;
    inline constexpr i8 kNotDrawn = -1;

    /// The key `object`'s model is kept by: its overlay and its symbol.
    [[nodiscard]] std::string model_key(const save::model::PlacedObject* object);
    /// The same key, to look a model up by without building it.
    [[nodiscard]] ModelRef model_ref(const save::model::PlacedObject* object);

    /// Where `object` stands in the world, model to world: as `fitted` has it, else as its model places it.
    [[nodiscard]] glm::mat4 placed_transform(const save::model::PlacedObject* object, const ObjectModel* model, const save::model::TerrainGrid* grid, const Fitted* fitted = &core::kEmpty<Fitted>);

    /// Where each placed object stands and the model it is drawn with, kept from one change of the objects to
    /// the next: looking a model up by its key is most of the cost, so it is done again only for objects whose
    /// key changed, or that had no model while more were loaded.
    struct ObjectPlaces
    {
        std::vector<std::string> keys { };          ///< Each object's model key when it was looked up
        std::vector<const ObjectModel*> models { }; ///< Null where there is none
        std::vector<glm::mat4> transforms { };      ///< As placed_transform gives them
        usize model_count = 0;                      ///< Of the models when they were looked up
    };

    /// Brings `places` up to date with `objects`; the indices, rising, of those whose model or place changed.
    std::vector<usize> update_places(ObjectPlaces* places, std::span<const save::model::PlacedObject> objects, const ObjectModels* models, const save::model::TerrainGrid* grid, const Fitted* fitted);

    /// Where each object's model origin lands in the park, by index.
    [[nodiscard]] std::vector<glm::vec3> object_anchors(std::span<const save::model::PlacedObject> objects, const ObjectModels* models, const save::model::TerrainGrid* grid, const Fitted* fitted = &core::kEmpty<Fitted>);

    /// The lamps the objects' models carry, placed in the park, in the colour each names or each object's slot
    /// gives (of its light colours where it has them), at full strength. Each object stands at `places` by index when given (moving ride cars), else
    /// where it was placed, and has the model `found` gives by index when given, else the one `models` has.
    /// Hidden objects are left out.
    /// shortcut: lamps on bones stand where the bone rests, so a turning ride's or an arm's lamps stay put;
    /// move them with the bones once ride lighting at night shows it.
    [[nodiscard]] std::vector<Lamp> object_lamps(std::span<const save::model::PlacedObject> objects, const ObjectModels* models, const save::model::TerrainGrid* grid, const Fitted* fitted = &core::kEmpty<Fitted>, std::span<const glm::mat4> places = { }, std::span<const ObjectModel* const> found = { });

    /// A particle effect a placed object shows.
    struct PlacedEffect
    {
        std::string_view effect { }; ///< As ModelEffect::effect, a view into the model
        glm::vec3 position { 0.0f };
        glm::mat3 axes { 1.0f }; ///< Its second column the way it points
        usize object_index = 0;
        f32 size = 1; ///< Times the sizes its particles have in the effect
    };

    /// The particle effects the objects' models show, placed in the park as object_lamps places lamps.
    /// shortcut: effects on bones stand where the bone rests, as lamps do.
    [[nodiscard]] std::vector<PlacedEffect> object_effects(std::span<const save::model::PlacedObject> objects, const ObjectModels* models, const save::model::TerrainGrid* grid, const Fitted* fitted = &core::kEmpty<Fitted>, std::span<const glm::mat4> places = { }, std::span<const ObjectModel* const> found = { });

    /// Where a firework shell leaves tube `tube` of `model` standing at `placed`, its second axis the way the shell
    /// flies. Tubes past the model's last start again at its first; a model with none fires straight up from its
    /// origin.
    [[nodiscard]] PlacedEffect launch_point(const glm::mat4* placed, const ObjectModel* model, usize tube);

    /// The level of each object seen from `eye`, its models' distances scaled for its kind by `scales`.
    [[nodiscard]] ObjectLevels object_levels(std::span<const save::model::PlacedObject> objects, const ObjectModels* models, std::span<const glm::vec3> anchors, glm::vec3 eye, const LevelScales* scales = &kUnscaledLevels);

    /// How far round a crossing objects are already drawn as crossing, as a share of its distance, so ones the
    /// eye reaches between two looks at the levels are ready.
    inline constexpr f32 kCrossMargin = 0.1f;

    /// The levels objects are drawn at from some eye. Objects near the edge of a level are drawn at two levels
    /// at once, and cross from the finer to the coarser as the eye's distance runs through their band.
    struct LevelPlan
    {
        ObjectLevels steady;              ///< Drawn whole at one level; kNotDrawn for crossing objects
        ObjectLevels finer;               ///< Crossing objects at their finer level, kNotDrawn for the others
        ObjectLevels coarser;             ///< At their coarser level; kNotDrawn too past the last level
        std::vector<glm::vec2> bands { }; ///< By object: the distances its crossing starts and ends at

        bool operator==(const LevelPlan&) const = default;
    };

    /// The plan for `objects` seen from `eye`, its models' distances scaled for its kind by `scales`. An object starts crossing
    /// into the next level `band` of a level's farthest distance before it, as the eye draws away, and is wholly
    /// at the next level at the distance itself; with `band` 0, objects jump from level to level.
    [[nodiscard]] LevelPlan plan_levels(std::span<const save::model::PlacedObject> objects, const ObjectModels* models, std::span<const glm::vec3> anchors, glm::vec3 eye, f32 band, const LevelScales* scales = &kUnscaledLevels);

    /// The shapes of the objects at `levels` (by index; when it does not cover every object, each is drawn at
    /// its finest level), leaning those in `leans`, those in `broken`, `damaged` and `stepped` drawn so. Billboard levels are left out.
    [[nodiscard]] ObjectMesh object_mesh(
        std::span<const save::model::PlacedObject> objects, const ObjectModels* models, const save::model::TerrainGrid* grid, std::span<const i8> levels = { }, const ColourOverrides* overrides = &core::kEmpty<ColourOverrides>, const Leans* leans = &core::kEmpty<Leans>, const Fitted* fitted = &core::kEmpty<Fitted>, const Broken* broken = &core::kEmpty<Broken>, const Chains* chains = &core::kEmpty<Chains>, const FlowFades* fades = &core::kEmpty<FlowFades>, const Broken* damaged = &core::kEmpty<Broken>,
        const Broken* stepped = &core::kEmpty<Broken>);

    /// Where a billboard stands and how big it is. Its four corners are the next four vertices of the mesh.
    struct BillboardStand
    {
        glm::vec3 base { 0.0f }; ///< Middle of its bottom edge
        f32 half_width = 0;
        f32 height = 0;
    };

    /// Billboards batched and painted, waiting to be turned to a viewer.
    struct Billboards
    {
        ObjectMesh mesh;                    ///< Corners are placed by face_billboards
        std::vector<BillboardStand> stands; ///< In the order of the mesh's corners
    };

    /// The billboards of the objects at `levels`, each standing on its anchor, not yet turned.
    [[nodiscard]] Billboards gather_billboards(std::span<const save::model::PlacedObject> objects, const ObjectModels* models, std::span<const glm::vec3> anchors, std::span<const i8> levels, const ColourOverrides* overrides = &core::kEmpty<ColourOverrides>);

    /// Places the corners of `boards` so each faces `eye`, turning only round the upright.
    void face_billboards(Billboards* boards, glm::vec3 eye);

    /// The billboards of the objects at `levels`, each standing on its anchor and turned to face `eye`.
    [[nodiscard]] ObjectMesh billboard_mesh(std::span<const save::model::PlacedObject> objects, const ObjectModels* models, std::span<const glm::vec3> anchors, std::span<const i8> levels, glm::vec3 eye, const ColourOverrides* overrides = &core::kEmpty<ColourOverrides>);

    /// The painted pictures `batches` draw with, by their names. Batches whose picture is missing get none.
    [[nodiscard]] std::map<std::string, ovl::texture::RgbaImage, std::less<>> paint_batches(std::span<const ObjectBatch> batches, const ModelPictures* pictures);

} // namespace rct3::park::object