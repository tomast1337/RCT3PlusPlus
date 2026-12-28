// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/led_signs.hpp"

#include "core/types.hpp"
#include "logging/log.hpp"
#include "ovl/overlay.hpp"
#include "ovl/scenery_item.hpp"
#include "park/item_category.hpp"
#include "park/led_signs.hpp"
#include "scene/park/scene.hpp"
#include "strings/ascii.hpp"
#include "strings/unicode.hpp"
#include "ui/font/images.hpp"
#include "ui/font/sets.hpp"
#include "ui/screens/info/attraction.hpp"
#include "ui/screens/management/pages.hpp"
#include "ui/sign_text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <ranges>

namespace rct3::scene
{

    namespace
    {
        /// The plain theme's overlay, whose sign rides of no theme take.
        constexpr std::string_view kPlainTheme = "Style/Vanilla/Style";
        /// Stands in for a board's own picture in its model, so its batch can be told apart.
        constexpr std::string_view kBoardPicture = "LED sign board";
        /// The font the boards are written in, from the largest set.
        constexpr std::string_view kBoardFont = "GUIFontScaledLarge";

        std::string forward_slashes(std::string path)
        {
            std::ranges::replace(path, '\\', '/');
            return path;
        }

        /// The overlay of `ride`'s theme: the one it comes from when that is a theme's, else the plain one.
        /// shortcut: rides with a track come from their own folder and take the plain theme's sign; upgrade if
        /// a park shows themed coasters with themed signs.
        std::string theme_of(const save::model::Ride* ride)
        {
            const std::string path = forward_slashes(ride->base.overlay_path);
            const auto slash = path.rfind('/');
            const bool themed = path.size() > 6 && strings::equals_ignoring_case(path.substr(0, 6), "Style/") && slash != std::string::npos && strings::equals_ignoring_case(path.substr(slash + 1), "Style");
            return themed ? path : std::string(kPlainTheme);
        }

        /// The queue sign of the theme in `overlay`, read once; empty when it has none.
        const std::string& sign_of(LedSigns* q, const ui::InterfaceAssets* assets, const std::string* overlay)
        {
            auto [found, added] = q->sign_of.try_emplace(*overlay);
            if (!added || !assets->install)
                return found->second;
            const auto file = assets->install->find(std::format("{}.common.ovl", *overlay));
            const auto read = file ? ovl::Overlay::load(&*file) : std::unexpected(ovl::Error { });
            if (!read)
                return found->second;
            std::vector<ovl::SceneryItemEntry> items = ovl::read_scenery_items(&*read, &read->common());
            if (auto unique = read->unique())
                std::ranges::move(ovl::read_scenery_items(&*read, &*unique), std::back_inserter(items));
            found->second = rct3::park::queue_sign_item(items);
            return found->second;
        }

        /// Paints the board parts of `model` with kBoardPicture, their texture running once along the board, and
        /// returns the board's width over its height; 0 for a model without a board.
        f32 prepare_board(rct3::park::object::ObjectModel* model)
        {
            f32 aspect = 0;
            for (rct3::park::object::ModelLevel& level : model->levels)
            {
                for (rct3::park::object::ModelPart& part : level.parts)
                {
                    if (!part.board || part.vertices.empty())
                        continue;
                    glm::vec3 low(std::numeric_limits<f32>::max());
                    glm::vec3 high(std::numeric_limits<f32>::lowest());
                    f32 across = 0;
                    for (const rct3::park::object::ModelVertex& v : part.vertices)
                    {
                        low = glm::min(low, v.position);
                        high = glm::max(high, v.position);
                        across = std::max(across, v.uv.x);
                    }
                    if (across > 0)
                    {
                        for (rct3::park::object::ModelVertex& v : part.vertices)
                            v.uv.x /= across;
                    }
                    part.texture = std::string(kBoardPicture);
                    part.slots = 0;
                    const f32 tall = high.y - low.y;
                    if (tall > 0 && aspect == 0)
                        aspect = std::max(high.x - low.x, high.z - low.z) / tall;
                }
            }
            return aspect;
        }

        /// Uploads the pictures of `mesh`'s batches other than its board's that the scene lacks.
        void frame_textures(render::Device* device, park::ParkScene* scene, const rct3::park::object::ObjectMesh* mesh)
        {
            std::vector<rct3::park::object::ObjectBatch> missing;
            for (const rct3::park::object::ObjectBatch& batch : mesh->batches)
            {
                if (batch.picture != kBoardPicture && !scene->object_textures.contains(batch.texture))
                    missing.push_back(batch);
            }
            if (missing.empty())
                return;
            const auto painted = rct3::park::object::paint_batches(missing, &scene->pictures);
            auto uploaded = ui::upload_textures(device, &painted);
            if (uploaded)
            {
                scene->object_textures.merge(*uploaded);
                ++scene->texture_changes;
            }
        }

        void put_up(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets)
        {
            LedSigns& q = scene->led_signs;
            ui::destroy_textures(device, &q.board_textures);
            q.signs.clear();
            std::map<u64, save::model::RideIndex> ride_of_line;
            for (usize r = 0; r < scene->rides.rides.size(); ++r)
            {
                const save::model::Ride& ride = scene->rides.rides[r];
                if (q.hidden.contains(ride.base.id) || ride.base.demolished)
                    continue;
                for (const save::model::Station& station : ride.stations)
                {
                    if (station.queue_line != 0)
                        ride_of_line.emplace(station.queue_line, save::model::RideIndex { r });
                }
            }
            // Writes `sign`'s board into its mesh and gives it a blank picture; false when `model` has no board.
            const auto hang = [&](LedSign& sign, rct3::park::object::ObjectModels& model) {
                const f32 aspect = prepare_board(&model.begin()->second);
                if (aspect <= 0)
                    return false;
                sign.width = std::max<u32>(static_cast<u32>(std::lround(aspect * rct3::park::kSignTextHeight / rct3::park::kSignLamp)), 1) * rct3::park::kSignLamp;
                sign.board = std::format("LED sign {}", q.signs.size());
                sign.mesh = rct3::park::object::object_mesh(std::span(&sign.object, 1), &model, &scene->grid);
                for (rct3::park::object::ObjectBatch& batch : sign.mesh.batches)
                {
                    if (batch.picture == kBoardPicture)
                        batch.texture = sign.board;
                }
                ovl::texture::RgbaImage blank;
                blank.width = sign.width;
                blank.height = rct3::park::kSignTextHeight;
                blank.pixels.assign(static_cast<usize>(blank.width) * blank.height * 4, rct3::park::kSignDark);
                const std::map<std::string, ovl::texture::RgbaImage, std::less<>> board { { sign.board, std::move(blank) } };
                auto made = ui::upload_textures(device, &board);
                if (!made)
                    return false;
                q.board_textures.merge(*made);
                return true;
            };
            // Only reads the models and objects, as the build beside the frame does, so it need not wait for it.
            std::map<u64, usize> placed;
            for (usize s = 0; s < scene->signs.size(); ++s)
                placed.emplace(scene->signs[s].object_ref, s);
            for (const save::model::PlacedObject& o : scene->objects)
            {
                const auto found = scene->models.find(rct3::park::object::model_ref(&o));
                const auto written = placed.find(o.id);
                if (found == scene->models.end() || (written == placed.end() && found->second.category != std::to_underlying(rct3::park::ItemCategory::ParkEntrance)))
                    continue;
                LedSign sign;
                if (written != placed.end())
                    sign.placed = written->second;
                sign.object = o;
                rct3::park::object::ObjectModels model { *found };
                if (!hang(sign, model))
                    continue;
                // The entrance or sign itself is drawn with the objects.
                std::erase_if(sign.mesh.batches, [&](const rct3::park::object::ObjectBatch& batch) { return batch.texture != sign.board; });
                q.signs.push_back(std::move(sign));
            }
            for (const rct3::park::QueueSignSpot& spot : rct3::park::queue_sign_spots(scene->footpaths.paths, &scene->grid))
            {
                const auto ride = ride_of_line.find(spot.line);
                if (ride == ride_of_line.end())
                    continue;
                std::string theme = theme_of(&scene->rides.rides[ride->second.value]);
                if (sign_of(&q, assets, &theme).empty())
                    theme = std::string(kPlainTheme);
                const std::string& symbol = sign_of(&q, assets, &theme);
                if (symbol.empty())
                    continue;
                LedSign sign;
                sign.ride = ride->second;
                save::model::PlacedObject& o = sign.object;
                o.id = std::numeric_limits<u64>::max() - q.signs.size();
                o.owner_ref = o.id;
                o.symbol = symbol;
                o.overlay = theme;
                o.col = spot.col;
                o.row = spot.row;
                o.base_height = static_cast<i32>(std::lround(spot.height));
                o.rotation = spot.turn.value;
                if (!load_object_model(scene, &q.models, assets, &o))
                    continue;
                // A copy: the same item placed as scenery keeps its own board.
                rct3::park::object::ObjectModels model { { rct3::park::object::model_key(&o), scene->models.at(rct3::park::object::model_key(&o)) } };
                if (!hang(sign, model))
                    continue;
                frame_textures(device, scene, &sign.mesh);
                q.signs.push_back(std::move(sign));
            }
        }

        const ui::font::Font* board_font(LedSigns* q, const ui::InterfaceAssets* assets)
        {
            if (!std::exchange(q->font_tried, true) && assets->install)
            {
                const std::string relative = ui::font::font_overlay(assets->fonts.language, ui::font::kFontSetWidths.back());
                const auto path = assets->install->find(relative);
                auto loaded = path ? ui::font::load_font_images(&*path) : std::unexpected(std::format("{} not found", relative));
                if (!loaded)
                    logging::logger("park").warning("LED signs: {}", loaded.error());
                for (ui::font::FontImages& f : loaded ? *loaded : std::vector<ui::font::FontImages> { })
                {
                    if (f.name != kBoardFont)
                        continue;
                    std::vector<ui::font::Font::Page> pages;
                    for (usize i = 0; i < f.pages.size(); ++i)
                        pages.push_back({ static_cast<ui::TextureId>(i), static_cast<f32>(f.pages[i].width), static_cast<f32>(f.pages[i].height) });
                    q->font = ui::font::Font::from(&f.font, pages, f.face);
                    q->font_pages = std::move(f.pages);
                }
            }
            return q->font ? &*q->font : nullptr;
        }
    } // namespace

    void update_led_signs(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets)
    {
        LedSigns& q = scene->led_signs;
        const std::array counts { scene->footpaths.paths.size(), scene->rides.rides.size(), scene->objects.size() };
        if (q.stale || q.counted != counts)
        {
            // Objects only added, as a piece or a ride laid, put up no board unless one is an entrance or a sign.
            const bool added = !q.stale && q.counted[0] == counts[0] && q.counted[1] == counts[1] && counts[2] > q.counted[2];
            const auto boarded = [&](const save::model::PlacedObject& o) {
                const auto found = scene->models.find(rct3::park::object::model_ref(&o));
                return std::ranges::contains(scene->signs, o.id, &save::model::SignState::object_ref) || (found != scene->models.end() && found->second.category == std::to_underlying(rct3::park::ItemCategory::ParkEntrance));
            };
            if (!added || std::ranges::any_of(std::span(scene->objects).subspan(q.counted[2]), boarded))
                put_up(device, scene, assets);
            q.stale = false;
            q.counted = counts;
        }
        const ui::font::Font* font = board_font(&q, assets);
        if (font == nullptr)
            return;
        for (LedSign& sign : q.signs)
        {
            if ((sign.ride && sign.ride->value >= scene->rides.rides.size()) || (sign.placed && *sign.placed >= scene->signs.size()))
                continue;
            const save::model::Park& park = scene->park_model.park;
            // An entrance shows the park's name, or that the park is closed. A placed sign shows what the player
            // wrote, or that there is no entry; other kinds show nothing. A ride's sign, open, shows the ride's name;
            // else what it is doing.
            // 1. What the words are made from, compared with what they were made from last.
            bool no_entry = false;
            i64 state = 0;
            std::string_view text;
            std::string_view more;
            if (sign.placed)
            {
                const save::model::SignState& placed = scene->signs[*sign.placed];
                // A sign that cannot forbid entry shows its words whatever its kind says.
                const auto model = scene->models.find(rct3::park::object::model_ref(&sign.object));
                no_entry = placed.kind == 1 && model != scene->models.end() && model->second.no_entry;
                state = (static_cast<i64>(no_entry) << 32) | static_cast<u32>(placed.kind);
                text = placed.text;
            }
            else if (!sign.ride)
            {
                state = park.flags.has(save::model::ParkFlag::Open) ? 1 : 0;
                text = park.name;
                more = park.scenario_name;
            }
            else
            {
                const save::model::AttractionCommon& ride = scene->rides.rides[sign.ride->value].base;
                state = (static_cast<i64>(ride.state) << 32) | static_cast<i64>(ride.repair_status);
                text = ride.name;
                more = ride.symbol;
            }
            LedSign::Source& from = sign.made_from;
            if (from.strings == &*assets->strings && from.state == state && from.text == text && from.more == more)
                continue;
            from = { .strings = &*assets->strings, .state = state, .text = std::string(text), .more = std::string(more) };
            // 2. The words.
            std::u16string words;
            if (sign.placed)
            {
                const save::model::SignState& placed = scene->signs[*sign.placed];
                words = no_entry ? std::u16string(assets->strings->get("Sign_NoEntry")) : placed.kind == 0 || placed.kind == 1 ? strings::to_utf16(placed.text) : std::u16string { };
            }
            else if (!sign.ride)
                words = park.flags.has(save::model::ParkFlag::Open) ? ui::screens::management::park_name(&park, &*assets->strings) : std::u16string(assets->strings->get("AttractionStatusClosed"));
            else
            {
                const save::model::AttractionCommon& ride = scene->rides.rides[sign.ride->value].base;
                words = ride.state == save::model::AttractionState::Open && ride.repair_status == save::model::RepairStatus::Fine ? ui::screens::info::attraction_name(&ride, &*assets->strings) : ui::screens::info::attraction_status(&ride, &*assets->strings, ui::screens::info::Breakdowns::Shown);
            }
            if (words == sign.shown)
                continue;
            sign.shown = std::move(words);
            sign.loop = ui::sign_text_loop(font, q.font_pages, sign.shown, rct3::park::kSignTextHeight);
            sign.shift = UINT32_MAX;
        }
    }

    void roll_led_signs(render::Device* device, park::ParkScene* scene)
    {
        bool in_pass = true;
        for (LedSign& sign : scene->led_signs.signs)
        {
            const u32 shift = rct3::park::sign_shift(scene->park_clock, sign.loop.width);
            const auto texture = scene->led_signs.board_textures.find(sign.board);
            if (shift == sign.shift || sign.loop.width == 0 || texture == scene->led_signs.board_textures.end())
                continue;
            sign.shift = shift;
            if (std::exchange(in_pass, false))
                device->end_pass();
            ovl::texture::RgbaImage& window = scene->led_signs.window;
            window = rct3::park::sign_window(&sign.loop, shift, sign.width, sign.colour, std::move(window));
            device->update_texture(texture->second.handle, std::as_bytes(std::span(window.pixels)));
        }
        if (!in_pass)
        {
            render::PassDesc back;
            back.clear = false;
            device->begin_pass(back);
        }
    }

    void draw_led_signs(render::Device* device, const park::ParkScene* scene, glm::mat4 transform, const render::SceneLight* light)
    {
        // Boards give their own light.
        render::SceneLight unlit = *light;
        unlit.sun = glm::vec3(0.0f);
        unlit.sky = glm::vec3(1.0f);
        unlit.ground = glm::vec3(1.0f);
        for (const LedSign& sign : scene->led_signs.signs)
        {
            const rct3::park::object::ObjectMesh& mesh = sign.mesh;
            if (mesh.indices.empty())
                continue;
            const auto vertices = device->allocate_transient(std::as_bytes(std::span(mesh.vertices)));
            const auto indices = device->allocate_transient(std::as_bytes(std::span(mesh.indices)));
            if (!vertices || !indices)
                return;
            for (const rct3::park::object::ObjectBatch& batch : mesh.batches)
            {
                if (batch.blend == rct3::park::object::PartBlend::DepthOnly)
                    continue;
                const bool board = batch.texture == sign.board;
                const ui::UiTextures& textures = board ? scene->led_signs.board_textures : scene->object_textures;
                const auto texture = textures.find(batch.texture);
                render::PipelineHandle pipeline = batch.blend == rct3::park::object::PartBlend::Opaque ? scene->object_pipeline : batch.blend == rct3::park::object::PartBlend::Cutout ? scene->cutout_pipeline : scene->see_through_pipeline;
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
                draw.texture = texture != textures.end() ? texture->second.handle : scene->blank;
                draw.filter = render::Filter::Linear;
                draw.address = board ? render::AddressMode::Clamp : render::AddressMode::Repeat;
                draw.light = board ? unlit : *light;
                device->draw(draw);
            }
        }
    }

    void destroy_led_signs(render::Device* device, LedSigns* signs)
    {
        ui::destroy_textures(device, &signs->board_textures);
        signs->signs.clear();
    }

} // namespace rct3::scene
