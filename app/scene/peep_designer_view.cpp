// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/peep_designer_view.hpp"

#include "config/game/saves.hpp"
#include "config/text_file.hpp"
#include "logging/log.hpp"
#include "park/camera.hpp"
#include "park/daylight.hpp"
#include "park/person/group_editing.hpp"
#include "park/person/group_file.hpp"
#include "park/person/mesh.hpp"
#include "park/person/motions.hpp"
#include "park/terrain_mesh.hpp"
#include "scene/ride_placing.hpp"
#include "strings/ascii.hpp"
#include "ui/ui_renderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <system_error>
#include <vector>

namespace rct3::scene
{

    namespace
    {

        namespace fs = std::filesystem;
        namespace person = rct3::park::person;
        using ui::screens::front::DesignerGroup;

        constexpr std::string_view kCharacterFolder = "Characters";
        constexpr std::array<render::VertexAttribute, 5> kVertexAttributes = { {
            { 0, render::VertexFormat::Float3, offsetof(rct3::park::GroundVertex, position) },
            { 1, render::VertexFormat::Float4, offsetof(rct3::park::GroundVertex, colour) },
            { 2, render::VertexFormat::Float2, offsetof(rct3::park::GroundVertex, uv) },
            { 3, render::VertexFormat::Float3, offsetof(rct3::park::GroundVertex, normal) },
            { 6, render::VertexFormat::Float2, offsetof(rct3::park::GroundVertex, sway) },
        } };
        constexpr render::Color kPictureBack = render::hex("#00000000"); ///< Clear: the member stands on the disc

        std::optional<fs::path> our_folder(const PeepDesignerView* view)
        {
            if (!view->data)
                return std::nullopt;
            return view->data->folder(config::UserFolder::Guests);
        }

        /// The groups in `folder`, by file name, read in name order; files that are not groups are left out.
        void read_groups(const fs::path* folder, bool game_file, std::vector<DesignerGroup>* into)
        {
            std::error_code error;
            std::vector<fs::path> files;
            for (const auto& entry : fs::directory_iterator(*folder, error))
                if (entry.is_regular_file(error) && strings::equals_ignoring_case(entry.path().extension().string(), ".txt"))
                    files.push_back(entry.path());
            std::ranges::sort(files);
            for (const fs::path& path : files)
            {
                const std::string name = path.filename().string();
                if (std::ranges::any_of(*into, [&](const DesignerGroup& g) { return strings::equals_ignoring_case(g.file_name, name); }))
                    continue; // One of ours by the same name stands in for the game's
                if (fs::file_size(path, error) > person::kMostGroupFileBytes)
                {
                    logging::logger("ui").warning("peep designer: {}: {}", path.string(), person::to_string(person::GroupFileError::TooBig));
                    continue;
                }
                std::ifstream in(path, std::ios::binary);
                const std::vector<char> chars { std::istreambuf_iterator<char>(in), { } };
                auto group = person::read_group(std::as_bytes(std::span(chars)));
                if (!group)
                {
                    logging::logger("ui").warning("peep designer: {}: {}", path.string(), person::to_string(group.error()));
                    continue;
                }
                if (group->dropped > 0)
                    logging::logger("ui").warning("peep designer: {}: {} members past the first {} left out", path.string(), group->dropped, person::kMostGroupMembers);
                into->push_back({ .file = std::move(*group), .file_name = name, .game_file = game_file });
            }
        }

        person::GroupWardrobe read_wardrobe(const config::game::GameInstall* install)
        {
            person::GroupWardrobe wardrobe;
            for (usize k = 0; k < person::kPersonKindCount; ++k)
            {
                const auto folder = install->find(std::format("{}/{}", kCharacterFolder, person::kPersonKinds[k].folder));
                if (!folder)
                    continue;
                std::error_code error;
                for (const auto& entry : fs::directory_iterator(*folder, error))
                    person::add_wardrobe_file(&wardrobe, static_cast<person::PersonKind>(k), entry.path().filename().string());
            }
            return wardrobe;
        }

        /// The member as the park draws them: the sets they wear, their swimsuit's when it is shown, and their colours.
        person::PersonLook look_of(person::PersonLibrary* library, const person::GroupMember* member, bool swimsuit)
        {
            const auto set = [&](person::GroupSection section) { return core::as_pointer(library->part_set(person::member_part(member, section))); };
            const auto colour = [&](person::GroupColour c) { return static_cast<u8>(person::member_colour(member, c)); };
            person::PersonLook look { .head = set(person::GroupSection::Head), .body = set(person::GroupSection::Body), .legs = set(person::GroupSection::Legs) };
            look.colours = { colour(person::GroupColour::Skin), colour(person::GroupColour::UpperClothing), colour(person::GroupColour::LowerClothing) };
            if (swimsuit)
            {
                look.swimwear = true;
                if (const person::PartSet* body = set(person::GroupSection::SwimSuitBody))
                    look.body = body;
                if (const person::PartSet* legs = set(person::GroupSection::SwimSuitLegs))
                    look.legs = legs;
                look.colours[1] = colour(person::GroupColour::UpperSwimSuit);
                look.colours[2] = colour(person::GroupColour::LowerSwimSuit);
            }
            return look;
        }

    } // namespace

    std::vector<DesignerGroup> read_designer_groups(const std::optional<config::UserData>* data, const std::optional<fs::path>* game_saves)
    {
        std::vector<DesignerGroup> groups;
        if (*data)
        {
            const fs::path ours = (*data)->folder(config::UserFolder::Guests);
            read_groups(&ours, false, &groups);
        }
        if (const auto name = config::game::game_saves_folder(config::UserFolder::Guests); *game_saves && name)
        {
            const fs::path theirs = **game_saves / *name;
            read_groups(&theirs, true, &groups);
        }
        return groups;
    }

    void update_peep_designer_view(PeepDesignerView* view, std::optional<ui::screens::front::PeepDesigner&> designer, usize opened, const config::game::GameInstall* install, units::Seconds elapsed)
    {
        view->clock += elapsed.value;
        if (!designer)
            return;
        const auto log = logging::logger("ui");

        // 1. A new designer: the groups, ours first, and what each kind can wear.
        if (view->opened != opened)
        {
            view->opened = opened;
            designer->set_groups(read_designer_groups(&view->data, &view->game_saves), read_wardrobe(install));
        }

        // 2. Saving, into our folder only; a group from the game's is saved there under its own file name.
        if (const auto index = designer->take_save(); index && *index < designer->groups().size())
        {
            const DesignerGroup& g = designer->groups()[*index];
            const auto folder = view->data ? view->data->make_folder(config::UserFolder::Guests) : std::expected<fs::path, std::string>(std::unexpected("no folder for our files"));
            if (!folder)
                log.warning("peep designer: cannot save: {}", folder.error());
            else
            {
                person::GuestGroupFile saved = g.file;
                ++saved.version;
                const std::string file_name = g.file_name.empty() ? person::group_file_name(saved.name.value_or("")) : g.file_name;
                const fs::path path = *folder / file_name;
                const std::vector<std::byte> bytes = person::write_group(&saved);
                if (auto written = config::write_text_file(&path, std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size())); !written)
                    log.warning("peep designer: {}: {}", path.string(), written.error());
                else
                    designer->saved(*index, file_name);
            }
        }

        // 3. Deleting, of our files only.
        if (const auto gone = designer->take_delete(); gone && !gone->game_file && !gone->file_name.empty())
        {
            if (const auto ours = our_folder(view))
            {
                std::error_code error;
                fs::remove(*ours / gone->file_name, error);
                if (error)
                    log.warning("peep designer: {}: {}", gone->file_name, error.message());
            }
        }
    }

    void draw_peep_designer_view(render::Device* device, PeepDesignerView* view, std::optional<ui::screens::front::PeepDesigner&> designer, const config::game::GameInstall* install, f32 scale)
    {
        if (!designer)
            return;
        const auto member = designer->edited_member();
        const ui::Rect at = designer->preview_rect();
        const auto width = static_cast<u32>(std::lround(at.width() * scale));
        const auto height = static_cast<u32>(std::lround(at.height() * scale));
        if (!member || width == 0 || height == 0)
            return;

        // 1. What draws: the models, read once; the pipelines and blank picture; the target, at the picture's size.
        if (!view->library)
        {
            const auto folder = install->find(kCharacterFolder);
            if (!folder)
                return;
            const std::string characters = folder->filename().string();
            const std::array<std::string_view, 1> folders { characters };
            view->library.emplace(&install->root(), folders);
        }
        if (!view->solid)
        {
            const render::VertexLayout layout { sizeof(rct3::park::GroundVertex), kVertexAttributes };
            for (auto [pipeline, desc] :
                 { std::pair { &view->solid, render::PipelineDesc { .shader = render::Shader::Lit, .layout = layout, .label = "designer person" } }, std::pair { &view->cutout, render::PipelineDesc { .shader = render::Shader::LitCutout, .layout = layout, .label = "designer person cut-outs" } }, std::pair { &view->see_through, render::PipelineDesc { .shader = render::Shader::Lit, .layout = layout, .blend = render::BlendMode::Alpha, .depth_write = false, .label = "designer person see-through" } } })
                if (auto made = device->create_pipeline(desc))
                    *pipeline = *made;
            constexpr std::array<std::byte, 4> kWhite { std::byte { 255 }, std::byte { 255 }, std::byte { 255 }, std::byte { 255 } };
            if (auto blank = device->create_texture({ 1, 1, render::TextureFormat::Rgba8, kWhite, "designer blank" }))
                view->blank = *blank;
        }
        if (view->target && (view->target_width != width || view->target_height != height))
        {
            device->destroy_texture(view->target);
            view->target = { };
        }
        if (!view->target)
        {
            render::TextureDesc desc;
            desc.width = width;
            desc.height = height;
            desc.target = true;
            desc.label = "designer person";
            if (auto made = device->create_texture(desc))
            {
                view->target = *made;
                view->target_width = width;
                view->target_height = height;
            }
        }
        if (!view->solid || !view->cutout || !view->see_through || !view->target)
            return;

        // 2. The member, idle, and the pictures the sets they wear brought that are not up yet.
        const person::PlacedPerson placed { .look = look_of(&*view->library, &*member, designer->swimsuit()), .motion = person::motion::kIdle, .time = view->clock };
        person::PersonRuns runs;
        const rct3::park::object::ObjectMesh mesh = person::person_mesh(&*view->library, std::span(&placed, 1), &runs);
        if (const auto& pictures = view->library->pictures(); pictures.size() != view->uploaded)
        {
            std::map<std::string, ovl::texture::RgbaImage, std::less<>> fresh;
            for (const auto& [key, image] : pictures)
                if (!view->textures.contains(key))
                    fresh.emplace(key, image);
            if (auto uploaded = ui::upload_textures(device, &fresh))
                view->textures.merge(*uploaded);
            else
                logging::logger("ui").warning("peep designer pictures: {}", uploaded.error());
            view->uploaded = pictures.size();
        }

        // 3. Into the target, seen from a view turning round them as the park's build previews turn, by the noon
        // sun.
        constexpr f32 kHeight = 1.9f; ///< Of the box the view fits, a tall adult's and a little over
        constexpr f32 kHalf = 0.35f;
        const std::array<glm::vec3, 2> box { glm::vec3(-kHalf, 0, -kHalf), glm::vec3(kHalf, kHeight, kHalf) };
        const rct3::park::ParkCamera camera = rct3::park::framed(box, kPreviewTurn * view->clock, kPreviewPitch, kPreviewClosest);
        const glm::mat4 transform = rct3::park::view_projection(&camera, static_cast<f32>(width) / static_cast<f32>(height));
        const rct3::park::Daylight noon = rct3::park::daylight(0.5f);
        const render::SceneLight light { .sun_direction = noon.sun_direction, .sun = noon.sun, .sky = noon.sky, .ground = noon.ground };
        const auto vertices = device->allocate_transient(std::as_bytes(std::span(mesh.vertices)));
        const auto indices = device->allocate_transient(std::as_bytes(std::span(mesh.indices)));
        if (!vertices || !indices || mesh.indices.empty())
            return;
        device->end_pass();
        render::PassDesc into;
        into.target = view->target;
        into.clear_color = kPictureBack;
        device->begin_pass(into);
        for (const rct3::park::object::ObjectBatch& batch : mesh.batches)
        {
            const auto texture = view->textures.find(batch.texture);
            render::DrawCommand draw;
            draw.pipeline = batch.blend == rct3::park::object::PartBlend::Cutout ? view->cutout : batch.blend == rct3::park::object::PartBlend::Blended ? view->see_through : view->solid;
            draw.vertices = *vertices;
            draw.indices = *indices;
            draw.index_type = render::IndexType::U32;
            draw.first = batch.first;
            draw.count = batch.count;
            draw.transform = transform;
            draw.texture = texture != view->textures.end() ? texture->second.handle : view->blank;
            draw.filter = render::Filter::Linear;
            draw.address = render::AddressMode::Clamp;
            draw.light = light;
            device->draw(draw);
        }
        device->end_pass();
        render::PassDesc rest;
        rest.clear = false;
        device->begin_pass(rest);
        designer->show_preview(ui::texture_id(view->target));
    }

    void destroy_peep_designer_view(render::Device* device, PeepDesignerView* view)
    {
        ui::destroy_textures(device, &view->textures);
        for (const render::PipelineHandle p : { view->solid, view->cutout, view->see_through })
            if (p)
                device->destroy_pipeline(p);
        for (const render::TextureHandle t : { view->blank, view->target })
            if (t)
                device->destroy_texture(t);
        *view = { };
    }

} // namespace rct3::scene
