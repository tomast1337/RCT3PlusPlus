// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/object/models.hpp"

#include "core/types.hpp"
#include "math/portable.hpp"
#include "ovl/bone_anim.hpp"
#include "ovl/bone_shape.hpp"
#include "ovl/flexi_texture.hpp"
#include "ovl/overlay.hpp"
#include "ovl/ride_car.hpp"
#include "ovl/ride_train.hpp"
#include "ovl/scenery_item.hpp"
#include "ovl/scenery_visual.hpp"
#include "ovl/spline.hpp"
#include "ovl/static_shape.hpp"
#include "ovl/track_section.hpp"
#include "park/item_category.hpp"
#include "park/terrain_mesh.hpp"
#include "park/track/pieces.hpp"
#include "park/water/flow.hpp"
#include "strings/ascii.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <format>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <limits>
#include <map>
#include <ranges>
#include <span>
#include <utility>

namespace rct3::park::object
{

    namespace
    {

        constexpr std::string_view kItemTag = ":sid";
        /// A footprint square's flag for a square things collide with.
        constexpr u32 kSquareSolid = 0x1;
        constexpr std::string_view kVisualTag = ":svd";
        constexpr std::string_view kStaticTag = ":shs";
        constexpr std::string_view kBoneTag = ":bsh";
        constexpr std::string_view kAnimTag = ":ban";
        constexpr std::string_view kTextureTag = ":ftx";
        constexpr std::string_view kTrainTag = ":rit";
        constexpr std::string_view kCarTag = ":ric";

        /// Entries of an overlay by symbol name, whatever its case: items name visuals, shapes and textures
        /// without always spelling them as the files that hold them do.
        template<typename T> using ByName = std::map<std::string_view, T, strings::LessIgnoringCase>;

        /// One overlay and what has been read from it, by symbol name. Views point into the overlay.
        struct OpenFile
        {
            ovl::Overlay overlay;
            std::optional<ByName<ovl::SceneryItem>> items;
            std::optional<ByName<ovl::SceneryVisual>> visuals;
            std::optional<ByName<ovl::StaticShape>> statics;
            std::optional<ByName<ovl::BoneShape>> bones;
            std::optional<ByName<ovl::BoneAnim>> anims;
            std::optional<ByName<ovl::FlexiTexture>> textures;
            std::optional<ByName<ovl::RideTrain>> trains;
            std::optional<ByName<ovl::RideCar>> cars;
            std::optional<ByName<ovl::TrackSection>> sections;
            std::optional<ByName<ovl::Spline>> splines;
        };

        /// Every readable entry of both parts, read the first time it is asked for.
        template<typename T, typename Read> const ByName<T>& entries(std::optional<ByName<T>>& cache, const ovl::Overlay* overlay, Read&& read)
        {
            if (!cache)
            {
                cache.emplace();
                for (const auto part : { core::maybe(&overlay->common()), overlay->unique() })
                {
                    if (!part)
                        continue;
                    for (auto& [name, value] : read(*overlay, *part))
                    {
                        if (value)
                            cache->emplace(name, std::move(*value));
                    }
                }
            }
            return *cache;
        }

        template<typename T> const T* lookup(const ByName<T>& map, std::string_view name)
        {
            const auto it = map.find(name);
            return it == map.end() ? nullptr : &it->second;
        }

        /// A mesh's sides value for drawing only the front of its triangles; 1 draws both. Of the shapes in the
        /// install, those marked so face the way their normals point all but 0.2% of the time, the rest 0.4.
        constexpr u32 kFrontOnly = 3;

        template<typename Mesh, typename Index> ModelPart part_of(const Mesh& mesh, Index&& index)
        {
            ModelPart part;
            part.blend = part_blend(mesh.transparency, mesh.style);
            part.one_sided = mesh.sides == kFrontOnly;
            part.vertices.reserve(mesh.vertex_count);
            for (usize i = 0; i < mesh.vertex_count; ++i)
            {
                const auto v = mesh.vertex(i);
                part.vertices.push_back({ { v.position[0], v.position[1], v.position[2] }, { v.normal[0], v.normal[1], v.normal[2] }, { v.texcoord[0], v.texcoord[1] } });
                if constexpr (requires { v.weights; })
                {
                    part.vertices.back().bones = v.bones;
                    part.vertices.back().weights = v.weights;
                }
            }
            part.indices.reserve(mesh.index_count);
            for (usize i = 0; i + 2 < mesh.index_count; i += 3)
            {
                const u32 a = index(mesh, i);
                const u32 b = index(mesh, i + 1);
                const u32 c = index(mesh, i + 2);
                if (a >= mesh.vertex_count || b >= mesh.vertex_count || c >= mesh.vertex_count)
                    continue;
                part.indices.insert(part.indices.end(), { a, b, c });
            }
            return part;
        }

        std::string tagged(std::string_view name, std::string_view tag)
        {
            return std::string(name) + std::string(tag);
        }

    } // namespace

    struct ModelLoader::Files
    {
        const AssetIndex& index;
        std::map<std::string, std::unique_ptr<OpenFile>, std::less<>> open;

        OpenFile* get(std::string_view path)
        {
            auto it = open.find(path);
            if (it == open.end())
            {
                const std::filesystem::path overlay_path = index.file(path);
                auto overlay = ovl::Overlay::load(&overlay_path);
                std::unique_ptr<OpenFile> file;
                if (overlay)
                    file = std::make_unique<OpenFile>(OpenFile { std::move(*overlay), { }, { }, { }, { }, { }, { }, { }, { }, { }, { } });
                it = open.emplace(std::string(path), std::move(file)).first;
            }
            return it->second.get();
        }

        /// The file holding `symbol` nearest to `near`, one inside the folder `inside` first, with its path.
        /// Nothing when none does.
        std::optional<std::pair<std::string, OpenFile*>> holding(std::string_view symbol, std::string_view near, std::string_view inside = { })
        {
            const auto path = index.find(symbol, near, inside);
            if (!path)
                return std::nullopt;
            OpenFile* file = get(*path);
            if (file == nullptr)
                return std::nullopt;
            return std::pair { *path, file };
        }
    };

    namespace
    {

        template<typename T> std::vector<std::pair<std::string_view, std::optional<T>>> pairs(auto&& items, auto member)
        {
            std::vector<std::pair<std::string_view, std::optional<T>>> out;
            out.reserve(items.size());
            for (auto& item : items)
                out.emplace_back(item.name, std::move(item.*member));
            return out;
        }

        const ovl::SceneryItem* item_in(OpenFile* f, std::string_view name)
        {
            return lookup(entries(f->items, &f->overlay, [](const ovl::Overlay& o, const ovl::Part& p) { return pairs<ovl::SceneryItem>(ovl::read_scenery_items(&o, &p), &ovl::SceneryItemEntry::item); }), name);
        }
        const ovl::SceneryVisual* visual_in(OpenFile* f, std::string_view name)
        {
            return lookup(entries(f->visuals, &f->overlay, [](const ovl::Overlay& o, const ovl::Part& p) { return pairs<ovl::SceneryVisual>(ovl::read_scenery_visuals(&o, &p), &ovl::SceneryVisualItem::visual); }), name);
        }
        const ovl::StaticShape* static_in(OpenFile* f, std::string_view name)
        {
            return lookup(entries(f->statics, &f->overlay, [](const ovl::Overlay& o, const ovl::Part& p) { return pairs<ovl::StaticShape>(ovl::read_static_shapes(&o, &p), &ovl::StaticShapeItem::shape); }), name);
        }
        const ovl::BoneShape* bone_in(OpenFile* f, std::string_view name)
        {
            return lookup(entries(f->bones, &f->overlay, [](const ovl::Overlay& o, const ovl::Part& p) { return pairs<ovl::BoneShape>(ovl::read_bone_shapes(&o, &p), &ovl::BoneShapeItem::shape); }), name);
        }
        const ovl::BoneAnim* anim_in(OpenFile* f, std::string_view name)
        {
            return lookup(entries(f->anims, &f->overlay, [](const ovl::Overlay& o, const ovl::Part& p) { return pairs<ovl::BoneAnim>(ovl::read_bone_anims(&o, &p), &ovl::BoneAnimItem::anim); }), name);
        }

        constexpr std::string_view kSeat = "peep";     ///< A bone so named and numbered is where a rider sits
        constexpr std::string_view kView = "camera";   ///< And so a fixed camera on a ride
        constexpr std::string_view kVendor = "vendor"; ///< A point or bone so named is where a seller stands
        constexpr std::string_view kDoor = "door";     ///< Points whose names start so mark the leaves of an animal house's door

        /// Whether `name` is `kind` and a number.
        bool is_numbered(std::string_view name, std::string_view kind)
        {
            return name.size() > kind.size() && strings::equals_ignoring_case(name.substr(0, kind.size()), kind) && std::ranges::all_of(name.substr(kind.size()), [](char c) { return c >= '0' && c <= '9'; });
        }

        /// The bones named `kind` and a number, by their place in the shape, in number order.
        std::vector<i32> numbered_bones(const ovl::BoneShape* shape, std::string_view kind)
        {
            std::vector<std::pair<i32, i32>> found;
            for (usize b = 0; b < shape->bones.size(); ++b)
                if (is_numbered(shape->bones[b].name, kind))
                    found.emplace_back(std::stoi(std::string(shape->bones[b].name.substr(kind.size()))), static_cast<i32>(b));
            std::ranges::sort(found);
            std::vector<i32> out;
            for (const auto& f : found)
                out.push_back(f.second);
            return out;
        }

        /// The places of the bones named `kind` and a number, model space, in number order.
        std::vector<glm::mat4> numbered_places(const ovl::BoneShape* shape, std::string_view kind)
        {
            std::vector<glm::mat4> out;
            for (const i32 b : numbered_bones(shape, kind))
            {
                // Row vectors in rows read as glm's columns: the same transform, for column vectors.
                glm::mat4 place { 1.0f };
                for (glm::length_t c = 0; c < 4; ++c)
                    for (glm::length_t r = 0; r < 4; ++r)
                        place[c][r] = shape->bones[static_cast<usize>(b)].world[static_cast<usize>(c * 4 + r)];
                out.push_back(place);
            }
            return out;
        }

        glm::mat4 column_matrix(const std::array<f32, 16>* rows)
        {
            // Row vectors in rows read as glm's columns: the same transform, for column vectors.
            glm::mat4 m { 1.0f };
            for (glm::length_t c = 0; c < 4; ++c)
                for (glm::length_t r = 0; r < 4; ++r)
                    m[c][r] = (*rows)[static_cast<usize>(c * 4 + r)];
            return m;
        }

        /// The rig of `shape`, without motions.
        BoneRig rig_of(const ovl::BoneShape* shape)
        {
            BoneRig rig;
            for (const ovl::Bone& b : shape->bones)
            {
                rig.parents.push_back(b.parent);
                rig.rest_local.push_back(column_matrix(&b.local));
                rig.rest_world.push_back(column_matrix(&b.world));
            }
            return rig;
        }

        /// How `anim` moves the bones of `shape`, matched by name.
        BoneMotion motion_of(const ovl::BoneShape* shape, const ovl::BoneAnim* anim)
        {
            BoneMotion m;
            m.seconds = anim->duration;
            m.positions.resize(shape->bones.size());
            m.rotations.resize(shape->bones.size());
            const auto keys = [](std::span<const ovl::BoneKeyframe> frames) {
                BoneKeys k;
                for (const ovl::BoneKeyframe& f : frames)
                {
                    k.times.push_back(f.time);
                    k.values.emplace_back(f.value[0], f.value[1], f.value[2]);
                }
                return k;
            };
            for (const ovl::BoneTrack& track : anim->bones)
            {
                const auto bone = std::ranges::find(shape->bones, track.name, &ovl::Bone::name);
                if (bone == shape->bones.end())
                    continue;
                const auto b = static_cast<usize>(bone - shape->bones.begin());
                m.positions[b] = keys(track.positions);
                m.rotations[b] = keys(track.rotations);
            }
            return m;
        }

        /// `mesh` as one part per bone, each part taking the triangles whose first corner that bone carries most.
        /// shortcut: a corner shared by bones follows the one with most weight, upgrade if an arm's joints show
        /// seams.
        std::vector<ModelPart> parts_by_bone(ModelPart whole)
        {
            std::vector<i32> carrier(whole.vertices.size(), 0);
            for (usize i = 0; i < carrier.size(); ++i)
            {
                const ModelVertex& v = whole.vertices[i];
                carrier[i] = v.bones[static_cast<usize>(std::ranges::max_element(v.weights) - v.weights.begin())];
            }
            std::map<i32, std::pair<ModelPart, std::vector<u32>>> by_bone;
            for (usize t = 0; t + 2 < whole.indices.size(); t += 3)
            {
                const i32 bone = carrier[whole.indices[t]];
                auto [at, added] = by_bone.try_emplace(bone);
                auto& [part, remap] = at->second;
                if (added)
                {
                    part.texture = whole.texture;
                    part.slots = whole.slots;
                    part.blend = whole.blend;
                    part.board = whole.board;
                    part.advert = whole.advert;
                    part.bone = bone;
                    remap.assign(whole.vertices.size(), UINT32_MAX);
                }
                for (usize k = t; k < t + 3; ++k)
                {
                    u32& to = remap[whole.indices[k]];
                    if (to == UINT32_MAX)
                    {
                        to = static_cast<u32>(part.vertices.size());
                        part.vertices.push_back(whole.vertices[whole.indices[k]]);
                    }
                    part.indices.push_back(to);
                }
            }
            std::vector<ModelPart> out;
            for (auto& [_, entry] : by_bone)
                out.push_back(std::move(entry.first));
            return out;
        }

        const ovl::FlexiTexture* texture_in(OpenFile* f, std::string_view name)
        {
            return lookup(entries(f->textures, &f->overlay, [](const ovl::Overlay& o, const ovl::Part& p) { return pairs<ovl::FlexiTexture>(ovl::read_flexi_textures(&o, &p), &ovl::FlexiTextureItem::texture); }), name);
        }
        const ovl::RideTrain* train_in(OpenFile* f, std::string_view name)
        {
            return lookup(entries(f->trains, &f->overlay, [](const ovl::Overlay& o, const ovl::Part& p) { return pairs<ovl::RideTrain>(ovl::read_ride_trains(&o, &p), &ovl::RideTrainItem::train); }), name);
        }
        const ovl::RideCar* car_in(OpenFile* f, std::string_view name)
        {
            return lookup(entries(f->cars, &f->overlay, [](const ovl::Overlay& o, const ovl::Part& p) { return pairs<ovl::RideCar>(ovl::read_ride_cars(&o, &p), &ovl::RideCarItem::car); }), name);
        }

        const ByName<ovl::TrackSection>& sections_in(OpenFile* f)
        {
            return entries(f->sections, &f->overlay, [](const ovl::Overlay& o, const ovl::Part& p) { return pairs<ovl::TrackSection>(ovl::read_track_sections(&o, &p), &ovl::TrackSectionItem::section); });
        }
        const ovl::TrackSection* section_in(OpenFile* f, std::string_view name)
        {
            return lookup(sections_in(f), name);
        }
        const ovl::Spline* spline_in(OpenFile* f, std::string_view name)
        {
            return lookup(entries(f->splines, &f->overlay, [](const ovl::Overlay& o, const ovl::Part& p) { return pairs<ovl::Spline>(ovl::read_splines(&o, &p), &ovl::SplineItem::spline); }), name);
        }

        /// The walkways of a flat ride in `f`: the spline whose name ends in "loop", and those ending in "path"
        /// and a number, in number order, each followed curve by curve.
        ride::Walkways walkways_in(OpenFile* f)
        {
            const auto points = [](const ovl::Spline& spline) {
                constexpr i32 kSteps = 4; // Points a curve
                std::vector<glm::vec3> out;
                for (usize s = 0; s + 1 < spline.nodes.size(); ++s)
                    for (i32 k = 0; k < kSteps; ++k)
                    {
                        const auto p = ovl::spline_point(&spline, s, static_cast<f32>(k) / kSteps);
                        out.emplace_back(p[0], p[1], p[2]);
                    }
                if (!spline.nodes.empty())
                    out.emplace_back(spline.nodes.back().position[0], spline.nodes.back().position[1], spline.nodes.back().position[2]);
                return out;
            };
            const auto ends_with = [](std::string_view name, std::string_view end) { return name.size() >= end.size() && strings::equals_ignoring_case(name.substr(name.size() - end.size()), end); };
            ride::Walkways ways;
            std::vector<std::pair<i32, std::vector<glm::vec3>>> paths;
            for (const auto& [name, spline] : entries(f->splines, &f->overlay, [](const ovl::Overlay& o, const ovl::Part& p) { return pairs<ovl::Spline>(ovl::read_splines(&o, &p), &ovl::SplineItem::spline); }))
            {
                const usize digits = name.size() - std::min(name.size(), name.find_last_not_of("0123456789") + 1);
                const std::string_view stem = name.substr(0, name.size() - digits);
                if (ends_with(name, "loop"))
                    ways.loop = points(spline);
                else if (digits > 0 && ends_with(stem, "path") && !ends_with(stem, "mechpath"))
                    paths.emplace_back(std::stoi(std::string(name.substr(stem.size()))), points(spline));
            }
            std::ranges::sort(paths, { }, &std::pair<i32, std::vector<glm::vec3>>::first);
            for (auto& path : paths)
                ways.paths.push_back(std::move(path.second));
            return ways;
        }

    } // namespace

    ModelLoader::ModelLoader(const AssetIndex* index)
        : index_(*index)
        , files_(std::make_unique<Files>(Files { *index, { } }))
    {
    }

    ModelLoader::~ModelLoader() = default;

    std::string ModelLoader::texture_key(std::string_view name, std::string_view near)
    {
        if (name.empty())
            return { };
        const auto found = files_->holding(tagged(name, kTextureTag), near);
        if (!found)
            return { };
        std::string key = std::format("{}:{}", found->first, name);
        if (tried_pictures_.contains(key))
            return pictures_.contains(key) ? key : std::string();
        tried_pictures_.emplace(key, true);
        const ovl::FlexiTexture* texture = texture_in(found->second, name);
        if (texture == nullptr || texture->frames.empty())
            return { };
        const usize frame = texture->sequence.empty() ? 0 : texture->sequence.front();
        if (frame >= texture->frames.size())
            return { };
        auto picture = palette_image(&texture->frames[frame], texture->flags);
        if (!picture)
            return { };
        pictures_.emplace(key, std::move(*picture));
        return key;
    }

    PaletteImage water_picture(f32 seconds)
    {
        // The lakes' colour, its ripple crests a little lighter, in a soft criss-cross whose two sets of waves
        // run different ways.
        constexpr u32 kSize = 64;
        constexpr units::TurnRate kRun { 1.3f }; ///< Chosen by eye: the waves move on
        constexpr i32 kShades = 16;
        PaletteImage picture;
        picture.width = kSize;
        picture.height = kSize;
        constexpr f32 kCrest = 0.25f; ///< How much lighter the crests are
        for (i32 i = 0; i < kShades; ++i)
        {
            const glm::vec3 shade = glm::mix(glm::vec3(kWaterColour), glm::vec3(1.0f), kCrest * static_cast<f32>(i) / (kShades - 1));
            picture.palette[i] = { static_cast<u8>(shade.r * 255), static_cast<u8>(shade.g * 255), static_cast<u8>(shade.b * 255) };
        }
        const f32 alpha = kWaterColour.a * 255;
        picture.indices.resize(kSize * kSize);
        picture.alpha.resize(kSize * kSize);
        constexpr f32 kTurn = 6.2831853f / kSize;
        for (u32 y = 0; y < kSize; ++y)
        {
            for (u32 x = 0; x < kSize; ++x)
            {
                // Whole periods across the picture, so it tiles.
                const f32 wave = (std::sin(kTurn * 2 * x + std::sin(kTurn * 3 * y) + kRun.value * seconds) + std::sin(kTurn * 3 * y + std::sin(kTurn * 2 * x) - 0.7f * kRun.value * seconds)) * 0.25f + 0.5f;
                const usize at = y * kSize + x;
                picture.indices[at] = static_cast<u8>(std::clamp(wave * kShades, 0.0f, kShades - 1.0f));
                picture.alpha[at] = static_cast<u8>(std::clamp(alpha - 20 + wave * 40, 1.0f, 254.0f));
            }
        }
        return picture;
    }

    PartBlend part_blend(u32 transparency, std::string_view style)
    {
        if (strings::equals_ignoring_case(style, "SIFillZ"))
            return PartBlend::DepthOnly;
        switch (transparency)
        {
            case 1:
                return PartBlend::Cutout;
            case 2:
                return PartBlend::Blended;
            default:
                return PartBlend::Opaque;
        }
    }

    bool chrome_style(std::string_view style)
    {
        return strings::equals_ignoring_case(style, "SIOpaqueChrome");
    }

    void ModelLoader::set_texture(ModelPart* part, std::string_view name, std::string_view style, std::string_view near)
    {
        if (chrome_style(style))
        {
            part->texture = std::string(kChromePicture);
            part->slots = 0;
            return;
        }
        // Its picture is never read, and the files leave it undefined.
        if (part->blend == PartBlend::DepthOnly)
        {
            part->texture.clear();
            part->slots = 0;
            return;
        }
        if (strings::equals_ignoring_case(style, "SIWater"))
        {
            if (!pictures_.contains(kWaterPicture))
                pictures_.emplace(std::string(kWaterPicture), water_picture());
            part->texture = std::string(kWaterPicture);
            part->slots = 0;
            for (ModelVertex& v : part->vertices)
                v.position.y += kWaterLift;
            return;
        }
        for (const auto& [placeholder, key] : { std::pair { kGroundSurfaceTexture, kGroundSurfacePicture }, std::pair { kGroundCliffTexture, kGroundCliffPicture } })
        {
            if (strings::equals_ignoring_case(name, placeholder))
            {
                part->texture = std::string(key);
                part->slots = 0;
                return;
            }
        }
        part->texture = texture_key(name, near);
        const auto picture = pictures_.find(part->texture);
        part->slots = picture != pictures_.end() ? picture->second.slots : 0;
    }

    u32 colour_slots(const ObjectModel* model)
    {
        u32 slots = 0;
        for (const ModelLevel& level : model->levels)
        {
            for (const ModelPart& part : level.parts)
                slots |= part.slots;
            if (level.billboard)
                slots |= level.billboard->slots;
        }
        return slots;
    }

    f32 level_reach(const ObjectModel* model, usize level, LevelScale scale)
    {
        const f32 last = model->levels.back().distance * scale.distance;
        if (level + 1 == model->levels.size())
            return last;
        const f32 reach = std::min(model->levels[level].distance * scale.detail, last);
        using enum ItemCategory;
        const auto category = static_cast<ItemCategory>(model->category);
        const bool wall = category == Fence || category == Wall || category == WallCorner || category == EnclosureFence;
        return wall && scale.walls_coarse_beyond ? std::min(reach, *scale.walls_coarse_beyond) : reach;
    }

    std::optional<usize> level_at(const ObjectModel* model, f32 distance, LevelScale scale)
    {
        for (usize i = 0; i < model->levels.size(); ++i)
        {
            if (distance <= level_reach(model, i, scale))
                return i;
        }
        return std::nullopt;
    }

    std::optional<ObjectModel> ModelLoader::load(std::string_view symbol, std::string_view overlay, bool modelled_plants)
    {
        const std::string hint = index_.overlay(overlay).value_or(std::string(overlay));
        const auto item_file = files_->holding(tagged(symbol, kItemTag), hint);
        if (!item_file)
        {
            // A look of its own, with no item to place it as, such as an animal's crate: drawn as it is.
            const auto visual_file = files_->holding(tagged(symbol, kVisualTag), hint);
            const ovl::SceneryVisual* visual = visual_file ? visual_in(visual_file->second, symbol) : nullptr;
            if (visual == nullptr)
                return std::nullopt;
            ObjectModel model;
            add_levels(&model, visual, visual_file->first);
            return model.levels.empty() ? std::nullopt : std::optional(std::move(model));
        }
        const ovl::SceneryItem* item = item_in(item_file->second, symbol);
        if (item == nullptr)
            return std::nullopt;
        const std::string near = item_file->first;
        // Support sets kept in one file name their pieces' looks alike (two sets' one-level pieces both call theirs
        // Support1m); each set's own looks are in the folder named after the set, beside that file.
        const usize slash = near.rfind('/');
        const std::string own_folder = item->group.empty() || slash == std::string::npos ? std::string { } : std::format("{}/{}/", std::string_view(near).substr(0, slash), item->group);

        // The visuals that can be read, with the file each is in; the worn and broken looks apart.
        constexpr std::array<std::string_view, 2> kBroken { "_Broken", "Damage2" };
        constexpr std::string_view kDamaged = "Damage1";
        const auto ends_with = [](std::string_view name, std::string_view end) { return name.size() > end.size() && strings::equals_ignoring_case(name.substr(name.size() - end.size()), end); };
        std::vector<std::pair<const ovl::SceneryVisual*, std::string>> visuals;
        std::optional<std::pair<const ovl::SceneryVisual*, std::string>> broken;
        std::optional<std::pair<const ovl::SceneryVisual*, std::string>> damaged;
        std::optional<std::pair<const ovl::SceneryVisual*, std::string>> step;
        // Only plants list a modelled look after their flat one; other items' later visuals are something else.
        const bool plant = item->type <= std::to_underlying(ItemCategory::Flowers);
        std::string_view first_name;
        for (const std::string_view visual_name : item->visuals)
        {
            const auto visual_file = files_->holding(tagged(visual_name, kVisualTag), near, own_folder);
            if (!visual_file)
                continue;
            if (const ovl::SceneryVisual* visual = visual_in(visual_file->second, visual_name))
            {
                if (std::ranges::any_of(kBroken, [&](std::string_view end) { return ends_with(visual_name, end); }))
                    broken.emplace(visual, visual_file->first);
                else if (ends_with(visual_name, kDamaged))
                    damaged.emplace(visual, visual_file->first);
                else if (!plant && !visuals.empty() && visual_name.size() == first_name.size() + 1 && visual_name.back() == '2' && strings::equals_ignoring_case(visual_name.substr(0, first_name.size()), first_name))
                    step.emplace(visual, visual_file->first);
                else
                {
                    if (visuals.empty())
                        first_name = visual_name;
                    visuals.emplace_back(visual, visual_file->first);
                }
            }
        }
        if (visuals.empty())
            return std::nullopt;
        const auto& [visual, visual_path] = modelled_plants && plant ? visuals.back() : visuals.front();

        ObjectModel model;
        model.positioning = item->positioning;
        model.category = item->type;
        model.squares = { static_cast<i32>(std::max(item->x_squares, 1u)), static_cast<i32>(std::max(item->z_squares, 1u)) };
        model.sway = visual->sway;
        model.support_group = item->group;
        if (!item->squares.empty())
            model.lowest_level = std::ranges::min(item->squares, { }, &ovl::SceneryItemSquare::min_height).min_height;
        model.supports = support::support_footprint(item);
        if (item->squares.size() == static_cast<usize>(model.squares[0]) * static_cast<usize>(model.squares[1]))
        {
            for (const ovl::SceneryItemSquare& s : item->squares)
                model.solid.push_back((s.flags & kSquareSolid) != 0 ? std::optional(std::array { s.min_height, s.max_height }) : std::nullopt);
        }
        model.water_only = (item->flags & ovl::kItemWaterOnly) != 0;
        for (usize i = 0; i < model.default_colours.size(); ++i)
            model.default_colours[i] = static_cast<i32>(item->default_colours[i]);
        for (const ovl::SceneryItemSound& sound : item->sounds)
            model.sounds.push_back({ .names = { sound.sounds.begin(), sound.sounds.end() }, .scripts = sound.scripts });
        // A path feature's setting names what it is for.
        constexpr std::array<std::pair<std::string_view, PathFeature>, 5> kFeatures { { { "VistaPoint", PathFeature::Vista }, { "LoudSpeaker", PathFeature::Speaker }, { "PassportPost", PathFeature::PassportPost }, { "PathFountain", PathFeature::Fountain }, { "WaterCannon", PathFeature::WaterCannon } } };
        for (const auto& [name, feature] : kFeatures)
            if (std::ranges::contains(item->parameters, name, &ovl::SceneryItemParameter::name))
                model.feature = feature;
        // A setting's words, such as " EnableNoEntry QueueSign".
        model.no_entry = std::ranges::any_of(item->parameters, [](const ovl::SceneryItemParameter& p) { return std::ranges::any_of(std::views::split(p.value, ' '), [](const auto word) { return strings::equals_ignoring_case(std::string_view(word), "EnableNoEntry"); }); });
        // A flower bed's setting, such as "Capacity 300.0": the water it holds when full.
        if (const auto bed = std::ranges::find(item->parameters, std::string_view { "Waterable" }, &ovl::SceneryItemParameter::name); bed != item->parameters.end())
        {
            auto words = bed->value | std::views::split(' ') | std::views::transform([](const auto w) { return std::string_view(w); }) | std::views::filter([](std::string_view w) { return !w.empty(); });
            for (auto w = words.begin(); w != words.end(); ++w)
                if (strings::equals_ignoring_case(*w, "Capacity") && std::next(w) != words.end())
                {
                    const std::string_view number = *std::next(w);
                    f32 capacity = 0;
                    if (const auto [_, error] = std::from_chars(number.data(), number.data() + number.size(), capacity); error == std::errc { } && capacity > 0)
                        model.water_capacity = capacity;
                }
        }
        model.ground_height = (item->flags & ovl::kItemOnGroundHeight) != 0;
        model.path_rules = { .level_only = (item->flags & ovl::kItemLevelPathsOnly) != 0, .off_queues = (item->flags & ovl::kItemOffQueues) != 0, .queues_only = (item->flags & ovl::kItemQueuesOnly) != 0 };
        model.holds_ground = (item->flags & ovl::kItemHoldsGround) != 0;
        // Buildings, rides and path pieces carry the bit too but stay rigid; only plants bend.
        model.fits_ground = (item->flags & ovl::kItemFitsGround) != 0 && item->type <= std::to_underlying(ItemCategory::Flowers);
        if ((item->flags & ovl::kItemFenceOutline) != 0 && item->squares.size() == static_cast<usize>(model.squares[0]) * static_cast<usize>(model.squares[1]))
        {
            // Inside are the solid squares that reach down to the ground.
            for (const ovl::SceneryItemSquare& square : item->squares)
                model.fence_outline.push_back((square.flags & ovl::kSquareSolid) != 0 && square.min_height <= 0);
        }
        add_levels(&model, visual, visual_path);
        if (model.levels.empty())
            return std::nullopt;
        for (auto [look, levels] : { std::pair { &broken, &model.broken_levels }, std::pair { &damaged, &model.damaged_levels }, std::pair { &step, &model.step_levels } })
        {
            if (!*look)
                continue;
            ObjectModel worn;
            add_levels(&worn, (*look)->first, (*look)->second);
            if (worn.levels.size() == model.levels.size())
                *levels = std::move(worn.levels);
        }
        model.price = item->cost;
        model.removal_cost = item->removal_cost;
        add_flow(&model, symbol, near);
        return model;
    }

    void ModelLoader::add_levels(ObjectModel* model, const ovl::SceneryVisual* visual, std::string_view visual_path)
    {
        for (const ovl::SceneryVisualLod& lod : visual->lods)
        {
            ModelLevel level;
            level.distance = lod.distance;
            if (lod.mesh_type == static_cast<u32>(ovl::LodMeshType::StaticShape))
            {
                // 1. A fixed shape, and the named points on it.
                const ovl::StaticShape* shape = add_static(&level, lod.static_shape, visual_path);
                if (shape == nullptr)
                    continue;
                if (const auto vendor = std::ranges::find_if(shape->effects, [](const ovl::ShapeEffect& e) { return strings::equals_ignoring_case(e.name, kVendor); }); !model->vendor_place && vendor != shape->effects.end())
                    model->vendor_place = column_matrix(&vendor->transform);
                if (!model->door_place)
                {
                    glm::vec3 sum { 0.0f };
                    usize leaves = 0;
                    for (const ovl::ShapeEffect& e : shape->effects)
                        if (e.name.size() >= kDoor.size() && strings::equals_ignoring_case(e.name.substr(0, kDoor.size()), kDoor))
                        {
                            sum += glm::vec3(column_matrix(&e.transform)[3]);
                            ++leaves;
                        }
                    if (leaves > 0)
                        model->door_place = sum / static_cast<f32>(leaves);
                }
                // A bench's seats, and a track piece's cameras that photograph its riders, as points named and
                // numbered as a ride's seat and camera bones are, in number order.
                for (const auto& [kind, places] : { std::pair { kSeat, &model->seat_places }, std::pair { kView, &model->view_places } })
                    if (places->empty())
                    {
                        std::vector<std::pair<i32, glm::mat4>> found;
                        for (const ovl::ShapeEffect& e : shape->effects)
                            if (i32 number = 0; is_numbered(e.name, kind) && std::from_chars(e.name.data() + kind.size(), e.name.data() + e.name.size(), number).ec == std::errc { })
                                found.emplace_back(number, column_matrix(&e.transform));
                        std::ranges::sort(found, { }, &std::pair<i32, glm::mat4>::first);
                        for (const auto& place : found)
                            places->push_back(place.second);
                    }
                // A jumping fountain's nozzles, which its jets leave from and land in.
                if (model->nozzles.empty())
                    for (const ovl::ShapeEffect& e : shape->effects)
                        if (e.name.size() > kNozzle.size() && strings::equals_ignoring_case(e.name.substr(0, kNozzle.size()), kNozzle))
                            model->nozzles.emplace_back(column_matrix(&e.transform)[3]);
                if (model->lights.empty() || model->effects.empty())
                {
                    std::vector<NamedPlace> places;
                    for (const ovl::ShapeEffect& e : shape->effects)
                        places.push_back({ .name = e.name, .place = column_matrix(&e.transform) });
                    if (model->lights.empty())
                        model->lights = model_lights(places);
                    if (model->effects.empty())
                        model->effects = model_effects(places);
                    if (model->tubes.empty())
                        model->tubes = model_tubes(places);
                }
            }
            else if (lod.mesh_type == static_cast<u32>(ovl::LodMeshType::BoneShape))
            {
                // 2. A shape on bones: its places, its rig and motions, and its parts by bone.
                const auto file = files_->holding(tagged(lod.bone_shape, kBoneTag), visual_path);
                const ovl::BoneShape* shape = file ? bone_in(file->second, lod.bone_shape) : nullptr;
                if (shape == nullptr)
                    continue;
                model->seats = std::max(model->seats, static_cast<u32>(numbered_bones(shape, kSeat).size()));
                if (model->walkways.loop.empty() && model->seats > 0)
                    model->walkways = walkways_in(file->second);
                if (model->seat_places.empty())
                    model->seat_places = numbered_places(shape, kSeat);
                if (model->view_places.empty())
                    model->view_places = numbered_places(shape, kView);
                if (const auto vendor = std::ranges::find_if(shape->bones, [](const ovl::Bone& b) { return strings::equals_ignoring_case(b.name, kVendor); }); !model->vendor_place && vendor != shape->bones.end())
                    model->vendor_place = column_matrix(&vendor->world);
                // A car on an arm: each bone is carried by the nearest of the arm's joints it hangs from.
                constexpr std::array<std::string_view, 4> kArmJoints { "ik_robotjoint01", "ik_robotjoint02", "ik_robotjoint03", "ik_robotjoint04" };
                std::array<i32, 4> joint_bones;
                joint_bones.fill(-1);
                for (usize b = 0; b < shape->bones.size(); ++b)
                    for (usize j = 0; j < kArmJoints.size(); ++j)
                        if (strings::equals_ignoring_case(shape->bones[b].name, kArmJoints[j]))
                            joint_bones[j] = static_cast<i32>(b);
                std::vector<i32> joint_of;
                if (!std::ranges::contains(joint_bones, -1))
                {
                    joint_of.assign(shape->bones.size(), -1);
                    for (usize b = 0; b < shape->bones.size(); ++b)
                    {
                        std::optional up = ovl::BoneIndex { b };
                        for (usize hops = 0; up && up->value < shape->bones.size() && hops < shape->bones.size() && joint_of[b] < 0; ++hops, up = shape->bones[up->value].parent)
                            if (const auto j = std::ranges::find(joint_bones, static_cast<i32>(up->value)); j != joint_bones.end())
                                joint_of[b] = static_cast<i32>(j - joint_bones.begin());
                    }
                    if (model->arm_joints.empty())
                        for (const i32 b : joint_bones)
                            model->arm_joints.push_back(column_matrix(&shape->bones[static_cast<usize>(b)].world));
                }
                // A water cannon has no motions of its own, but turns its gun to aim: rigged all the same.
                const auto bone_named = [&](std::string_view name) {
                    const auto b = std::ranges::find_if(shape->bones, [&](const ovl::Bone& bone) { return strings::equals_ignoring_case(bone.name, name); });
                    return b != shape->bones.end() ? static_cast<i32>(b - shape->bones.begin()) : -1;
                };
                const i32 turret = bone_named(kCannonTurret);
                const i32 nozzle = bone_named(kCannonNozzle);
                const bool aims = turret >= 0 && nozzle >= 0;
                const bool rigged = joint_of.empty() && !model->rig && (!lod.animations.empty() || aims);
                if (model->lights.empty() || model->effects.empty())
                {
                    std::vector<NamedPlace> places;
                    for (usize b = 0; b < shape->bones.size(); ++b)
                    {
                        const auto bone = static_cast<i32>(b);
                        places.push_back({ .name = shape->bones[b].name, .place = column_matrix(&shape->bones[b].world), .bone = rigged ? std::optional { bone } : !joint_of.empty() && joint_of[b] >= 0 ? std::optional { joint_of[b] } : std::nullopt });
                    }
                    if (model->lights.empty())
                        model->lights = model_lights(places);
                    if (model->effects.empty())
                        model->effects = model_effects(places);
                    if (model->tubes.empty())
                        model->tubes = model_tubes(places);
                }
                if (rigged)
                {
                    model->rig = rig_of(shape);
                    model->rig_level = model->levels.size();
                    // In number order, as the seats' and cameras' places are.
                    model->seat_bones = numbered_bones(shape, kSeat);
                    model->view_bones = numbered_bones(shape, kView);
                    if (aims)
                        model->aim_bones = { turret, nozzle };
                }
                for (const std::string_view name : lod.animations)
                {
                    const auto anim_file = files_->holding(tagged(name, kAnimTag), visual_path);
                    const ovl::BoneAnim* anim = anim_file ? anim_in(anim_file->second, name) : nullptr;
                    if (rigged)
                        model->rig->motions.push_back(anim != nullptr ? motion_of(shape, anim) : BoneMotion { });
                    if (model->animation_seconds.size() < lod.animations.size())
                    {
                        model->animation_seconds.push_back(anim != nullptr ? anim->duration : 0.0f);
                        model->animation_names.emplace_back(name);
                    }
                }
                for (const ovl::BoneMesh& mesh : shape->meshes)
                {
                    ModelPart part = part_of(mesh, [](const ovl::BoneMesh& m, usize i) { return static_cast<u32>(m.index(i)); });
                    set_texture(&part, mesh.texture, mesh.style, file->first);
                    part.board = (mesh.texture_flags & ovl::kMeshFlagBoard) != 0;
                    part.advert = (mesh.texture_flags & ovl::kMeshFlagAdvertisement) != 0;
                    if (!joint_of.empty())
                        for (ModelPart& one : parts_by_bone(std::move(part)))
                        {
                            one.bone = one.bone >= 0 && one.bone < std::ssize(joint_of) ? joint_of[static_cast<usize>(one.bone)] : -1;
                            level.parts.push_back(std::move(one));
                        }
                    else
                        level.parts.push_back(std::move(part));
                }
            }
            else if (lod.mesh_type == static_cast<u32>(ovl::LodMeshType::Billboard))
            {
                // 3. A flat picture.
                if (lod.width <= 0 || lod.height <= 0)
                    continue;
                Billboard board;
                board.width = lod.width;
                board.height = lod.height;
                // The level gives u0, u1, v0, v1 with v0 at the foot of the picture.
                board.uv_min = { lod.texcoords[0], lod.texcoords[3] };
                board.uv_max = { lod.texcoords[1], lod.texcoords[2] };
                board.texture = texture_key(lod.texture, visual_path);
                const auto picture = pictures_.find(board.texture);
                board.slots = picture != pictures_.end() ? picture->second.slots : 0;
                level.billboard = std::move(board);
            }
            else
            {
                continue;
            }
            // 4. The level kept.
            model->levels.push_back(std::move(level));
        }
    }

    void ModelLoader::add_flow(ObjectModel* model, std::string_view symbol, std::string_view path)
    {
        OpenFile* file = files_->get(path);
        // shortcut: finds the piece's track section by the item's name, which nearly all sections share; upgrade
        // if a slide shows pieces left dry.
        const ovl::TrackSection* section = file != nullptr ? section_in(file, symbol) : nullptr;
        // Only lift pieces move the parts marked as chain; on other pieces those stay still.
        // shortcut: marked parts of pieces that are no lift stay still; upgrade if such a piece is seen moving its
        // picture in the game.
        const bool lift = section != nullptr && (section->flags[0] & track::kPieceChain) != 0;
        model->fenced_round = section != nullptr && (section->ground & ovl::TrackSection::kFencedRound) != 0;
        model->paved_under = section != nullptr && (section->ground & ovl::TrackSection::kPavedUnder) != 0;
        for (ModelLevel& level : model->levels)
            for (ModelPart& part : level.parts)
                part.chain = part.chain && lift;
        if (section == nullptr)
            return;
        const ovl::Spline* track = section->splines[0].empty() ? nullptr : spline_in(file, section->splines[0]);
        // Other sections laying the same piece, a right-hand curve laying the left-hand one's: those whose rails
        // start at this one's far end run it the other way.
        const auto position = [](const ovl::SplineNode& n) { return glm::vec3 { n.position[0], n.position[1], n.position[2] }; };
        for (const auto& [name, other] : sections_in(file))
        {
            const ovl::Spline* rails = track == nullptr || track->nodes.empty() || &other == section || !strings::equals_ignoring_case(other.scenery_item, symbol) ? nullptr : spline_in(file, other.splines[0]);
            if (rails != nullptr && !rails->nodes.empty() && glm::distance(position(rails->nodes.front()), position(track->nodes.back())) < glm::distance(position(rails->nodes.front()), position(track->nodes.front())))
                model->runs_back.emplace_back(name);
        }
        if (section->water_splines[0].empty() || section->water_splines[1].empty())
        {
            // A piece through water with no water edges carries its water as its own see-through parts.
            if ((section->flags[0] & track::kPieceWater) == 0)
                return;
            for (ModelLevel& level : model->levels)
                for (ModelPart& part : level.parts)
                    if (part.blend == PartBlend::Blended)
                    {
                        const auto sheet_track = track != nullptr ? *track : ovl::Spline { };
                        water::flowing_sheet(&part, &sheet_track, std::string(water::kFlowPicture));
                        model->flows = true;
                    }
            return;
        }
        const ovl::Spline* left = spline_in(file, section->water_splines[0]);
        const ovl::Spline* right = spline_in(file, section->water_splines[1]);
        if (left == nullptr || right == nullptr)
            return;
        // Off a slide's open end its water pours from where the water's edges end.
        if (section->role == track::kRoleSlideEnd && left->nodes.size() >= 2 && !right->nodes.empty())
            model->pour = SlidePour { .left = position(left->nodes.back()), .right = position(right->nodes.back()), .way = glm::normalize(position(left->nodes.back()) - position(left->nodes[left->nodes.size() - 2])) };
        const auto strip_track = track != nullptr ? *track : ovl::Spline { };
        const auto strip = water::flow_strip(left, right, &strip_track, std::string(water::kFlowPicture));
        if (!strip)
            return;
        for (ModelLevel& level : model->levels)
            level.parts.push_back(*strip);
        model->flows = true;
    }

    const ovl::StaticShape* ModelLoader::add_static(ModelLevel* level, std::string_view name, std::string_view near)
    {
        const auto file = files_->holding(tagged(name, kStaticTag), near);
        const ovl::StaticShape* shape = file ? static_in(file->second, name) : nullptr;
        if (shape == nullptr)
            return nullptr;
        for (const ovl::ShapeMesh& mesh : shape->meshes)
        {
            level->parts.push_back(part_of(mesh, [](const ovl::ShapeMesh& m, usize i) { return m.index(i); }));
            set_texture(&level->parts.back(), mesh.texture, mesh.style, file->first);
            level->parts.back().board = (mesh.texture_flags & ovl::kMeshFlagBoard) != 0;
            level->parts.back().chain = (mesh.texture_flags & ovl::kMeshFlagChain) != 0;
            level->parts.back().advert = (mesh.texture_flags & ovl::kMeshFlagAdvertisement) != 0;
        }
        return shape;
    }

    std::optional<ObjectModel> ModelLoader::load_shape(std::string_view shape, std::string_view overlay)
    {
        ModelLevel level;
        const ovl::StaticShape* found = add_static(&level, shape, index_.overlay(overlay).value_or(std::string(overlay)));
        if (found == nullptr)
            return std::nullopt;
        ObjectModel model;
        model.levels.push_back(std::move(level));
        for (const ovl::ShapeEffect& e : found->effects)
            model.marks.emplace_back(e.name, column_matrix(&e.transform));
        return model;
    }

    bool ModelLoader::retexture_first_part(ObjectModel* model, std::string_view name, std::string_view overlay)
    {
        if (model->levels.empty() || model->levels.front().parts.empty())
            return false;
        const std::string key = texture_key(name, index_.overlay(overlay).value_or(std::string(overlay)));
        if (key.empty())
            return false;
        ModelPart& part = model->levels.front().parts.front();
        part.texture = key;
        part.slots = pictures_.at(key).slots;
        return true;
    }

    usize pieces_apart(const ObjectModel* model)
    {
        if (model->car_part)
            return model->second_car_part ? 2 : 1;
        return model->arm_joints.size();
    }

    CarPartRest car_part_rest(std::optional<const ovl::PartMoves&> moves, const glm::mat4* car_pivot, glm::vec3 part_pivot)
    {
        const glm::mat4 rest { 1.0f };
        const bool swings = moves && (moves->motion == ovl::PartMotion::SwingsForward || moves->motion == ovl::PartMotion::SwingsSideways);
        const bool spins = moves && moves->motion == ovl::PartMotion::Spins;
        // A part held level (its furthest turn 0) is made in the frame of the car's pivot bone, which may be a quarter
        // turn from the car's own, as where its base rides the side of its track; it turns about that frame's lines.
        // Every other part is made in the car's own frame, whichever way either pivot bone is turned: the bones' turns
        // only follow how each shape was made, and would stand a dinghy on its edge or tip a mine car up on end.
        // The part's own pivot bone gives only the point it hangs from: its turn would hang a held part on the far
        // side of the track from the base it hangs on.
        const bool held = swings && moves->furthest && moves->furthest->value == 0;
        const glm::mat4 frame = held ? *car_pivot : glm::translate(rest, glm::vec3((*car_pivot)[3]));
        CarPartRest out { .place = glm::translate(frame, -part_pivot), .moving = std::nullopt };
        if (swings || spins)
            out.moving = CarPart {
                .moves = *moves,
                .pivot = frame,
                .axis = spins                                         ? glm::vec3(0, 1, 0)
                    : moves->motion == ovl::PartMotion::SwingsForward ? glm::vec3(1, 0, 0)
                                                                      : glm::vec3(0, 0, 1),
            };
        return out;
    }

    CarFit fit_car(const CarPoints* points)
    {
        CarFit fit;
        // Lengths run along the line from its rear to its front, which a few cars have askew in their model.
        fit.length = glm::distance(points->front, points->rear);
        const glm::vec3 back = fit.length > 0 ? (points->front - points->rear) / fit.length : glm::vec3 { 0, 0, 1 };
        const auto behind = [&](const glm::vec3& at) { return glm::dot(points->front - at, back); };
        const glm::vec3 middle { 0, 0, (points->front.z + points->rear.z) / 2 };
        const glm::vec3 front_wheels = points->wheels[0].value_or(middle), rear_wheels = points->wheels[1].value_or(middle);
        fit.front_wheels = behind(front_wheels);
        fit.rear_wheels = behind(rear_wheels);
        fit.on_track = (front_wheels + rear_wheels) / 2.0f;
        fit.link_front = points->link_front ? behind(*points->link_front) : 0;
        fit.link_rear = points->link_rear ? behind(*points->link_rear) : fit.length;
        fit.link_height = (points->link_front.value_or(points->front).y + points->link_rear.value_or(points->rear).y) / 2 - fit.on_track.y;
        fit.link = points->link;
        return fit;
    }

    std::optional<ObjectModel> ModelLoader::load_car(std::string_view train, std::string_view overlay, usize slot)
    {
        // 1. The train, its car in the slot, and the car's look.
        const std::string hint = index_.overlay(overlay).value_or(std::string(overlay));
        const auto train_file = files_->holding(tagged(train, kTrainTag), hint);
        const ovl::RideTrain* found = train_file ? train_in(train_file->second, train) : nullptr;
        if (found == nullptr || slot >= found->cars.size() || found->cars[slot].empty())
            return std::nullopt;
        const auto car_file = files_->holding(tagged(found->cars[slot], kCarTag), train_file->first);
        const ovl::RideCar* car = car_file ? car_in(car_file->second, found->cars[slot]) : nullptr;
        if (car == nullptr)
            return std::nullopt;
        const auto visual_file = files_->holding(tagged(car->visual, kVisualTag), car_file->first);
        const ovl::SceneryVisual* visual = visual_file ? visual_in(visual_file->second, car->visual) : nullptr;
        if (visual == nullptr)
            return std::nullopt;

        // 2. The car's own levels, and how to add its other pieces and find their bones.
        ObjectModel model;
        add_levels(&model, visual, visual_file->first);
        // The car's other pieces, each drawn at a place on it: `name`'s levels added to the car's, finest to
        // finest, as many as the car has.
        const auto add = [&](std::string_view name, const glm::mat4& place) -> std::optional<ObjectModel> {
            const auto file = name.empty() ? std::nullopt : files_->holding(tagged(name, kVisualTag), car_file->first);
            const ovl::SceneryVisual* piece = file ? visual_in(file->second, name) : nullptr;
            if (piece == nullptr)
                return std::nullopt;
            ObjectModel pieces;
            add_levels(&pieces, piece, file->first);
            // The car's animations are those of its first piece that lists any: its body's, or else its moving part's.
            if (model.animation_seconds.empty())
                model.animation_seconds = pieces.animation_seconds;
            for (ModelLight light : pieces.lights)
            {
                light.position = glm::vec3(place * glm::vec4(light.position, 1.0f));
                light.bone.reset();
                model.lights.push_back(light);
            }
            if (model.levels.empty())
                for (const ModelLevel& level : pieces.levels)
                    model.levels.push_back({ .distance = level.distance, .parts = { }, .billboard = std::nullopt });
            const glm::mat3 turn { place };
            for (usize i = 0; i < model.levels.size() && !pieces.levels.empty(); ++i)
                for (ModelPart one : pieces.levels[std::min(i, pieces.levels.size() - 1)].parts)
                {
                    for (ModelVertex& vertex : one.vertices)
                    {
                        vertex.position = glm::vec3(place * glm::vec4(vertex.position, 1.0f));
                        vertex.normal = glm::normalize(turn * vertex.normal);
                    }
                    one.bone = -1; // Cars are drawn unrigged
                    model.levels[i].parts.push_back(std::move(one));
                }
            return pieces;
        };
        // Where a piece's shapes, finest first, have the bone `bone`, in its own space: a bone of a rigged shape, or
        // the named point of a fixed one.
        const auto bone_of = [&](std::string_view name, std::string_view bone) -> std::optional<glm::mat4> {
            const auto file = name.empty() ? std::nullopt : files_->holding(tagged(name, kVisualTag), car_file->first);
            const ovl::SceneryVisual* piece = file ? visual_in(file->second, name) : nullptr;
            if (piece == nullptr)
                return std::nullopt;
            for (const ovl::SceneryVisualLod& lod : piece->lods)
                if (lod.mesh_type == static_cast<u32>(ovl::LodMeshType::BoneShape))
                {
                    const auto shape_file = files_->holding(tagged(lod.bone_shape, kBoneTag), file->first);
                    if (const ovl::BoneShape* shape = shape_file ? bone_in(shape_file->second, lod.bone_shape) : nullptr)
                        for (const ovl::Bone& b : shape->bones)
                            if (strings::equals_ignoring_case(b.name, bone))
                                return column_matrix(&b.world);
                }
                else if (lod.mesh_type == static_cast<u32>(ovl::LodMeshType::StaticShape))
                {
                    const auto shape_file = files_->holding(tagged(lod.static_shape, kStaticTag), file->first);
                    if (const ovl::StaticShape* shape = shape_file ? static_in(shape_file->second, lod.static_shape) : nullptr)
                        for (const ovl::ShapeEffect& e : shape->effects)
                            if (strings::equals_ignoring_case(e.name, bone))
                                return column_matrix(&e.transform);
                }
            return std::nullopt;
        };
        const glm::mat4 rest { 1.0f };

        // 3. The part that spins or swings on the car, at rest (car_part_rest), each piece's origin standing in for a
        // pivot it lacks. Riders sit in it where it has the seats.
        const glm::mat4 car_pivot = bone_of(car->visual, "pivot").value_or(rest);
        const glm::vec3 pivot { car_pivot[3] };
        const glm::vec3 part_pivot { bone_of(car->part, "pivot").value_or(rest)[3] };
        std::optional<const ovl::PartMoves&> moves = car->moves[0];
        const bool spins = moves && moves->motion == ovl::PartMotion::Spins && !car->part.empty();
        // A car spinning by a part with no shape of its own spins whole, about its own pivot. A second part that
        // spins with a shape of its own, as a sky rider's seat does on its arm, spins on the first, about its own pivot.
        const auto spinning = std::ranges::find_if(car->moves, [](const auto& m) { return m && m->motion == ovl::PartMotion::Spins; });
        const bool second_spins = spinning != car->moves.end() && spinning != car->moves.begin() && !car->second_part.empty() && moves && !car->part.empty();
        if (spinning != car->moves.end() && (spinning == car->moves.begin() ? spins || car->part.empty() : car->second_part.empty() || second_spins))
        {
            const std::string_view shape = spins ? car->part : second_spins ? car->second_part : car->visual;
            const glm::vec3 centre = spins ? part_pivot : second_spins ? glm::vec3(bone_of(car->second_part, "pivot").value_or(rest)[3]) : pivot;
            const glm::vec3 weight = bone_of(shape, "cog").transform([](const glm::mat4& m) { return glm::vec3(m[3]); }).value_or(glm::vec3(0, 0, -0.5f));
            model.car_spin = CarSpin {
                .moves = **spinning,
                .lever = { weight.x - centre.x, 0, weight.z - centre.z },
                .stops = car->spin_stops,
                .settles = car->spin_settles,
                .held_on_chains = car->spin_held_on_chains,
            };
        }
        const CarPartRest part_rest = car_part_rest(moves, &car_pivot, part_pivot);
        const glm::mat4& part_place = part_rest.place;

        // 4. The moving part, with the seats it has; drawn moving on its bone when it moves.
        {
            std::vector<usize> parts_before;
            for (const ModelLevel& level : model.levels)
                parts_before.push_back(level.parts.size());
            if (const auto part = add(car->part, part_place))
            {
                if (model.seat_places.empty())
                    for (const glm::mat4& seat : part->seat_places)
                        model.seat_places.push_back(part_place * seat);
                model.seats = std::max(model.seats, part->seats);
                if (part_rest.moving)
                {
                    model.car_part = part_rest.moving;
                    model.car_part->hung = car->moves[1].transform([](const ovl::PartMoves& m) { return m.weight; }).value_or(units::Mass { });
                    model.car_part->held_at_stops = car->swing_held_at_stops;
                    parts_before.resize(model.levels.size());
                    for (usize i = 0; i < model.levels.size(); ++i)
                        for (usize k = parts_before[i]; k < model.levels[i].parts.size(); ++k)
                            model.levels[i].parts[k].bone = 0;
                }
            }
            // A second part spinning on the first, with the seats, drawn apart after it. It is made in the car's own
            // space, as its bone named "carbottom" stands where the body's named "cartop" does: lined up by its pivot as
            // the first part is, a sky rider's seat would stand round the track.
            if (second_spins && model.car_part)
            {
                parts_before.clear();
                for (const ModelLevel& level : model.levels)
                    parts_before.push_back(level.parts.size());
                if (const auto part = add(car->second_part, rest))
                {
                    model.seat_places.insert(model.seat_places.end(), part->seat_places.begin(), part->seat_places.end());
                    model.seats = std::max(model.seats, part->seats);
                    model.second_car_part = CarPart {
                        .moves = **spinning,
                        .pivot = glm::translate(rest, glm::vec3(bone_of(car->second_part, "pivot").value_or(rest)[3])),
                        .axis = { 0, 1, 0 },
                    };
                    parts_before.resize(model.levels.size());
                    for (usize i = 0; i < model.levels.size(); ++i)
                        for (usize k = parts_before[i]; k < model.levels[i].parts.size(); ++k)
                            model.levels[i].parts[k].bone = 1;
                }
            }
        }

        // 5. A car seating no one so far has its seats in a further piece, such as a sky swinger's seat hanging under
        // its arm: each piece with seats the car names besides those above, lined up on the car by its pivot too.
        if (model.seats == 0)
            for (const ovl::ItemReference& ref : car->references)
            {
                const auto known = [&](std::string_view name) { return name == car->visual || name == car->part || (model.second_car_part && name == car->second_part) || std::ranges::contains(car->wheels, name) || std::ranges::contains(car->axles, name); };
                if (ref.tag != kVisualTag.substr(1) || known(ref.name))
                    continue;
                const auto file = files_->holding(tagged(ref.name, kVisualTag), car_file->first);
                const ovl::SceneryVisual* seated = file ? visual_in(file->second, ref.name) : nullptr;
                ObjectModel seats;
                if (seated != nullptr)
                    add_levels(&seats, seated, file->first);
                if (seats.seats == 0)
                    continue;
                const glm::mat4 place = glm::translate(rest, pivot - glm::vec3(bone_of(ref.name, "pivot").value_or(rest)[3]));
                if (const auto piece = add(ref.name, place))
                {
                    for (const glm::mat4& seat : piece->seat_places)
                        model.seat_places.push_back(place * seat);
                    model.seats = std::max(model.seats, piece->seats);
                }
            }

        // 6. Axles on the car's axle bones, and wheels on its wheel bones or else on their axle's ends. Only where a
        // bone is counts: each piece keeps the car's way round however its bone is turned, but a wheel whose car
        // marks it turned is turned half round, as where one side's wheels serve the other side too. A piece with
        // no place to go is left off.
        const auto at = [](const glm::mat4& bone) { return glm::translate(glm::mat4(1.0f), glm::vec3(bone[3])); };
        constexpr std::array<std::string_view, 2> kAxleBones { "axelf", "axelr" };
        constexpr std::array<std::string_view, 4> kWheelBones { "wheelfr", "wheelfl", "wheelrr", "wheelrl" };
        constexpr std::array<std::string_view, 2> kAxleEnds { "wheelr", "wheell" };
        std::array<std::optional<glm::mat4>, 2> axles;
        for (usize i = 0; i < axles.size(); ++i)
            if (!car->axles[i].empty())
                if (const auto bone = bone_of(car->visual, kAxleBones[i]))
                    add(car->axles[i], *(axles[i] = at(*bone)));
        for (usize i = 0; i < car->wheels.size(); ++i)
        {
            std::optional<glm::mat4> place = car->wheels[i].empty() ? std::nullopt : bone_of(car->visual, kWheelBones[i]);
            if (!place && axles[i / 2])
                if (const auto end = bone_of(car->axles[i / 2], kAxleEnds[i % 2]))
                    place = *axles[i / 2] * *end;
            if (place)
                add(car->wheels[i], car->wheels_turned[i] ? at(*place) * math::rotation(glm::pi<f32>(), { 0, 1, 0 }) : at(*place));
        }

        // 7. How the car sits on the track: by its bones, or a link without them by its shape.
        {
            const auto car_front = bone_of(car->visual, "carfront"), car_rear = bone_of(car->visual, "carrear");
            if (car_front && car_rear)
            {
                // By axle: on an axle piece, the middle of the wheel bones that piece has, else the axle's own place;
                // without one, the middle of the car's wheel bones for that axle.
                CarPoints points { .front = glm::vec3((*car_front)[3]), .rear = glm::vec3((*car_rear)[3]), .link = slot == kLinkSlot };
                for (usize i = 0; i < points.wheels.size(); ++i)
                {
                    glm::vec3 sum { 0.0f };
                    i32 found = 0;
                    const auto count = [&](std::string_view piece, std::string_view bone, const glm::mat4& place) {
                        if (const auto wheel = bone_of(piece, bone))
                        {
                            sum += glm::vec3(place * (*wheel)[3]);
                            ++found;
                        }
                    };
                    if (axles[i])
                    {
                        for (const std::string_view bone : kWheelBones)
                            count(car->axles[i], bone, *axles[i]);
                        for (const std::string_view bone : kAxleEnds)
                            count(car->axles[i], bone, *axles[i]);
                        if (found == 0)
                        {
                            sum = glm::vec3((*axles[i])[3]);
                            found = 1;
                        }
                    }
                    else
                        for (usize k = 2 * i; k < 2 * i + 2; ++k)
                            count(car->visual, kWheelBones[k], glm::mat4(1.0f));
                    if (found > 0)
                        points.wheels[i] = sum / static_cast<f32>(found);
                }
                // Where the cars couple on: the part's bones first, at its place on the car, as a bobsleigh's sled hangs
                // well under the track its car follows; else the car's own.
                const auto link_point = [&](std::string_view bone) -> std::optional<glm::vec3> {
                    if (const auto on_part = bone_of(car->part, bone))
                        return glm::vec3(part_place * (*on_part)[3]);
                    return bone_of(car->visual, bone).transform([](const glm::mat4& m) { return glm::vec3(m[3]); });
                };
                points.link_front = link_point("linkfront");
                points.link_rear = link_point("linkrear");
                model.car_fit = fit_car(&points);
            }
            else if (slot == kLinkSlot && !model.levels.empty())
            {
                // A link without bones at its ends reaches as far as its finest shape does, front to back.
                f32 low = std::numeric_limits<f32>::max(), high = std::numeric_limits<f32>::lowest();
                for (const ModelPart& part : model.levels.front().parts)
                    for (const ModelVertex& vertex : part.vertices)
                    {
                        low = std::min(low, vertex.position.z);
                        high = std::max(high, vertex.position.z);
                    }
                if (low <= high)
                    model.car_fit = CarFit { .length = high - low, .front_wheels = 0, .rear_wheels = high - low, .on_track = { 0, 0, (low + high) / 2 }, .link_front = 0, .link_rear = high - low, .link_height = 0, .link = true };
            }
        }

        // 8. The line the train carries its riders along, between its two splines.
        if (const ovl::Spline *left = spline_in(train_file->second, std::format("{}L_spline", train)), *right = spline_in(train_file->second, std::format("{}R_spline", train)); left != nullptr && right != nullptr)
            if (const auto line = track::middle_line(left, right))
            {
                model.carried = line->path;
                model.carried_ups = line->ups;
            }

        // 9. The riders' cameras. A car whose riders sit in its moving part, as a tub turning on its base, has its
        // cameras on that part.
        {
            const bool eyes_on_part = !bone_of(car->visual, "camerafront") && !bone_of(car->visual, "camerarear") && bone_of(car->part, "camerafront");
            const auto eye = [&](std::string_view bone) { return eyes_on_part ? bone_of(car->part, bone).transform([&](const glm::mat4& m) { return part_place * m; }) : bone_of(car->visual, bone); };
            const std::optional<glm::mat4> front = eye("camerafront");
            model.ride_eyes = { eye("nosecamera").or_else([&] { return front; }), front, eye("camerarear") };
            model.ride_eyes_on_part = eyes_on_part && model.car_part;
        }

        // 10. How it moves, from the train and the car.
        model.ride_look = found->camera;
        model.boat_handling = found->boat;
        model.mass = car->mass;
        model.rolling = found->rolling;
        model.resting = found->resting;
        model.air = found->air;
        model.trough = car->trough;
        model.swing_pivot = pivot.y;
        model.swing_arm = car->part.empty() ? pivot.y : part_pivot.y;
        model.stand_in = bone_of(car->visual, "dummy") || bone_of(car->part, "dummy");

        // 11. Where it splashes, by strength.
        constexpr std::array<std::string_view, 3> kStrengths { "low", "med", "high" };
        for (u8 strength = 0; strength < kStrengths.size(); ++strength)
        {
            if (const auto wake = bone_of(car->visual, std::format("wake{}01", kStrengths[strength])))
                model.splash_points.push_back({ .position = glm::vec3((*wake)[3]), .strength = strength, .wake = true });
            constexpr i32 kMostSplashes = 6; // Numbered from 01; seen up to 06
            for (i32 n = 1; n <= kMostSplashes; ++n)
                if (const auto splash = bone_of(car->visual, std::format("watersplash{}{:02}", kStrengths[strength], n)))
                    model.splash_points.push_back({ .position = glm::vec3((*splash)[3]), .strength = strength });
        }

        // 12. Its rowing motions, the time its doors take to open, and its seating.
        if (model.rig && std::ranges::all_of(car->rowing, [&](std::optional<i32> m) { return m && std::cmp_less(*m, model.rig->motions.size()); }))
            model.rowing = { static_cast<usize>(*car->rowing[0]), static_cast<usize>(*car->rowing[1]), static_cast<usize>(*car->rowing[2]) };
        for (usize i = 0; i < car->station_motions.size(); ++i)
            if (const std::optional<i32> m = car->station_motions[i]; m && std::cmp_less(*m, model.animation_seconds.size()))
                model.station_motions[i] = model.animation_seconds[static_cast<usize>(*m)];
        constexpr u8 kRideSeating = 35; ///< The seating number that leaves it to the ride
        if (const auto seating = static_cast<u8>(car->kind & 0xff); seating != kRideSeating)
            model.seating = seating;
        if (model.levels.empty())
            return std::nullopt;
        return model;
    }

} // namespace rct3::park::object