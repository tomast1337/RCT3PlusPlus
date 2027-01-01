// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/advert_boards.hpp"

#include "image/picture_file.hpp"
#include "logging/log.hpp"
#include "park/advert_pictures.hpp"
#include "scene/park/scene.hpp"

#include <algorithm>

namespace rct3::scene
{

    std::vector<std::filesystem::path> picture_roots(const park::ParkScene* scene)
    {
        std::vector<std::filesystem::path> roots;
        if (scene->saves.data)
            roots.push_back(scene->saves.data->folder(config::UserFolder::Pictures));
        if (scene->saves.game_saves)
            roots.push_back(scene->saves.game_saves->parent_path() / rct3::park::kPicturesFolder);
        return roots;
    }

    /// How far the picture stands in front of the board's face, in metres. Chosen by eye.
    constexpr f32 kFaceLift = 0.01f;

    void update_advert_boards(render::Device* device, park::ParkScene* scene)
    {
        AdvertBoards& b = scene->advert_boards;
        if (!b.stale && b.counted == scene->objects.size())
            return;
        b.stale = false;
        b.counted = scene->objects.size();
        b.meshes.clear();
        const std::vector<std::filesystem::path> roots = picture_roots(scene);
        for (const save::model::PlacedObject& o : scene->objects)
        {
            if (!o.advert || *o.advert < save::model::kOwnAdvert || static_cast<usize>(*o.advert - save::model::kOwnAdvert) >= scene->adverts.pictures.size())
                continue;
            const std::string& name = scene->adverts.pictures[static_cast<usize>(*o.advert - save::model::kOwnAdvert)];
            const auto found = scene->models.find(rct3::park::object::model_ref(&o));
            if (name.empty() || found == scene->models.end() || b.missing.contains(name))
                continue;
            if (!b.pictures.contains(name))
            {
                const auto path = rct3::park::find_saved_picture(name, roots);
                auto picture = path ? image::load_picture(&*path) : std::unexpected(std::string("not found"));
                std::map<std::string, ovl::texture::RgbaImage, std::less<>> images;
                if (picture)
                    images.emplace(name, std::move(*picture));
                auto uploaded = picture ? ui::upload_textures(device, &images) : std::unexpected(picture.error());
                if (!uploaded)
                {
                    logging::logger("park").info("billboard picture {}: {}", name, uploaded.error());
                    b.missing.insert(name);
                    continue;
                }
                b.pictures.merge(*uploaded);
            }
            // A copy of the model holding only its face, painted with the picture.
            rct3::park::object::ObjectModels model { *found };
            bool face = false;
            for (rct3::park::object::ModelLevel& level : model.begin()->second.levels)
            {
                std::erase_if(level.parts, [](const rct3::park::object::ModelPart& p) { return !p.advert; });
                for (rct3::park::object::ModelPart& part : level.parts)
                {
                    part.texture = name;
                    part.slots = 0;
                    face = true;
                }
            }
            if (!face)
                continue;
            rct3::park::object::ObjectMesh mesh = rct3::park::object::object_mesh(std::span(&o, 1), &model, &scene->grid);
            for (rct3::park::object::ObjectBatch& batch : mesh.batches)
                batch.texture = batch.picture;
            // The board's own face is drawn too, with its blank picture; standing the copy a little in front of it
            // keeps the two from fighting over the same depth.
            for (rct3::park::GroundVertex& v : mesh.vertices)
                v.position += v.normal * kFaceLift;
            b.meshes.push_back(std::move(mesh));
        }
    }

    void draw_advert_boards(render::Device* device, const park::ParkScene* scene, glm::mat4 transform, const render::SceneLight* light)
    {
        for (const rct3::park::object::ObjectMesh& mesh : scene->advert_boards.meshes)
        {
            if (mesh.indices.empty())
                continue;
            const auto vertices = device->allocate_transient(std::as_bytes(std::span(mesh.vertices)));
            const auto indices = device->allocate_transient(std::as_bytes(std::span(mesh.indices)));
            if (!vertices || !indices)
                return;
            for (const rct3::park::object::ObjectBatch& batch : mesh.batches)
            {
                const auto texture = scene->advert_boards.pictures.find(batch.texture);
                if (texture == scene->advert_boards.pictures.end())
                    continue;
                render::PipelineHandle pipeline = scene->object_pipeline;
                if (const auto front = scene->front_only.find(pipeline.id); batch.one_sided && front != scene->front_only.end())
                    pipeline = front->second;
                render::DrawCommand draw;
                draw.pipeline = pipeline;
                draw.vertices = *vertices;
                draw.indices = *indices;
                draw.index_type = render::IndexType::U32;
                draw.first = batch.first;
                draw.count = batch.count;
                draw.transform = transform;
                draw.texture = texture->second.handle;
                draw.filter = render::Filter::Linear;
                draw.address = render::AddressMode::Clamp;
                draw.light = *light;
                device->draw(draw);
            }
        }
    }

    void destroy_advert_boards(render::Device* device, AdvertBoards* boards)
    {
        ui::destroy_textures(device, &boards->pictures);
        boards->meshes.clear();
        boards->missing.clear();
        boards->stale = true;
    }

} // namespace rct3::scene
