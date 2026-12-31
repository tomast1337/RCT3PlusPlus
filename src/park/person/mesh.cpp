// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/person/mesh.hpp"

#include "core/types.hpp"
#include "park/flexi_colours.hpp"
#include "park/person/motions.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <map>
#include <string>
#include <string_view>

namespace rct3::park::person
{

    namespace
    {

        constexpr f32 kCell = 0.25f;

        using Run = PersonRun;
        using Runs = PersonRuns;

        u32 word_at(const std::vector<std::byte>* bytes, usize at)
        {
            u32 v = 0;
            std::memcpy(&v, bytes->data() + at, sizeof v);
            return v;
        }

        glm::vec3 point_at(const ovl::FrameAnimation* motion, usize key_start, u16 point)
        {
            const u32 word = word_at(&motion->keys, key_start + usize { point } * 4);
            return { motion->offset[0] + static_cast<f32>(word >> 21) * motion->scale[0], motion->offset[1] + static_cast<f32>((word >> 11) & 0x3FF) * motion->scale[1], motion->offset[2] + static_cast<f32>(word & 0x7FF) * motion->scale[2] };
        }

        glm::vec3 normal_at(const ovl::FrameAnimation* motion, usize at)
        {
            glm::vec3 n { 0.0f };
            for (glm::length_t c = 0; c < 3; ++c)
                n[c] = (static_cast<f32>(std::to_integer<i32>(motion->keys[at + static_cast<usize>(c)])) - 127.5f) / 127.5f;
            return n;
        }

        /// The run for `texture` blended `blend`, made when missing; looking it up copies no name.
        Run& run_for(Runs* runs, std::string_view texture, object::PartBlend blend)
        {
            const auto found = runs->find(std::pair { texture, blend });
            return found != runs->end() ? found->second : (*runs)[{ std::string(texture), blend }];
        }

        /// The two keys of a piece's motion a person is between, and how far.
        struct PiecePose
        {
            const ovl::FrameAnimation* motion = nullptr;
            usize from = 0; ///< Offsets of the two keys in the motion's bytes
            usize to = 0;
            f32 along = 0;
        };

        /// How `piece` is posed for `person`; nothing when it has no corners or no keys for them.
        std::optional<PiecePose> piece_pose(const PieceModel* piece, const PlacedPerson* person)
        {
            const ovl::FrameMesh& mesh = piece->mesh;
            if (mesh.animations.empty() || mesh.corners.empty())
                return std::nullopt;
            const usize index = piece->motions[person->motion];
            const ovl::FrameAnimation& motion = mesh.animations[index < mesh.animations.size() ? index : 0];
            if (motion.times.empty())
                return std::nullopt;
            const KeyBlend blend = blend_keys(motion.times, person->time, motion_repeats(person->motion));
            const usize size = mesh.key_size();
            const PiecePose pose { &motion, blend.from * size, blend.to * size, blend.along };
            if (std::max(pose.from, pose.to) + size > motion.keys.size())
                return std::nullopt;
            return pose;
        }

        void add_piece(Runs* runs, const PieceModel* piece, const PlacedPerson* person, u8 colour)
        {
            const auto pose = piece_pose(piece, person);
            if (!pose)
                return;
            const ovl::FrameMesh& mesh = piece->mesh;
            const ovl::FrameAnimation& motion = *pose->motion;
            const usize from = pose->from;
            const usize to = pose->to;
            const usize normals = usize { mesh.points } * 4;
            Run& run = run_for(runs, piece->texture, object::PartBlend::Opaque);
            const auto base = static_cast<u32>(run.vertices.size());
            const glm::mat3 turn { person->world };
            const glm::vec2 cell = colour_cell(colour);
            for (const ovl::FrameCorner& corner : mesh.corners)
            {
                if (corner.point >= mesh.points || corner.normal >= mesh.normals)
                {
                    run.vertices.push_back({ glm::vec3(person->world[3]), glm::vec4(1.0f), { }, { 0.0f, 1.0f, 0.0f } });
                    continue;
                }
                const glm::vec3 at = glm::mix(point_at(&motion, from, corner.point), point_at(&motion, to, corner.point), pose->along);
                const usize n = normals + usize { corner.normal } * 3;
                const glm::vec3 normal = glm::mix(normal_at(&motion, from + n), normal_at(&motion, to + n), pose->along);
                run.vertices.push_back({ glm::vec3(person->world * glm::vec4(at, 1.0f)), glm::vec4(1.0f), glm::vec2(corner.uv[0], corner.uv[1]) + cell, turn * normal });
            }
            for (const u16 i : mesh.indices)
                run.indices.push_back(base + (i < mesh.corners.size() ? i : 0));
        }

        /// Fills `posed` with the bones of `head` posed for `person`, each as model to park.
        void pose_bones(const HeadModel* head, const PlacedPerson* person, std::vector<glm::mat4>* posed)
        {
            std::vector<glm::mat4>& bones = *posed;
            bones.assign(head->parents.size(), person->world);
            const usize index = head->motion_index[person->motion];
            const ovl::SimpleAnim* motion = nullptr;
            if (index < head->motions.size() && head->motions[index])
                motion = &*head->motions[index];
            else if (!head->motions.empty() && head->motions.front())
                motion = &*head->motions.front();
            if (motion == nullptr || motion->times.empty() || motion->channels == 0)
                return;
            const KeyBlend blend = blend_keys(motion->times, person->time, motion_repeats(person->motion));
            const auto sample = [&](usize key, usize bone) -> const ovl::SimpleAnimSample& { return motion->samples[key * motion->channels + bone]; };
            for (usize bone = 0; bone < bones.size() && bone < motion->channels; ++bone)
            {
                if ((std::max(blend.from, blend.to) + 1) * motion->channels > motion->samples.size())
                    break;
                const ovl::SimpleAnimSample& a = sample(blend.from, bone);
                const ovl::SimpleAnimSample& b = sample(blend.to, bone);
                // The two stored axes are blended as they are; they stay close enough to square between keys.
                std::array<glm::vec3, 3> rows { };
                for (usize r = 0; r < 2; ++r)
                {
                    for (glm::length_t c = 0; c < 3; ++c)
                    {
                        const auto unpack = [&](const ovl::SimpleAnimSample& s) { return static_cast<f32>(s.packed[r * 3 + static_cast<usize>(c)]) / 32767.0f; };
                        rows[r][c] = glm::mix(unpack(a), unpack(b), blend.along);
                    }
                }
                rows[2] = glm::cross(rows[0], rows[1]);
                const glm::vec3 at = glm::mix(glm::vec3(a.vector[0], a.vector[1], a.vector[2]), glm::vec3(b.vector[0], b.vector[1], b.vector[2]), blend.along);
                const glm::mat4 local { glm::vec4(rows[0], 0.0f), glm::vec4(rows[1], 0.0f), glm::vec4(rows[2], 0.0f), glm::vec4(at, 1.0f) };
                const std::optional<ovl::BoneIndex> parent = head->parents[bone];
                bones[bone] = (parent ? bones[parent->value] : person->world) * local;
            }
            // Turned to look at something: the head bone and all that hangs from it, about the upright through it.
            if (person->head_turn.value != 0 && head->turns < bones.size())
            {
                const glm::vec3 pivot { bones[head->turns][3] };
                const glm::mat4 turn = glm::translate(glm::mat4(1.0f), pivot) * glm::rotate(glm::mat4(1.0f), person->head_turn.value, glm::normalize(glm::vec3(person->world[1]))) * glm::translate(glm::mat4(1.0f), -pivot);
                // Kept on the thread, like the bones.
                thread_local std::vector<bool> under;
                under.assign(bones.size(), false);
                for (usize bone = 0; bone < bones.size(); ++bone)
                {
                    const std::optional<ovl::BoneIndex> parent = head->parents[bone];
                    under[bone] = bone == head->turns || (parent && under[parent->value]);
                    if (under[bone])
                        bones[bone] = turn * bones[bone];
                }
            }
        }

        void add_head(Runs* runs, const HeadModel* head, const PlacedPerson* person, usize level)
        {
            if (level >= head->skins.size() || !head->skins[level])
                return;
            const ovl::SimpleSkin& skin = *head->skins[level];
            // Kept on the thread (each build runs on its own), so posing a head allocates nothing.
            thread_local std::vector<glm::mat4> bones;
            pose_bones(head, person, &bones);
            Run& run = run_for(runs, head->texture, object::PartBlend::Opaque);
            const auto base = static_cast<u32>(run.vertices.size());
            const glm::vec2 cell = colour_cell(person->look.colours[0]);
            usize vertex = 0;
            for (usize part = 0; part < skin.part_vertex_counts.size(); ++part)
            {
                const glm::mat4& bone = part < bones.size() ? bones[part] : person->world;
                const glm::mat3 turn { bone };
                for (u32 k = 0; k < skin.part_vertex_counts[part] && vertex < skin.vertices.size(); ++k, ++vertex)
                {
                    const ovl::SimpleSkinVertex& v = skin.vertices[vertex];
                    const glm::vec3 at { v.position[0], v.position[1], v.position[2] };
                    const glm::vec3 normal { v.normal[0], v.normal[1], v.normal[2] };
                    run.vertices.push_back({ glm::vec3(bone * glm::vec4(at, 1.0f)), glm::vec4(1.0f), glm::vec2(v.uv[0], v.uv[1]) + cell, glm::normalize(turn * normal) });
                }
            }
            const auto count = static_cast<u32>(run.vertices.size()) - base;
            for (const u16 i : skin.indices)
                run.indices.push_back(base + (i < count ? i : 0));
        }

        void add_set(Runs* runs, const PersonLibrary* library, const PartSet* set, const PlacedPerson* person, usize section)
        {
            if (set == nullptr)
                return;
            const usize level = std::min(person->level, kPersonLevels - 1);
            const PartLevel& pieces = (person->look.swimwear ? set->swim_levels : set->levels)[level];
            for (const usize piece : pieces.fixed)
            {
                const PieceModel& model = library->piece(piece);
                if (model.left_hand)
                    continue;
                add_piece(runs, &model, person, person->look.colours[model.channel < 3 ? model.channel : 0]);
            }
            for (usize k = 0; k < pieces.optional.size() && k < 32; ++k)
            {
                if ((person->look.optionals[section] >> k & 1u) == 0 || !pieces.optional[k])
                    continue;
                const PieceModel& model = library->piece(*pieces.optional[k]);
                // Their own float shows only in the float motions; the rest leave it folded up at them.
                if (model.texture.contains("inflatable") && (person->motion < motion::kFloatFirst || person->motion > motion::kFloatLast))
                    continue;
                add_piece(runs, &model, person, person->look.colours[model.channel < 3 ? model.channel : 0]);
            }
            const auto& head = person->look.swimwear ? set->swim_head : set->head;
            if (head && level < 2)
                add_head(runs, &library->head(*head), person, level);
        }

        void add_held(Runs* runs, const object::ObjectModel* held, const glm::mat4* place)
        {
            if (held->levels.empty())
                return;
            const glm::mat3 turn { *place };
            for (const object::ModelPart& part : held->levels.front().parts)
            {
                // A picture with no colours to paint is named as it is: looked up without building its name.
                Run& run = (part.slots & kSlotBits) == 0 ? run_for(runs, part.texture, part.blend) : (*runs)[{ painted_name(part.texture, part.slots, { }), part.blend }];
                const auto base = static_cast<u32>(run.vertices.size());
                for (const object::ModelVertex& v : part.vertices)
                    run.vertices.push_back({ glm::vec3(*place * glm::vec4(v.position, 1.0f)), glm::vec4(1.0f), v.uv, glm::normalize(turn * v.normal) });
                for (const u32 i : part.indices)
                    run.indices.push_back(base + (i < part.vertices.size() ? i : 0));
            }
        }

    } // namespace

    std::optional<glm::vec3> left_hand(const PersonLibrary* library, const PlacedPerson* person)
    {
        const PartSet* body = person->look.body;
        if (body == nullptr)
            return std::nullopt;
        const usize level = std::min(person->level, kPersonLevels - 1);
        for (const usize piece : (person->look.swimwear ? body->swim_levels : body->levels)[level].fixed)
        {
            if (const PieceModel& model = library->piece(piece); model.left_hand)
                return socket_point(&model, person);
        }
        return std::nullopt;
    }

    std::optional<glm::mat4> hand_place(const PersonLibrary* library, const PlacedPerson* person)
    {
        const PartSet* body = person->look.body;
        if (body == nullptr)
            return std::nullopt;
        const usize level = std::min(person->level, kPersonLevels - 1);
        for (const usize piece : (person->look.swimwear ? body->swim_levels : body->levels)[level].fixed)
        {
            const PieceModel& model = library->piece(piece);
            if (!model.left_hand || model.mesh.animations.empty())
                continue;
            const usize index = model.motions[person->motion];
            const ovl::FrameAnimation& motion = model.mesh.animations[index < model.mesh.animations.size() ? index : 0];
            if (motion.sockets.size() != motion.times.size() || motion.times.empty())
                return std::nullopt;
            const KeyBlend blend = blend_keys(motion.times, person->time, motion_repeats(person->motion));
            const auto turn = [](const ovl::SocketKey& key) {
                const glm::vec3 axis_angle { key.turn[0], key.turn[1], key.turn[2] };
                const f32 angle = glm::length(axis_angle);
                return angle > 1e-6f ? glm::angleAxis(angle, axis_angle / angle) : glm::quat(1, 0, 0, 0);
            };
            const ovl::SocketKey& from = motion.sockets[blend.from];
            const ovl::SocketKey& to = motion.sockets[blend.to];
            const glm::vec3 at = glm::mix(glm::vec3(from.at[0], from.at[1], from.at[2]), glm::vec3(to.at[0], to.at[1], to.at[2]), blend.along);
            return glm::translate(glm::mat4(1.0f), at) * glm::mat4_cast(glm::slerp(turn(from), turn(to), blend.along));
        }
        return std::nullopt;
    }

    f32 motion_seconds(const PersonLibrary* library, const PlacedPerson* person)
    {
        const PartSet* body = person->look.body;
        if (body == nullptr)
            return 0;
        const usize level = std::min(person->level, kPersonLevels - 1);
        for (const usize piece : (person->look.swimwear ? body->swim_levels : body->levels)[level].fixed)
        {
            const PieceModel& model = library->piece(piece);
            const auto& animations = model.mesh.animations;
            if (const usize index = model.motions[person->motion]; index < animations.size() && !animations[index].times.empty())
                return animations[index].times.back();
        }
        return 0;
    }

    std::optional<glm::vec3> socket_point(const PieceModel* socket, const PlacedPerson* person)
    {
        // The middle of the socket's triangle, posed as a piece would be, at the person's own place.
        const auto pose = piece_pose(socket, person);
        if (!pose)
            return std::nullopt;
        const ovl::FrameMesh& mesh = socket->mesh;
        glm::vec3 sum { 0.0f };
        for (const ovl::FrameCorner& corner : mesh.corners)
            if (corner.point < mesh.points && corner.normal < mesh.normals)
                sum += glm::mix(point_at(pose->motion, pose->from, corner.point), point_at(pose->motion, pose->to, corner.point), pose->along);
        return sum / static_cast<f32>(mesh.corners.size());
    }

    std::optional<f32> walk_pace(const PieceModel* legs, i32 number)
    {
        // Over each step from key to key, the lowest point is a foot on the ground; its slide back (people face
        // +z) over the step's time is the walker's speed. The middle value leaves out the steps where the feet
        // swap.
        const ovl::FrameMesh& mesh = legs->mesh;
        const usize walk = legs->motions[number];
        if (mesh.points == 0 || walk >= mesh.animations.size())
            return std::nullopt;
        const ovl::FrameAnimation& motion = mesh.animations[walk];
        const usize keys = motion.times.size();
        const usize size = mesh.key_size();
        if (keys < 2 || keys * size > motion.keys.size())
            return std::nullopt;
        std::vector<f32> speeds;
        for (usize k = 0; k < keys; ++k)
        {
            u16 lowest = 0;
            for (u16 p = 1; p < mesh.points; ++p)
                if (point_at(&motion, k * size, p).y < point_at(&motion, k * size, lowest).y)
                    lowest = p;
            const f32 step = motion.times[k] - (k == 0 ? 0.0f : motion.times[k - 1]);
            if (step > 0)
                speeds.push_back((point_at(&motion, k * size, lowest).z - point_at(&motion, (k + 1) % keys * size, lowest).z) / step);
        }
        if (speeds.empty())
            return std::nullopt;
        std::ranges::nth_element(speeds, speeds.begin() + static_cast<std::ptrdiff_t>(speeds.size() / 2));
        const f32 pace = speeds[speeds.size() / 2];
        return pace > 0 ? std::optional(pace) : std::nullopt;
    }

    glm::vec2 colour_cell(u8 colour)
    {
        return { static_cast<f32>(colour & 3) * kCell, -static_cast<f32>((colour >> 2) & 3) * kCell };
    }

    namespace
    {
        /// Makes batch `at` of `batches` show `count` indices from `first` of `texture`, added when missing. Kept
        /// batches keep their names' memory, so a mesh built again in an old one's lists allocates none for them.
        void set_batch(std::vector<object::ObjectBatch>* batches, usize at, std::string_view texture, object::PartBlend blend, u32 first, u32 count)
        {
            if (at == batches->size())
                batches->emplace_back();
            object::ObjectBatch& batch = (*batches)[at];
            batch.texture.assign(texture);
            batch.picture.assign(texture);
            batch.colours = { };
            batch.blend = blend;
            batch.first = first;
            batch.count = count;
            batch.one_sided = false;
            batch.chain = 0;
        }

        /// Empties `runs`, then fills them with `people`.
        void gather_people(Runs* runs, const PersonLibrary* library, std::span<const PlacedPerson> people)
        {
            for (auto& [texture, run] : *runs)
            {
                run.vertices.clear();
                run.indices.clear();
            }
            for (const PlacedPerson& person : people)
            {
                add_set(runs, library, person.look.head, &person, 0);
                add_set(runs, library, person.look.body, &person, 1);
                add_set(runs, library, person.look.legs, &person, 2);
                if (person.held != nullptr && person.look.body == nullptr)
                    add_held(runs, person.held, &person.world);
                else if (person.held != nullptr)
                {
                    if (const auto hand = left_hand(library, &person))
                    {
                        const glm::mat4 held = glm::translate(person.world, *hand);
                        add_held(runs, person.held, &held);
                    }
                }
                if (person.tool != nullptr)
                {
                    if (const auto hand = hand_place(library, &person))
                    {
                        const glm::mat4 tool = person.world * *hand;
                        add_held(runs, person.tool, &tool);
                    }
                }
            }
        }
    } // namespace

    object::ObjectMesh person_mesh(const PersonLibrary* library, std::span<const PlacedPerson> people, PersonRuns* runs, object::ObjectMesh reused)
    {
        gather_people(runs, library, people);
        reused.vertices.clear();
        reused.indices.clear();
        object::ObjectMesh mesh { .vertices = std::move(reused.vertices), .indices = std::move(reused.indices), .batches = std::move(reused.batches), .drawn = people.size() };
        usize vertices = 0;
        usize indices = 0;
        for (const auto& [key, run] : *runs)
        {
            vertices += run.vertices.size();
            indices += run.indices.size();
        }
        mesh.vertices.reserve(vertices);
        mesh.indices.reserve(indices);
        usize batches = 0;
        for (auto& [key, run] : *runs)
        {
            if (run.vertices.empty())
                continue; // A picture only an earlier mesh had
            const auto& [texture, blend] = key;
            const auto base = static_cast<u32>(mesh.vertices.size());
            set_batch(&mesh.batches, batches++, texture, blend, static_cast<u32>(mesh.indices.size()), static_cast<u32>(run.indices.size()));
            mesh.vertices.insert(mesh.vertices.end(), run.vertices.begin(), run.vertices.end());
            for (const u32 i : run.indices)
                mesh.indices.push_back(base + i);
        }
        mesh.batches.resize(batches);
        return mesh;
    }

    MovingMeshes carried_people_meshes(const PersonLibrary* library, std::span<const std::span<const PlacedPerson>> groups, PersonRuns* runs, PersonRuns* gathered, MovingMeshes reused)
    {
        for (auto& [texture, run] : *gathered)
            run.indices.clear();
        MovingMeshes out { .mesh = { .vertices = std::move(reused.mesh.vertices), .indices = std::move(reused.mesh.indices), .batches = std::move(reused.mesh.batches) }, .own = std::move(reused.own), .ends = std::move(reused.ends), .places = std::move(reused.places) };
        out.mesh.vertices.clear();
        out.mesh.indices.clear();
        out.own.clear();
        out.ends.clear();
        for (const std::span<const PlacedPerson> people : groups)
        {
            // The group's vertices stay together, as one piece to move; its triangles join those of the same
            // picture from every group.
            gather_people(runs, library, people);
            for (const auto& [key, run] : *runs)
            {
                const auto base = static_cast<u32>(out.own.size());
                out.own.insert(out.own.end(), run.vertices.begin(), run.vertices.end());
                auto& indices = (*gathered)[key].indices;
                for (const u32 i : run.indices)
                    indices.push_back(base + i);
            }
            out.ends.push_back(static_cast<u32>(out.own.size()));
            out.mesh.drawn += people.size();
        }
        usize batches = 0;
        for (const auto& [key, run] : *gathered)
        {
            if (run.indices.empty())
                continue;
            const auto& [texture, blend] = key;
            set_batch(&out.mesh.batches, batches++, texture, blend, static_cast<u32>(out.mesh.indices.size()), static_cast<u32>(run.indices.size()));
            out.mesh.indices.insert(out.mesh.indices.end(), run.indices.begin(), run.indices.end());
        }
        out.mesh.batches.resize(batches);
        out.mesh.vertices = out.own;
        out.places.assign(groups.size(), glm::mat4(1.0f));
        return out;
    }

} // namespace rct3::park::person