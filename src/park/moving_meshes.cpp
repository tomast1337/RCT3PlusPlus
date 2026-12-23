// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/moving_meshes.hpp"

#include "core/empty.hpp"
#include "core/types.hpp"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <iterator>
#include <map>
#include <numeric>
#include <string>
#include <tuple>
#include <utility>

namespace rct3::park
{

    MovingMeshes moving_meshes(std::span<const save::model::PlacedObject> objects, const object::ObjectModels* models, const save::model::TerrainGrid* grid)
    {
        // Each object alone at the origin, and the pieces of those drawn apart after them.
        std::vector<object::ObjectMesh> alone;
        std::vector<object::ObjectMesh> joints;
        alone.reserve(objects.size());
        for (const save::model::PlacedObject& o : objects)
        {
            const auto model = models->find(object::model_ref(&o));
            const usize apart = model == models->end() ? 0 : object::pieces_apart(&model->second);
            // Built where the model stands, for the caller to move.
            const object::Fitted at_origin { { o.id, glm::mat4(1.0f) } };
            if (apart == 0)
            {
                alone.push_back(object::object_mesh(std::span(&o, 1), models, grid, { }, &core::kEmpty<object::ColourOverrides>, &core::kEmpty<object::Leans>, &at_origin));
                continue;
            }
            for (i32 joint = -1; joint < static_cast<i32>(apart); ++joint)
            {
                object::ObjectModels one;
                object::ObjectModel& piece = one[model->first] = model->second;
                for (object::ModelLevel& level : piece.levels)
                    std::erase_if(level.parts, [&](const object::ModelPart& part) { return part.bone != joint; });
                (joint < 0 ? alone : joints).push_back(object::object_mesh(std::span(&o, 1), &one, grid, { }, &core::kEmpty<object::ColourOverrides>, &core::kEmpty<object::Leans>, &at_origin));
            }
        }
        alone.insert(alone.end(), std::make_move_iterator(joints.begin()), std::make_move_iterator(joints.end()));
        return gathered_meshes(alone);
    }

    std::vector<glm::mat4> arm_moves(std::span<const glm::mat4> joints, std::span<const f32> degrees)
    {
        std::vector<glm::mat4> moves;
        glm::mat4 carried(1.0f);
        for (usize j = 0; j < joints.size(); ++j)
        {
            const f32 turn = j < degrees.size() ? glm::radians(degrees[j]) : 0.0f;
            // Turned in the joint's own space: taken there from the model's, turned, and put back.
            carried = carried * joints[j] * glm::rotate(glm::mat4(1.0f), turn, j == 0 ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0)) * glm::inverse(joints[j]);
            moves.push_back(carried);
        }
        return moves;
    }

    glm::mat4 part_move(const object::CarPart* part, const glm::mat4* place, units::Radians swung)
    {
        const glm::mat3 turned(*place * part->pivot);
        if (glm::determinant(turned) == 0)
            return glm::mat4(1.0f); // A car out of sight stands nowhere
        // The world's up and the part's in the pivot's space, each seen along the line it turns about; turned
        // from the one to the other. Seen end on, either is nothing, and any turn is as level as none. A part sprung
        // to its car, or turned by its track, rests as it sits on it.
        f32 turn = swung.value;
        if (part->moves.spring <= 0 && !part->turned_by_track && part->moves.motion != ovl::PartMotion::Spins)
        {
            const glm::vec3 world_up = glm::inverse(turned) * glm::vec3(0, 1, 0);
            const glm::vec3 to = world_up - part->axis * glm::dot(world_up, part->axis);
            const glm::vec3 from = part->up - part->axis * glm::dot(part->up, part->axis);
            turn += std::atan2(glm::dot(part->axis, glm::cross(from, to)), glm::dot(from, to));
        }
        return part->pivot * glm::rotate(glm::mat4(1.0f), turn, part->axis) * glm::inverse(part->pivot);
    }

    BonedMeshes boned_meshes(const save::model::PlacedObject* object, const object::ObjectModel* model, const save::model::TerrainGrid* grid)
    {
        std::vector<object::ObjectMesh> alone;
        std::vector<VertexSkin> skins;
        if (model->rig && model->rig_level < model->levels.size())
            for (const object::ModelPart& part : model->levels[model->rig_level].parts)
            {
                object::ObjectModels one;
                object::ObjectModel& piece = one[object::model_key(object)];
                piece.positioning = model->positioning;
                piece.levels = { object::ModelLevel { .distance = 0, .parts = { part }, .billboard = std::nullopt } };
                const object::Fitted at_origin { { object->id, glm::mat4(1.0f) } };
                alone.push_back(object::object_mesh(std::span(object, 1), &one, grid, { }, &core::kEmpty<object::ColourOverrides>, &core::kEmpty<object::Leans>, &at_origin));
                // One part makes one run, so the piece keeps the part's vertex order, unless it was left out.
                const usize before = skins.size();
                for (const object::ModelVertex& v : part.vertices)
                    skins.push_back({ v.bones, v.weights });
                skins.resize(before + alone.back().vertices.size());
            }
        MovingMeshes out = gathered_meshes(alone);
        out.skins = std::move(skins);
        std::vector<i32> bones(model->rig ? model->rig->parents.size() : 0);
        std::iota(bones.begin(), bones.end(), 0);
        out.places.assign(bones.size(), glm::mat4(1.0f));
        return BonedMeshes { std::move(out), std::move(bones) };
    }

    MovingMeshes gathered_meshes(std::span<const object::ObjectMesh> alone)
    {
        MovingMeshes out;
        for (const object::ObjectMesh& one : alone)
        {
            out.own.insert(out.own.end(), one.vertices.begin(), one.vertices.end());
            out.ends.push_back(static_cast<u32>(out.own.size()));
            out.mesh.drawn += one.drawn;
            out.mesh.missing += one.missing;
        }
        std::map<std::tuple<std::string, object::PartBlend, bool>, usize> batch_of;
        std::vector<std::vector<u32>> indices;
        for (usize i = 0; i < alone.size(); ++i)
        {
            const u32 base = i == 0 ? 0 : out.ends[i - 1];
            for (const object::ObjectBatch& batch : alone[i].batches)
            {
                const auto [at, added] = batch_of.try_emplace({ batch.texture, batch.blend, batch.one_sided }, out.mesh.batches.size());
                if (added)
                {
                    out.mesh.batches.push_back(batch);
                    indices.emplace_back();
                }
                for (u32 k = batch.first; k < batch.first + batch.count; ++k)
                    indices[at->second].push_back(base + alone[i].indices[k]);
            }
        }
        for (usize b = 0; b < out.mesh.batches.size(); ++b)
        {
            out.mesh.batches[b].first = static_cast<u32>(out.mesh.indices.size());
            out.mesh.batches[b].count = static_cast<u32>(indices[b].size());
            out.mesh.indices.insert(out.mesh.indices.end(), indices[b].begin(), indices[b].end());
        }
        out.mesh.vertices = out.own;
        out.places.assign(alone.size(), glm::mat4(1.0f));
        return out;
    }

    void move_meshes(MovingMeshes* meshes, std::span<const glm::mat4> places)
    {
        if (!meshes->skins.empty())
        {
            if (std::ranges::equal(meshes->places, places))
                return;
            meshes->places.assign(places.begin(), places.end());
            if (places.empty())
                return;
            // Plain arithmetic, as below. Most vertices follow one bone whole and need no blend.
            for (usize v = 0; v < meshes->own.size() && v < meshes->skins.size(); ++v)
            {
                const VertexSkin& skin = meshes->skins[v];
                glm::vec4 blend[4]; // Columns of the blended place, when there is a blend
                const glm::vec4* c = &places[skin.bones[0] < places.size() ? skin.bones[0] : 0][0];
                if (skin.weights[0] != 255)
                {
                    f32 m[16] { };
                    f32 total = 0;
                    for (usize k = 0; k < 4; ++k)
                    {
                        if (skin.weights[k] == 0 || skin.bones[k] >= places.size())
                            continue;
                        const f32 w = static_cast<f32>(skin.weights[k]) / 255.0f;
                        const glm::mat4& from = places[skin.bones[k]];
                        for (glm::length_t col = 0; col < 4; ++col)
                            for (glm::length_t row = 0; row < 4; ++row)
                                m[col * 4 + row] += w * from[col][row];
                        total += w;
                    }
                    if (total > 0)
                    {
                        for (usize col = 0; col < 4; ++col)
                            blend[col] = { m[col * 4], m[col * 4 + 1], m[col * 4 + 2], m[col * 4 + 3] };
                        c = blend;
                    }
                }
                const glm::vec3& p = meshes->own[v].position;
                const glm::vec3& n = meshes->own[v].normal;
                glm::vec3& to_p = meshes->mesh.vertices[v].position;
                glm::vec3& to_n = meshes->mesh.vertices[v].normal;
                to_p.x = c[0].x * p.x + c[1].x * p.y + c[2].x * p.z + c[3].x;
                to_p.y = c[0].y * p.x + c[1].y * p.y + c[2].y * p.z + c[3].y;
                to_p.z = c[0].z * p.x + c[1].z * p.y + c[2].z * p.z + c[3].z;
                to_n.x = c[0].x * n.x + c[1].x * n.y + c[2].x * n.z;
                to_n.y = c[0].y * n.x + c[1].y * n.y + c[2].y * n.z;
                to_n.z = c[0].z * n.x + c[1].z * n.y + c[2].z * n.z;
                // Blended turns shorten a normal.
                const f32 length = c == blend ? std::sqrt(to_n.x * to_n.x + to_n.y * to_n.y + to_n.z * to_n.z) : 0.0f;
                if (length > 0)
                    to_n /= length;
            }
            return;
        }
        u32 first = 0;
        for (usize i = 0; i < meshes->ends.size() && i < places.size(); ++i)
        {
            const glm::mat4& m = places[i];
            if (meshes->places[i] == m)
            {
                first = meshes->ends[i];
                continue;
            }
            meshes->places[i] = m;
            // Plain arithmetic: thousands of vertices a frame, and vector types cost calls in unoptimised builds.
            const glm::vec4* c = &m[0]; // The four columns
            for (u32 v = first; v < meshes->ends[i]; ++v)
            {
                const glm::vec3& p = meshes->own[v].position;
                const glm::vec3& n = meshes->own[v].normal;
                glm::vec3& to_p = meshes->mesh.vertices[v].position;
                glm::vec3& to_n = meshes->mesh.vertices[v].normal;
                to_p.x = c[0].x * p.x + c[1].x * p.y + c[2].x * p.z + c[3].x;
                to_p.y = c[0].y * p.x + c[1].y * p.y + c[2].y * p.z + c[3].y;
                to_p.z = c[0].z * p.x + c[1].z * p.y + c[2].z * p.z + c[3].z;
                to_n.x = c[0].x * n.x + c[1].x * n.y + c[2].x * n.z;
                to_n.y = c[0].y * n.x + c[1].y * n.y + c[2].y * n.z;
                to_n.z = c[0].z * n.x + c[1].z * n.y + c[2].z * n.z;
            }
            first = meshes->ends[i];
        }
    }

} // namespace rct3::park
