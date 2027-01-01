// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/park/setup.hpp"

#include "audio/ride_sounds.hpp"
#include "config/text_file.hpp"
#include "core/maybe.hpp"
#include "core/types.hpp"
#include "logging/log.hpp"
#include "ovl/animal/items.hpp"
#include "ovl/carried_item.hpp"
#include "ovl/costume.hpp"
#include "ovl/overlay.hpp"
#include "ovl/texture/pixels.hpp"
#include "ovl/texture/texture.hpp"
#include "park/asset_index.hpp"
#include "park/boundary_fence.hpp"
#include "park/build_catalogue.hpp"
#include "park/carried_goods.hpp"
#include "park/chain_lifts.hpp"
#include "park/enclosures.hpp"
#include "park/flexi_colours.hpp"
#include "park/ground/paths.hpp"
#include "park/ground/queues.hpp"
#include "park/ground/textures.hpp"
#include "park/ground/variation.hpp"
#include "park/item_category.hpp"
#include "park/object/models.hpp"
#include "park/off_map_trees.hpp"
#include "park/overhead.hpp"
#include "park/path/decks.hpp"
#include "park/path/tunnels.hpp"
#include "park/person/motions.hpp"
#include "park/queue_fences.hpp"
#include "park/relief_maps.hpp"
#include "park/ride/cars.hpp"
#include "park/ride/fences.hpp"
#include "park/ride/walks.hpp"
#include "park/sky/models.hpp"
#include "park/support/columns.hpp"
#include "park/surrounding_land.hpp"
#include "park/track/ground.hpp"
#include "park/water/flow.hpp"
#include "park/water/jet.hpp"
#include "parkfile/park_file.hpp"
#include "parkfile/saved_park.hpp"
#include "profiling/profiler.hpp"
#include "save/left_out.hpp"
#include "save/model/park.hpp"
#include "save/model/people.hpp"
#include "save/model/raw_parts.hpp"
#include "save/model/rides.hpp"
#include "save/model/tutorial.hpp"
#include "save/model/world.hpp"
#include "save/save_file.hpp"
#include "save/value.hpp"
#include "scene/enclosure_tools.hpp"
#include "scene/park/attraction_state.hpp"
#include "scene/park/footpaths.hpp"
#include "scene/park/glow.hpp"
#include "scene/park/ground.hpp"
#include "scene/park/map_view.hpp"
#include "scene/park/occlusion.hpp"
#include "scene/park/patrol.hpp"
#include "scene/park/refresh.hpp"
#include "scene/park/scene.hpp"
#include "scene/park/supports.hpp"
#include "scene/park/view.hpp"
#include "scene/park/water.hpp"
#include "scene/pool_tools.hpp"
#include "scene/track/trains.hpp"
#include "simulation/actions/ids.hpp"
#include "simulation/animal_care.hpp"
#include "simulation/components.hpp"
#include "simulation/fence_wear.hpp"
#include "simulation/import_park.hpp"
#include "simulation/import_people.hpp"
#include "simulation/import_zoo.hpp"
#include "simulation/item_setup.hpp"
#include "simulation/park/campaigns.hpp"
#include "simulation/ride_events.hpp"
#include "simulation/ride_walks.hpp"
#include "simulation/rides.hpp"
#include "simulation/slide_tuning.hpp"
#include "simulation/swimming.hpp"
#include "simulation/systems.hpp"
#include "simulation/train_fit.hpp"
#include "strings/ascii.hpp"
#include "ui/animal_names.hpp"
#include "ui/game_style.hpp"
#include "ui/screens/management/pages.hpp"
#include "ui/screens/park_view/messages.hpp"
#include "ui/screens/park_view/tool_menus.hpp"
#include "ui/screens/park_view/tool_row.hpp"
#include "ui/screens/tutorial/guide.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <ranges>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace rct3::scene::park
{

    namespace
    {

        namespace skins = ui::game_skins;

        constexpr std::array<render::VertexAttribute, 5> kGroundAttributes = { {
            { 0, render::VertexFormat::Float3, offsetof(rct3::park::GroundVertex, position) },
            { 1, render::VertexFormat::Float4, offsetof(rct3::park::GroundVertex, colour) },
            { 2, render::VertexFormat::Float2, offsetof(rct3::park::GroundVertex, uv) },
            { 3, render::VertexFormat::Float3, offsetof(rct3::park::GroundVertex, normal) },
            { 6, render::VertexFormat::Float2, offsetof(rct3::park::GroundVertex, sway) },
        } };

        constexpr std::array<render::VertexAttribute, 7> kCrossingAttributes = { {
            { 0, render::VertexFormat::Float3, offsetof(CrossingVertex, ground) + offsetof(rct3::park::GroundVertex, position) },
            { 1, render::VertexFormat::Float4, offsetof(CrossingVertex, ground) + offsetof(rct3::park::GroundVertex, colour) },
            { 2, render::VertexFormat::Float2, offsetof(CrossingVertex, ground) + offsetof(rct3::park::GroundVertex, uv) },
            { 3, render::VertexFormat::Float3, offsetof(CrossingVertex, ground) + offsetof(rct3::park::GroundVertex, normal) },
            { 4, render::VertexFormat::Float4, offsetof(CrossingVertex, band) },
            { 5, render::VertexFormat::Float2, offsetof(CrossingVertex, side) },
            { 6, render::VertexFormat::Float2, offsetof(CrossingVertex, ground) + offsetof(rct3::park::GroundVertex, sway) },
        } };

        /// The top folders of the install that the park's objects come from, as they are spelled on disk.
        std::vector<std::string> object_folders(const config::game::GameInstall* install, std::span<const save::model::PlacedObject> objects)
        {
            std::vector<std::string> folders;
            for (const save::model::PlacedObject& o : objects)
            {
                const std::string_view overlay = o.overlay;
                const std::string_view top = overlay.substr(0, overlay.find_first_of("/\\"));
                if (top.empty() || top.size() == overlay.size())
                    continue;
                const auto found = install->find(top);
                if (!found)
                    continue;
                std::string name = found->filename().string();
                if (!std::ranges::contains(folders, name))
                    folders.push_back(std::move(name));
            }
            return folders;
        }

        /// The models of the park's objects, by model key, and the pictures they use.
        /// Adds the models of `objects` that `models` does not have yet, and their pictures.
        /// With `cars`, the objects are ride cars and these are their designs, by object.
        void load_models(const config::game::GameInstall* install, std::span<const save::model::PlacedObject> objects, bool modelled_plants, rct3::park::object::ObjectModels* models, rct3::park::object::ModelPictures* pictures, std::span<const rct3::park::ride::CarDesign> cars = { })
        {
            const profiling::Scope zone("Models");
            const std::vector<std::string> folders = object_folders(install, objects);
            const auto views = folders | std::ranges::to<std::vector<std::string_view>>();
            rct3::park::AssetIndex index = rct3::park::AssetIndex::scan(&install->root(), views);
            add_referenced(&index, install);
            rct3::park::object::ModelLoader loader(&index);
            std::map<std::string, bool, std::less<>> tried;
            for (usize i = 0; i < objects.size(); ++i)
            {
                const save::model::PlacedObject& o = objects[i];
                std::string key = rct3::park::object::model_key(&o);
                if (models->contains(key) || !tried.emplace(key, true).second)
                    continue;
                if (auto model = i < cars.size() ? loader.load_car(cars[i].train, o.overlay, cars[i].slot) : loader.load(o.symbol, o.overlay, modelled_plants))
                    models->emplace(std::move(key), std::move(*model));
            }
            for (const auto& [key, picture] : loader.pictures())
                pictures->try_emplace(key, picture);
        }

        std::expected<std::vector<std::byte>, std::string> read_file(const std::filesystem::path* path)
        {
            std::ifstream in(*path, std::ios::binary);
            if (!in)
                return std::unexpected(std::format("cannot open {}", path->string()));
            const std::vector<char> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            const auto bytes = std::as_bytes(std::span(raw));
            return std::vector<std::byte>(bytes.begin(), bytes.end());
        }

        /// The ground's grass and dirt get half the relief of walls and rock.
        constexpr f32 kGroundRelief = 0.35f;
        /// How strongly the ground shows while building under it.
        constexpr f32 kFadedGround = 0.35f;

        constexpr u8 kPickColour = 255;
        constexpr std::string_view kCharacterFolder = "Characters";
        /// Where the staff's uniform pictures are.
        /// shortcut: always the one set the game ships, though a save names its set; upgrade when a save
        /// names another.
        constexpr std::string_view kUniformFolder = "StaffUniforms";
        constexpr std::string_view kCarriedFolder = "CarriedItems";
        constexpr std::string_view kCarriedOverlay = "CarriedItems/MainCarriedItems";
        constexpr std::string_view kLitterFolder = "Objects/Litter";
        constexpr std::string_view kToolFolder = "People/Handyman";
        constexpr std::string_view kRingFolder = "Cars/TrackedRideCars/RingSlide";
        constexpr std::string_view kToyFolder = "WildAnimals/Items";
        constexpr std::string_view kRacerFolder = "ACAM";
        /// The umbrella shapes, in the order of ParkScene::umbrellas.
        constexpr std::array<std::string_view, 2> kUmbrellaShapes { "UmbrellaOpen", "KidsUmbrellaOpen" };

        /// Reads the umbrellas guests carry, the food and drink as stalls hand it over and as its empty is left,
        /// the litter and sick on the paths, the handymen's tools and the lazy river's swim ring, and uploads their
        /// pictures with the people's.
        void load_carried_models(render::Device* device, ParkScene* scene, const config::game::GameInstall* install)
        {
            const auto found = install->find(kCarriedFolder);
            const std::string folder = found.value_or(std::filesystem::path(kCarriedFolder)).filename().string();
            const std::string litter = install->find(kLitterFolder).value_or(install->root() / kLitterFolder).lexically_relative(install->root()).generic_string();
            const std::string tools = install->find(kToolFolder).value_or(install->root() / kToolFolder).lexically_relative(install->root()).generic_string();
            const std::string ring = install->find(kRingFolder).value_or(install->root() / kRingFolder).lexically_relative(install->root()).generic_string();
            const std::string toys = install->find(kToyFolder).value_or(install->root() / kToyFolder).lexically_relative(install->root()).generic_string();
            const std::string racer = install->find(kRacerFolder).value_or(install->root() / kRacerFolder).lexically_relative(install->root()).generic_string();
            const std::array<std::string_view, 6> folders { folder, litter, tools, ring, toys, racer };
            const rct3::park::AssetIndex index = rct3::park::AssetIndex::scan(&install->root(), folders);
            rct3::park::object::ModelLoader loader(&index);
            std::vector<rct3::park::object::ObjectBatch> batches;
            const auto add_pictures = [&](const std::optional<rct3::park::object::ObjectModel>& model) {
                if (model)
                    for (const rct3::park::object::ModelPart& part : model->levels.front().parts)
                        batches.push_back({ rct3::park::painted_name(part.texture, part.slots, { }), part.texture, { }, part.blend, 0, 0 });
            };
            for (usize i = 0; i < kUmbrellaShapes.size(); ++i)
            {
                scene->umbrellas[i] = loader.load_shape(kUmbrellaShapes[i], kCarriedOverlay);
                add_pictures(scene->umbrellas[i]);
            }
            for (const std::string_view tool : { "Brush", "Spunge", "WaterCan" })
                if (auto model = loader.load_shape(tool, std::format("{}/Tools", tools)))
                {
                    add_pictures(model);
                    scene->staff_tools.emplace(tool, std::move(*model));
                }
            // Litter, sick, then the animals' dung from smallest to largest.
            constexpr std::array<std::string_view, 5> kLitterShapes { "Litter", "Puke", "PooSmallWhippy", "PooMedium", "PooLarge" };
            for (usize i = 0; i < kLitterShapes.size(); ++i)
            {
                scene->litter_looks[i] = loader.load_shape(kLitterShapes[i], std::format("{}/Litter", litter));
                add_pictures(scene->litter_looks[i]);
            }
            // The animals' toys, all in one overlay.
            const std::filesystem::path toys_file = install->root() / std::format("{}/Items.common.ovl", toys);
            if (const auto overlay = ovl::Overlay::load(&toys_file))
                for (const auto part : { core::maybe(&overlay->common()), overlay->unique() })
                    for (const ovl::animal::AnimalToyItem& e : part ? ovl::animal::read_animal_toys(&*overlay, &*part) : std::vector<ovl::animal::AnimalToyItem> { })
                        if (auto model = e.toy ? loader.load_shape(e.toy->shape, std::format("{}/Items", toys)) : std::nullopt)
                        {
                            add_pictures(model);
                            scene->toy_looks.emplace(e.name, std::move(*model));
                        }
            // Chosen by eye, not shown to be what the game draws: lazy river riders float in the ring slide's ring.
            scene->swim_ring = loader.load_car("ringslide", std::format("{}/RingSlide", ring), 0);
            if (!scene->swim_ring)
                scene->swim_ring = loader.load("ringslide", std::format("{}/RingSlide", ring));
            // The car is a raft of four rings round its middle, one each way, raised to its track, with a frame
            // between them and a seat in each: keep the ring one way, moved to the middle, without frame or seat.
            if (scene->swim_ring && !scene->swim_ring->levels.empty())
            {
                std::vector<rct3::park::object::ModelPart>& parts = scene->swim_ring->levels.front().parts;
                const auto corners = [](const rct3::park::object::ModelPart& part, usize t) { return std::array { part.vertices[part.indices[t]].position, part.vertices[part.indices[t + 1]].position, part.vertices[part.indices[t + 2]].position }; };
                const auto ring_way = [&](const rct3::park::object::ModelPart& part, usize t) {
                    if (std::max({ part.indices[t], part.indices[t + 1], part.indices[t + 2] }) >= part.vertices.size())
                        return false;
                    const auto c = corners(part, t);
                    const glm::vec3 centre = (c[0] + c[1] + c[2]) / 3.0f;
                    return centre.x > std::abs(centre.z);
                };
                glm::vec3 middle { 0.0f };
                f32 count = 0;
                for (const rct3::park::object::ModelPart& part : parts)
                    for (usize t = 0; t + 2 < part.indices.size(); t += 3)
                        if (ring_way(part, t))
                        {
                            const auto c = corners(part, t);
                            middle += (c[0] + c[1] + c[2]) / 3.0f;
                            ++count;
                        }
                middle = count > 0 ? middle / count : glm::vec3(0.0f);
                const auto across = [&](const glm::vec3& p) { return glm::length(glm::vec2(p.x - middle.x, p.z - middle.z)); };
                f32 reach = 0;
                for (const rct3::park::object::ModelPart& part : parts)
                    for (usize t = 0; t + 2 < part.indices.size(); t += 3)
                        if (ring_way(part, t))
                            for (const glm::vec3& p : corners(part, t))
                                reach += across(p) / (3.0f * count);
                // Chosen by eye: the farthest a kept corner and the nearest a kept middle is, over the average, leaving out the frame
                // and the seat across the hole, which the rider in it would be under.
                constexpr f32 kRingReach = 1.5f, kHoleReach = 0.6f;
                for (rct3::park::object::ModelPart& part : parts)
                {
                    std::vector<u32> kept;
                    for (usize t = 0; t + 2 < part.indices.size(); t += 3)
                        if (ring_way(part, t) && std::ranges::all_of(corners(part, t), [&](const glm::vec3& p) { return across(p) <= kRingReach * reach; }) && across((corners(part, t)[0] + corners(part, t)[1] + corners(part, t)[2]) / 3.0f) >= kHoleReach * reach)
                            kept.insert(kept.end(), { part.indices[t], part.indices[t + 1], part.indices[t + 2] });
                    for (rct3::park::object::ModelVertex& v : part.vertices)
                        v.position -= middle;
                    part.indices = std::move(kept);
                }
            }
            // The racer a name cheat drops in: its hull, which names the points its wheels sit on, and one wheel for
            // all four. Its shape comes from them: the hull's size, the wheels' places, and their size as each sits
            // turned on its point.
            constexpr std::array<std::string_view, 4> kWheelPoints { "wheelfl", "wheelfr", "wheelbl", "wheelbr" };
            auto hull = loader.load_shape("BuggyHull", std::format("{}/Buggy", racer));
            auto wheel = loader.load_shape("BuggyWheel", std::format("{}/Buggy", racer));
            const auto point_of = [&](std::string_view name) { return std::ranges::find(hull->marks, name, [](const auto& mark) { return std::string_view(mark.first); }); };
            if (hull && wheel && std::ranges::all_of(kWheelPoints, [&](std::string_view name) { return point_of(name) != hull->marks.end(); }))
            {
                const auto bounds = [](const rct3::park::object::ObjectModel& model) {
                    std::array<glm::vec3, 2> b { glm::vec3(std::numeric_limits<f32>::max()), glm::vec3(-std::numeric_limits<f32>::max()) };
                    for (const rct3::park::object::ModelPart& part : model.levels.front().parts)
                        for (const rct3::park::object::ModelVertex& v : part.vertices)
                            b = { glm::min(b[0], v.position), glm::max(b[1], v.position) };
                    return b;
                };
                RacerLooks looks;
                const auto [low, high] = bounds(*hull);
                looks.shape.low = low;
                looks.shape.high = high;
                for (usize w = 0; w < kWheelPoints.size(); ++w)
                {
                    const glm::mat4 place = point_of(kWheelPoints[w])->second;
                    looks.shape.wheels[w] = glm::vec3(place[3]);
                    looks.wheel_turns[w] = glm::mat4(glm::mat3(place));
                }
                const auto [wheel_low, wheel_high] = bounds(*wheel);
                glm::vec3 reach { 0.0f };
                for (usize k = 0; k < 8; ++k)
                    reach = glm::max(reach, glm::abs(glm::mat3(looks.wheel_turns[0]) * glm::vec3((k & 1) != 0 ? wheel_high.x : wheel_low.x, (k & 2) != 0 ? wheel_high.y : wheel_low.y, (k & 4) != 0 ? wheel_high.z : wheel_low.z)));
                looks.shape.wheel_half_width = { reach.x };
                looks.shape.wheel_radius = { std::max(reach.y, reach.z) };
                add_pictures(hull);
                add_pictures(wheel);
                looks.hull = std::move(*hull);
                looks.wheel = std::move(*wheel);
                logging::logger("park").info("racer: {:.2f} by {:.2f} by {:.2f}, wheels {:.2f} wide and {:.2f} high", high.x - low.x, high.y - low.y, high.z - low.z, 2 * reach.x, 2 * looks.shape.wheel_radius.value);
                scene->racer_looks = std::move(looks);
            }
            // Painted in the car's own colours, under the plain name the people's mesh asks for.
            if (scene->swim_ring)
                for (const rct3::park::object::ModelPart& part : scene->swim_ring->levels.front().parts)
                    batches.push_back({ rct3::park::painted_name(part.texture, part.slots, { }), part.texture, rct3::park::flexi_colours(scene->swim_ring->default_colours), part.blend, 0, 0 });
            // Each item's shape, and what it leaves, by name, with the overlay they are in.
            struct Item
            {
                std::string shape, remains, overlay;
            };
            std::map<std::string, Item, std::less<>> items;
            // The balloons, which name no shape of their own, by name: the picture they wear (empty for the plain one) and the
            // overlay they are in.
            std::map<std::string, std::pair<std::string, std::string>, std::less<>> balloons;
            constexpr std::string_view kCommonEnding = ".common.ovl";
            for (const std::filesystem::path& path : found ? rct3::park::carried_overlays(&*found) : std::vector<std::filesystem::path> { })
            {
                const auto overlay = ovl::Overlay::load(&path);
                if (!overlay)
                    continue;
                rct3::park::add_carried_kinds(&*overlay, &scene->carried);
                const std::string file = path.filename().string();
                const std::string name = std::format("{}/{}", folder, std::string_view(file).substr(0, file.size() - kCommonEnding.size()));
                for (const auto part : { core::maybe(&overlay->common()), overlay->unique() })
                    for (const ovl::CarriedItemEntry& e : part ? ovl::read_carried_items(&*overlay, &*part) : std::vector<ovl::CarriedItemEntry> { })
                        if (e.item && !e.item->shapes[0].empty())
                            items.emplace(std::string(e.name), Item { std::string(e.item->shapes[0]), std::string(e.item->remains), name });
                        else if (e.item && (e.item->flags & ovl::kCarriedBalloon) != 0)
                            balloons.emplace(std::string(e.name), std::pair { std::string(e.item->texture), name });
            }
            const auto shape_of = [&](std::string_view item) -> std::optional<rct3::park::object::ObjectModel> {
                const auto it = items.find(item);
                if (it == items.end())
                    return std::nullopt;
                auto model = loader.load_shape(it->second.shape, it->second.overlay);
                add_pictures(model);
                return model;
            };
            for (const auto& [item, look] : items)
                scene->carried_looks.emplace(std::format("{}:cid", item), CarriedLook { shape_of(item), look.remains.empty() ? std::nullopt : shape_of(look.remains) });
            // Balloons share one shape, the one balloon in the main items, whose ball takes a single colour: each is drawn
            // as its item's picture on a flat card in place of the ball, a square as tall as the ball and centred on it,
            // which the scene turns to face the eye, on the shape's string. The plain balloon names no picture and wears
            // the recolourable one named for it, painted in the colour its stall gives it: one model for each colour, its
            // picture painted under a name of its own.
            constexpr std::string_view kBalloonShape = "VanillaBalloon";
            constexpr std::string_view kPlainBalloon = "Balloon";
            const std::string balloon_overlay = std::format("{}/MainCarriedItems", folder);
            for (const auto& [item, worn] : balloons)
            {
                auto model = loader.load_shape(kBalloonShape, balloon_overlay);
                if (!model || !loader.retexture_first_part(&*model, worn.first.empty() ? kPlainBalloon : worn.first, worn.second))
                    continue;
                {
                    rct3::park::object::ModelPart& ball = model->levels.front().parts.front();
                    glm::vec3 low(std::numeric_limits<f32>::max());
                    glm::vec3 high(-std::numeric_limits<f32>::max());
                    for (const rct3::park::object::ModelVertex& v : ball.vertices)
                    {
                        low = glm::min(low, v.position);
                        high = glm::max(high, v.position);
                    }
                    const glm::vec3 mid = (low + high) * 0.5f;
                    const f32 half = (high.y - low.y) * 0.5f;
                    // Lit as a top face is, whichever way it turns: the picture has its own shading. Its first row is
                    // the bottom, where the knot is.
                    ball.vertices = {
                        { .position = mid + glm::vec3(-half, -half, 0.0f), .uv = { 0.0f, 0.0f } },
                        { .position = mid + glm::vec3(half, -half, 0.0f), .uv = { 1.0f, 0.0f } },
                        { .position = mid + glm::vec3(half, half, 0.0f), .uv = { 1.0f, 1.0f } },
                        { .position = mid + glm::vec3(-half, half, 0.0f), .uv = { 0.0f, 1.0f } },
                    };
                    ball.indices = { 0, 1, 2, 0, 2, 3 };
                    ball.blend = rct3::park::object::PartBlend::Cutout;
                    ball.one_sided = false;
                }
                add_pictures(model);
                auto& looks = scene->balloon_looks[std::format("{}:cid", item)];
                const rct3::park::object::ModelPart& body = model->levels.front().parts.front();
                if ((body.slots & rct3::park::kSlotBits) == 0)
                {
                    looks[0] = std::move(model);
                    continue;
                }
                for (usize c = 0; c < looks.size(); ++c)
                {
                    const rct3::park::FlexiColours colours { rct3::park::flexi_colour(c), rct3::park::flexi_colour(c), rct3::park::flexi_colour(c) };
                    std::string painted = rct3::park::painted_name(body.texture, body.slots, colours);
                    batches.push_back({ painted, body.texture, colours, body.blend, 0, 0 });
                    looks[c] = model;
                    looks[c]->levels.front().parts.front().texture = std::move(painted);
                    looks[c]->levels.front().parts.front().slots = 0;
                }
            }
            auto pictures = rct3::park::object::paint_batches(batches, &loader.pictures());
            fit_texture_detail(scene, &pictures);
            if (auto uploaded = ui::upload_textures(device, &pictures))
                scene->people_textures.merge(*uploaded);
            else
                logging::logger("park").warning("carried item pictures: {}", uploaded.error());
        }

        /// Reads the models of the park's guests and staff and uploads their pictures.
        void load_people_models(render::Device* device, ParkScene* scene, const config::game::GameInstall* install, random::Seed seed)
        {
            const profiling::Scope zone("PeopleModels");
            const auto folder = install->find(kCharacterFolder);
            if (!folder)
                return;
            const std::string characters = folder->filename().string();
            const std::string uniforms = install->find(kUniformFolder).value_or(std::filesystem::path(kUniformFolder)).filename().string();
            const std::array<std::string_view, 2> folders { characters, uniforms };
            rct3::park::person::PersonLibrary library(&install->root(), folders);
            std::map<save::model::PeopleObjectId, std::string_view> groups;
            for (const save::model::PartGroup& g : scene->people.part_groups)
                groups.emplace(g.id, g.symbol);
            const auto set = [&](const save::model::PeopleRef& ref) -> const rct3::park::person::PartSet* {
                const auto it = groups.find(ref.id);
                return it != groups.end() ? core::as_pointer(library.part_set(it->second)) : nullptr;
            };
            // Colours left for the game to pick are picked here, the same each time for the same park and seed.
            scene->looks = random::stream(seed, random::RandomStream::Effects);
            random::RandomState& colours = scene->looks;
            const auto add = [&](const save::model::Person& person, bool staff, usize saved) {
                const save::model::Appearance& a = person.appearance;
                if (!a.visible)
                    return;
                ShownPerson shown;
                rct3::park::person::PersonLook& look = shown.pose.look;
                look.head = set(a.head);
                look.body = set(a.body);
                look.legs = set(a.legs);
                shown.swim_body = a.swim_body.is_none() ? nullptr : set(a.swim_body);
                shown.swim_legs = a.swim_legs.is_none() ? nullptr : set(a.swim_legs);
                shown.swimwear = a.wearing_swimsuit;
                if (look.head == nullptr && look.body == nullptr && look.legs == nullptr)
                    return;
                for (usize i = 0; i < look.colours.size(); ++i)
                {
                    const u8 saved = a.palettes[i];
                    look.colours[i] = saved == kPickColour ? static_cast<u8>(random::below(&colours, kColourCells)) : static_cast<u8>(saved % kColourCells);
                }
                // All bits set means none were picked yet.
                if (a.optionals[0] != ~u32 { 0 })
                    look.optionals = a.optionals;
                // Stored a row per axis, which is a column each here.
                for (glm::length_t c = 0; c < 4; ++c)
                {
                    for (glm::length_t r = 0; r < 4; ++r)
                        shown.pose.world[c][r] = person.world[static_cast<usize>(c * 4 + r)];
                }
                shown.pose.motion = person.animation.anim_type.value_or(rct3::park::person::motion::kIdle);
                shown.saved_time = person.animation.playback_time;
                shown.speed = person.animation.playback_rate > 0 ? person.animation.playback_rate : 1.0f;
                shown.walking = person.animation.anim_type == person.animation.walk || person.animation.anim_type == person.animation.alternate_walk;
                shown.staff = staff;
                shown.saved = saved;
                scene->shown_people.push_back(shown);
            };
            for (usize i = 0; i < scene->people.guests.size(); ++i)
            {
                if (scene->people.guests[i].in_park)
                    add(scene->people.guests[i].person, false, i);
            }
            for (usize i = 0; i < scene->people.staff.size(); ++i)
                add(scene->people.staff[i].person, true, i);
            // What guests coming in at the gate wear: every head, body and legs in the guests' folders, one
            // folder for each age and sex (such as "AF" for adult women), files such as "AF01_Head_Stub". Each
            // becomes a part group of the park's people, so the new guests are kept with the park.
            // New groups take ids past those the game saves (32 bits) and those already in the park.
            save::model::PeopleObjectId next_id = save::model::PeopleObjectId { 1 } << 32;
            for (const save::model::PartGroup& g : scene->people.part_groups)
                next_id = std::max(next_id, g.id + 1);
            // The id of the park's part group of `symbol`: a group the park already has keeps its id; symbols are
            // matched in any case.
            const auto group = [&](std::string_view symbol, usize section, usize sex, usize type) {
                const auto same = [&](const save::model::PartGroup& g) { return std::ranges::equal(g.symbol, symbol, [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); }); };
                const auto known = std::ranges::find_if(scene->people.part_groups, same);
                if (known != scene->people.part_groups.end())
                    return known->id;
                scene->people.part_groups.push_back({ .id = next_id, .symbol = std::string(symbol), .section = static_cast<u8>(section), .sex = static_cast<u8>(sex), .type = static_cast<u8>(type) });
                return next_id++;
            };
            std::error_code error;
            for (const auto& age : std::filesystem::directory_iterator(*folder, error))
            {
                const std::string name = age.path().filename().string();
                // The celebrities VIP goals send each have a folder of their own, by the goals' numbers from 1.
                constexpr std::array<std::string_view, 6> kCelebrities { "Politician", "PopStar", "MovieStar", "JoeSlugger", "BobWaterman", "Smythe" };
                const auto celebrity = std::ranges::find(kCelebrities, name);
                const auto vip = celebrity != kCelebrities.end() ? static_cast<u8>(celebrity - kCelebrities.begin() + 1) : u8 { 0 };
                auto type = name.size() == 2 ? std::string_view("CTA").find(name[0]) : std::string_view::npos;
                auto sex = name.size() == 2 ? std::string_view("MF").find(name[1]) : std::string_view::npos;
                if (vip != 0)
                {
                    // Saved as the game saves them: of the special persons, their number in place of a sex.
                    type = std::to_underlying(save::model::PersonType::Special);
                    sex = vip;
                }
                // Workers wear their job's own clothes, one set to a job: animal keepers, hired with each animal
                // house, lifeguards, come with each lifeguard chair, and those hired from the staff window.
                constexpr std::array<std::pair<std::string_view, save::model::PersonType>, 5> kUniforms { {
                    { "AnimalKeeper", save::model::PersonType::AnimalKeeper },
                    { "Lifeguard", save::model::PersonType::LifeGuard },
                    { "HM", save::model::PersonType::Handyman },
                    { "Maintenance", save::model::PersonType::Mechanic },
                    { "SecurityGuard", save::model::PersonType::SecurityGuard },
                } };
                const auto uniform = std::ranges::find(kUniforms, name, &std::pair<std::string_view, save::model::PersonType>::first);
                const bool keeper = uniform != kUniforms.end();
                if (keeper)
                {
                    type = std::to_underlying(uniform->second);
                    sex = std::to_underlying(save::model::Sex::Male);
                }
                // Vendors, hired with stalls and ride entrances, wear their own; men's and women's share a folder.
                const bool vendor = name == "VM";
                if (vendor)
                    type = std::to_underlying(save::model::PersonType::Vendor);
                if (type == std::string_view::npos || sex == std::string_view::npos)
                    continue;
                for (const auto& file : std::filesystem::directory_iterator(age.path(), error))
                {
                    constexpr std::string_view kStub = "_Stub.common.ovl";
                    constexpr std::array<std::string_view, 3> kSections { "_Head", "_Body", "_Legs" };
                    // Swimwear: "_SwimSuitBody", and "_SwimSuitLegs" with or without a number after it.
                    constexpr std::array<std::string_view, 2> kSwimSections { "_SwimSuitBody", "_SwimSuitLegs" };
                    const std::string file_name = file.path().filename().string();
                    if ((vip == 0 && !keeper && !vendor && !file_name.starts_with(name)) || !file_name.ends_with(kStub))
                        continue;
                    const auto worn_by = vendor && file_name.size() > 1 ? std::string_view("MF").find(file_name[1]) : sex;
                    if (worn_by == std::string_view::npos)
                        continue;
                    const std::string_view symbol = std::string_view(file_name).substr(0, file_name.size() - kStub.size());
                    const auto section = std::ranges::find_if(kSections, [&](std::string_view s) { return symbol.ends_with(s); });
                    const auto swim_section = std::ranges::find_if(kSwimSections, [&](std::string_view s) {
                        const auto at = symbol.rfind(s);
                        return at != std::string_view::npos && std::ranges::all_of(symbol.substr(at + s.size()), [](char c) { return c >= '0' && c <= '9'; });
                    });
                    const bool swim = swim_section != kSwimSections.end();
                    const auto number = static_cast<u8>(swim ? swim_section - kSwimSections.begin() + 1 : section - kSections.begin());
                    const rct3::park::person::PartSet* part = section != kSections.end() || swim ? core::as_pointer(library.part_set(symbol)) : nullptr;
                    if (part == nullptr)
                        continue;
                    scene->wardrobe.push_back({ group(symbol, number, worn_by, type), part, static_cast<save::model::PersonType>(type), vip != 0 ? save::model::Sex::Male : static_cast<save::model::Sex>(worn_by), number, vip, swim });
                }
            }
            // Entertainers' costumes: each names its head, body and legs. The costumes' numbers are those the
            // saves give an entertainer's sub type, which the costume menu lists in the same order.
            const std::filesystem::path costumes = *folder / "Entertainers";
            for (const auto& file : std::filesystem::directory_iterator(costumes, error))
            {
                if (!file.path().string().ends_with(".common.ovl"))
                    continue;
                const auto overlay = ovl::Overlay::load(&file.path());
                if (!overlay)
                    continue;
                for (const ovl::Part* part : { &overlay->common(), core::as_pointer(overlay->unique()) })
                    for (const ovl::CostumeEntry& c : part != nullptr ? ovl::read_costumes(&*overlay, part) : std::vector<ovl::CostumeEntry> { })
                    {
                        // shortcut: a costume's number is read from the digits ending its name, as the install numbers them; read it from elsewhere if a costume ever lacks them.
                        const auto digits = std::ranges::find_if(c.name, [](char ch) { return ch >= '0' && ch <= '9'; });
                        u32 number = 0;
                        if (!c.costume || c.costume->sections.size() < 3 || std::from_chars(std::to_address(digits), c.name.data() + c.name.size(), number).ec != std::errc { } || number > 255)
                            continue;
                        for (u8 k = 0; k < 3; ++k)
                            if (const rct3::park::person::PartSet* set = core::as_pointer(library.part_set(c.costume->sections[k])))
                                scene->wardrobe.push_back({ .id = group(c.costume->sections[k], k, 0, std::to_underlying(save::model::PersonType::Entertainer)), .set = set, .type = save::model::PersonType::Entertainer, .section = k, .costume = static_cast<u8>(number) });
                    }
            }
            library.close_files();
            rct3::park::ground::GroundImages shrunk; // Copied only when they are shrunk; the library keeps its own
            if (scene->texture_detail < 1)
            {
                shrunk = library.pictures();
                fit_texture_detail(scene, &shrunk);
            }
            if (auto uploaded = ui::upload_textures(device, &(scene->texture_detail < 1 ? shrunk : library.pictures())))
                scene->people_textures = std::move(*uploaded);
            else
                logging::logger("park").warning("people pictures: {}", uploaded.error());
            logging::logger("park").info("{} people shown, {} pictures", scene->shown_people.size(), library.pictures().size());
            scene->person_models.emplace(std::move(library));
            load_carried_models(device, scene, install);
        }

        /// The sky from the install, ready to draw; a sky that cannot be read is left out.
        std::expected<void, std::string> load_sky(render::Device* device, const config::game::GameInstall* install, const config::game::GameOptions* options, std::string_view theme, ParkScene* scene)
        {
            const profiling::Scope zone("Sky");
            const auto log = logging::logger("park");
            const auto found = install->find(rct3::park::sky::kSkyFile);
            if (!found)
            {
                log.warning("no sky: {} is missing", rct3::park::sky::kSkyFile);
                return { };
            }
            auto sky = rct3::park::sky::load_sky(&*found, theme);
            if (!sky)
            {
                log.warning("sky: {}", sky.error());
                return { };
            }
            auto textures = ui::upload_textures(device, &sky->images);
            if (!textures)
                return std::unexpected(textures.error());
            scene->sky_textures = std::move(*textures);
            scene->horizon_band = rct3::park::sky::horizon_band(&*sky);
            scene->sky = std::move(sky->models);
            // Without the sky, the clear colour stands in for it; without clouds, the sky is clear.
            if (!options->flag(config::game::GameOption::Sky))
                scene->sky.dome = scene->sky.stars = scene->sky.milky_way = { };
            if (!options->flag(config::game::GameOption::Clouds))
                scene->sky.clouds = { };
            if (options->flag(config::game::GameOption::Mountains))
                scene->mountains = rct3::park::mountain_mesh(&sky->mountains, rct3::park::mountain_place(&scene->grid, theme));
            const render::VertexLayout layout { sizeof(rct3::park::GroundVertex), kGroundAttributes };
            auto pipeline = device->create_pipeline({ .shader = render::Shader::Textured, .layout = layout, .blend = render::BlendMode::Alpha, .depth_test = false, .depth_write = false, .label = "sky" });
            if (!pipeline)
                return std::unexpected(pipeline.error());
            scene->sky_pipeline = *pipeline;
            return { };
        }

        /// The park's time of day as its file left it, in the window its mode keeps. A park without opening
        /// hours keeps the whole day.
        simulation::DayClock park_day(const save::SaveFile* file, const save::ObjectIndex* index, const save::model::WorldModel* world, const config::game::GameOptions* options)
        {
            simulation::DayWindow hours;
            if (const auto park = save::model::load_park(file, index); park && park->has_park)
                hours = simulation::opening_hours(park->park.opening_minutes, park->park.closing_minutes);
            const std::optional<i32> mode = world->time ? world->time->day_night_mode : std::nullopt;
            const std::optional<f32> time = world->time ? std::optional(world->time->day_fraction) : std::nullopt;
            const simulation::DayMode day_mode = simulation::day_mode(mode);
            simulation::DayClock clock = simulation::start_day(time, simulation::day_window(day_mode, hours), simulation::day_transition(options->choice(config::game::GameOption::DayNight)));
            clock.mode = day_mode;
            clock.park_hours = hours;
            return clock;
        }

        constexpr f32 kTicketSpot = 1; ///< Along an entrance without a spot of its own, towards the ride

        /// Gives simulated ride `entity` its riders' ways on and off, as `ways_of` lays them from where `ride`'s
        /// first station has its entrance and exit, with the ticket spot the entrance's model has (its first
        /// seat). Nothing for a ride without both.
        template<typename WaysOf> void walk_ride(render::Device* device, ParkScene* scene, entt::entity entity, const save::model::Ride* ride, WaysOf&& ways_of)
        {
            if (ride->stations.empty() || !ride->stations.front().entrance_spot || !ride->stations.front().exit_spot)
                return;
            const auto entrance = std::ranges::find(scene->objects, ride->stations.front().entrance_spot->object, &save::model::PlacedObject::id);
            const auto exit = std::ranges::find(scene->objects, ride->stations.front().exit_spot->object, &save::model::PlacedObject::id);
            if (entrance == scene->objects.end() || exit == scene->objects.end())
                return;
            const auto model_of = [&](const save::model::PlacedObject& o) -> const rct3::park::object::ObjectModel* {
                const auto model = scene->models.find(rct3::park::object::model_ref(&o));
                return model != scene->models.end() ? &model->second : nullptr;
            };
            const glm::mat4 in = rct3::park::object::placed_transform(&*entrance, model_of(*entrance), &scene->grid, &scene->fitted);
            const glm::mat4 out = rct3::park::object::placed_transform(&*exit, model_of(*exit), &scene->grid, &scene->fitted);
            rct3::park::ride::RideWays ways = ways_of(in, out);
            ways.ticket = glm::vec3(in * glm::vec4(kTicketSpot, 0, 0, 1));
            ways.ticket_heading = std::atan2(in[0].x, in[0].z);
            if (model_of(*entrance) != nullptr && !model_of(*entrance)->seat_places.empty())
                rct3::park::ride::set_ticket_spot(&ways, &in, &model_of(*entrance)->seat_places.front());
            scene->sim.registry.emplace_or_replace<simulation::RideWalks>(entity, simulation::RideWalks { .ticket = ways.ticket, .ticket_heading = { ways.ticket_heading }, .on = std::move(ways.on), .off = std::move(ways.off) });
            // The entrance's and exit's gates, by the motions the buildings name ...Close, ...Open, and those ending
            // Idle that hold them there.
            for (const auto& [door, is_exit] : { std::pair { entrance, false }, std::pair { exit, true } })
            {
                const rct3::park::object::ObjectModel* model = model_of(*door);
                const auto k = save::model::PlacedObjectIndex { static_cast<usize>(door - scene->objects.begin()) };
                if (model == nullptr || !model->rig || std::ranges::contains(scene->boned_rides, k, &ParkScene::BonedRide::object))
                    continue;
                const auto motion = [&](std::string_view end) -> std::optional<usize> {
                    const auto found = std::ranges::find_if(model->animation_names, [&](const std::string& name) { return name.ends_with(end); });
                    return found != model->animation_names.end() ? std::optional(static_cast<usize>(found - model->animation_names.begin())) : std::nullopt;
                };
                const auto shut = motion("CloseIdle"), opening = motion("Open"), open = motion("OpenIdle"), shutting = motion("Close");
                if (!shut || !opening || !open || !shutting)
                    continue;
                ParkScene::BonedRide& boned = scene->boned_rides.emplace_back();
                boned.ride = entity;
                boned.object = k;
                boned.placed = is_exit ? out : in;
                auto [meshes, bones] = rct3::park::boned_meshes(&scene->objects[k.value], model, &scene->grid);
                boned.mesh = std::move(meshes);
                boned.bones = std::move(bones);
                boned.first_seat = scene->seat_carriers.size();
                boned.reach = scene->grid.tile_size_x;
                boned.gate = { *shut, *opening, *open, *shutting };
                boned.exit = is_exit;
                add_textures(device, scene, boned.mesh.mesh.batches);
            }
        }

        /// Fills ParkScene::car_facts again for the cars as they are now.
        void note_car_facts(ParkScene* scene)
        {
            scene->car_facts.assign(scene->cars.size(), { });
            const auto seated = [&](usize k) { return scene->car_facts[k].model && !scene->car_facts[k].model->seat_places.empty(); };
            for (usize i = 0; i < scene->cars.size(); ++i)
            {
                ParkScene::CarFacts& facts = scene->car_facts[i];
                if (const auto model = scene->models.find(rct3::park::object::model_ref(&scene->cars[i])); model != scene->models.end())
                    facts.model = model->second;
                const rct3::park::ride::CarSpot spot = scene->car_spots[i];
                facts.first_seated = seated(i) && std::ranges::none_of(std::views::iota(usize { 0 }, i), [&](usize k) { return scene->car_spots[k].ride == spot.ride && scene->car_spots[k].train == spot.train && seated(k); });
            }
            for (usize a = 0; a < scene->arm_cars.size(); ++a)
                scene->car_facts[scene->arm_cars[a].car].arm = a;
        }

    } // namespace

    /// The relief map uploaded beside picture `name` (park/relief_maps.hpp), or none.
    render::TextureHandle relief_of(const ui::UiTextures* textures, std::string_view name)
    {
        // Kept per thread, so building the key reuses its memory instead of allocating on every draw.
        thread_local std::string key;
        key.assign(name).append(rct3::park::kReliefSuffix);
        const auto found = textures->find(key);
        return found != textures->end() ? found->second.handle : render::TextureHandle { };
    }

    void fit_texture_detail(const ParkScene* scene, rct3::park::ground::GroundImages* images)
    {
        for (auto& [name, image] : *images)
        {
            // Worked out first: the size cannot be read in the same call that moves the image away.
            const i32 halvings = ovl::texture::texture_halvings(scene->texture_detail, image.width, image.height);
            image = ovl::texture::halved(std::move(image), halvings);
        }
    }

    /// Paints and uploads the pictures of `batches` the scene does not have yet.
    void add_textures(render::Device* device, ParkScene* scene, std::span<const rct3::park::object::ObjectBatch> batches)
    {
        std::vector<rct3::park::object::ObjectBatch> missing;
        for (const rct3::park::object::ObjectBatch& batch : batches)
        {
            // Ground-painted parts draw with the ground's own pictures.
            if (!scene->object_textures.contains(batch.texture) && !scene->ground_textures.contains(batch.texture))
                missing.push_back(batch);
        }
        if (missing.empty())
            return;
        auto pictures = rct3::park::object::paint_batches(missing, &scene->pictures);
        fit_texture_detail(scene, &pictures);
        if (scene->relief_maps)
            rct3::park::add_relief_maps(&pictures);
        // Pictures with holes keep their fill in the smaller mip levels; the rest, relief maps among them, average.
        decltype(pictures) cutouts;
        for (const rct3::park::object::ObjectBatch& batch : missing)
            if (batch.blend == rct3::park::object::PartBlend::Cutout)
                if (auto node = pictures.extract(batch.texture))
                    cutouts.insert(std::move(node));
        for (const auto& [images, mips] : { std::pair { &cutouts, ovl::texture::MipAlpha::Coverage }, std::pair { &pictures, ovl::texture::MipAlpha::Averaged } })
        {
            auto uploaded = ui::upload_textures(device, images, mips);
            if (!uploaded)
            {
                logging::logger("park").warning("object pictures: {}", uploaded.error());
                continue;
            }
            scene->object_textures.merge(*uploaded);
        }
        ++scene->texture_changes;
    }

    void seat_flat_ride(render::Device* device, ParkScene* scene, save::model::RideIndex ride_index)
    {
        if (ride_index.value >= scene->rides.rides.size() || ride_index.value >= scene->ride_entities.size())
            return;
        const save::model::Ride& ride = scene->rides.rides[ride_index.value];
        const entt::entity entity = scene->ride_entities[ride_index.value];
        if (ride.kind != save::model::RideKind::Flat || ride.base.placement == 0 || entity == entt::null)
            return;
        for (usize k = 0; k < scene->objects.size(); ++k)
        {
            const auto model = scene->objects[k].owner_ref == ride.base.placement ? scene->models.find(rct3::park::object::model_ref(&scene->objects[k])) : scene->models.end();
            if (model != scene->models.end() && !model->second.seat_places.empty())
            {
                scene->ride_seats[entity] = save::model::PlacedObjectIndex { k };
                const glm::mat4 placed = rct3::park::object::placed_transform(&scene->objects[k], &model->second, &scene->grid, &scene->fitted);
                walk_ride(device, scene, entity, &ride, [&](const glm::mat4& entrance, const glm::mat4& exit) {
                    std::vector<glm::vec3> seats;
                    for (const glm::mat4& seat : model->second.seat_places)
                        seats.emplace_back((placed * seat)[3]);
                    const auto placed_ways = rct3::park::ride::placed_walkways(&model->second.walkways, &placed);
                    return rct3::park::ride::flat_ride_ways(&placed_ways, seats, &entrance, &exit);
                });
                if (model->second.rig)
                {
                    ParkScene::BonedRide& boned = scene->boned_rides.emplace_back();
                    boned.ride = entity;
                    boned.object = save::model::PlacedObjectIndex { k };
                    boned.placed = placed;
                    auto [meshes, bones] = rct3::park::boned_meshes(&scene->objects[k], &model->second, &scene->grid);
                    boned.mesh = std::move(meshes);
                    boned.bones = std::move(bones);
                    boned.first_seat = scene->seat_carriers.size();
                    boned.seats = model->second.seat_bones.size();
                    scene->seat_carriers.resize(scene->seat_carriers.size() + boned.seats, boned.placed);
                    boned.views.assign(model->second.view_bones.size(), glm::mat4(1.0f));
                    add_textures(device, scene, boned.mesh.mesh.batches);
                }
                return;
            }
        }
    }

    void add_referenced(rct3::park::AssetIndex* index, const config::game::GameInstall* install)
    {
        std::set<std::string, std::less<>> tried_files;
        for (auto missing = index->missing_references(); !missing.empty(); missing = index->missing_references())
        {
            bool added = false;
            for (const std::string& reference : missing)
            {
                if (!tried_files.insert(reference).second)
                    continue;
                if (const auto file = install->find(std::format("{}.common.ovl", reference)))
                    added = index->add_file(&*file) || added;
            }
            if (!added)
                break;
        }
    }

    void add_ride_cars(render::Device* device, ParkScene* scene, const config::game::GameInstall* install, save::model::RideIndex from, usize count, RideCarsAdded added)
    {
        u64 last = std::max(save::model::last_look_id(scene->objects), save::model::last_look_id(scene->cars));
        rct3::park::ride::RideCars cars = added == RideCarsAdded::LiftsOnly ? rct3::park::ride::RideCars { } : rct3::park::ride::ride_cars(std::span(scene->rides.rides).subspan(from.value, count), last);
        for (rct3::park::ride::CarSpot& spot : cars.spots)
            spot.ride.value += from.value;
        // A ride whose kind has a lift car has one on each of its lift towers, numbered past its trains.
        for (const save::model::PlacedObject& o : cars.pieces)
            last = std::max(last, o.id);
        for (usize r = from.value; r < from.value + count; ++r)
        {
            const auto& lift = r < scene->track_rules.size() ? scene->track_rules[r].lift_car : std::nullopt;
            const auto& course = r < scene->courses.size() ? scene->courses[r] : std::nullopt;
            const auto file = lift && course && !course->lifts.empty() ? track::train_file(install, lift->train) : std::nullopt;
            if (!file)
                continue;
            std::string path = std::filesystem::relative(*file, install->root()).generic_string();
            path.resize(path.size() - std::string_view(".common.ovl").size());
            const save::model::Ride& ride = scene->rides.rides[r];
            for (usize l = 0; l < course->lifts.size(); ++l)
            {
                save::model::PlacedObject& o = cars.pieces.emplace_back();
                o.id = ++last;
                o.owner_ref = o.id;
                o.overlay = path;
                o.symbol = std::format("{}#0", lift->train);
                o.colours = { ride.car_colours[0], ride.car_colours[1], ride.car_colours[2] };
                if (const auto& lights = ride.car_light_colours)
                    o.light_colours = std::array<i32, 3> { (*lights)[0], (*lights)[1], (*lights)[2] };
                cars.designs.push_back({ lift->train, 0 });
                cars.spots.push_back({ .ride = save::model::RideIndex { r }, .train = ride.trains.size() + l, .front_wheels = 0, .rear_wheels = 0, .lift = l });
                cars.fitted.emplace(o.id, glm::mat4(1.0f));
            }
        }
        load_models(install, cars.pieces, false, &scene->models, &scene->pictures, cars.designs);
        const usize first = scene->cars.size();
        scene->cars.insert(scene->cars.end(), cars.pieces.begin(), cars.pieces.end());
        scene->car_spots.insert(scene->car_spots.end(), cars.spots.begin(), cars.spots.end());
        scene->saved_cars.merge(cars.fitted);
        scene->car_places.clear();
        for (const save::model::PlacedObject& car : scene->cars)
            scene->car_places.push_back(scene->saved_cars.at(car.id));
        scene->car_meshes = rct3::park::moving_meshes(scene->cars, &scene->models, &scene->grid);
        scene->car_lamps = std::ranges::any_of(scene->cars, [&](const save::model::PlacedObject& car) {
            const auto model = scene->models.find(rct3::park::object::model_ref(&car));
            return model != scene->models.end() && !model->second.lights.empty();
        });
        for (usize i = first; i < scene->cars.size(); ++i)
            if (const auto model = scene->models.find(rct3::park::object::model_ref(&scene->cars[i])); model != scene->models.end() && model->second.car_part)
            {
                // On a ride whose track turns its cars' parts they rest as they sit on their cars, not hung level.
                const usize ride = scene->car_spots[i].ride.value;
                rct3::park::object::CarPart part = *model->second.car_part;
                part.turned_by_track = ride < scene->track_rules.size() && scene->track_rules[ride].car_rotation;
                const auto& spun = model->second.second_car_part;
                scene->arm_cars.push_back({ .car = i, .joints = spun ? std::vector { part.pivot, spun->pivot } : std::vector { part.pivot }, .part = part, .spun_on_part = spun });
            }
            else if (model != scene->models.end() && !model->second.arm_joints.empty())
                scene->arm_cars.push_back({ .car = i, .joints = model->second.arm_joints });
            else if (model != scene->models.end() && model->second.rowing)
            {
                ParkScene::BonedCar& boned = scene->boned_cars.emplace_back();
                boned.car = i;
                boned.mesh = rct3::park::boned_meshes(&scene->cars[i], &model->second, &scene->grid).meshes;
                add_textures(device, scene, boned.mesh.mesh.batches);
            }
        // Arms' joints follow the cars, each where its car stands until the cars are next placed.
        scene->car_mesh_places = scene->car_places;
        for (const ParkScene::ArmCar& arm : scene->arm_cars)
            scene->car_mesh_places.insert(scene->car_mesh_places.end(), arm.joints.size(), scene->car_places[arm.car]);
        profiling::section("Mesh", [&] { rct3::park::move_meshes(&scene->car_meshes, scene->car_mesh_places); });
        add_textures(device, scene, scene->car_meshes.mesh.batches);
        note_car_facts(scene);
    }

    void drop_ride_cars(ParkScene* scene, save::model::RideIndex ride_index)
    {
        // Each car's place once the ride's own are gone, by its place now.
        std::vector<std::optional<usize>> kept(scene->cars.size());
        usize next = 0;
        for (usize i = 0; i < scene->cars.size(); ++i)
            if (scene->car_spots[i].ride != ride_index)
                kept[i] = next++;
            else
                scene->saved_cars.erase(scene->cars[i].id);
        for (usize i = scene->cars.size(); i-- > 0;)
            if (!kept[i])
            {
                scene->cars.erase(scene->cars.begin() + static_cast<std::ptrdiff_t>(i));
                scene->car_spots.erase(scene->car_spots.begin() + static_cast<std::ptrdiff_t>(i));
            }
        std::erase_if(scene->arm_cars, [&](const ParkScene::ArmCar& arm) { return !kept[arm.car]; });
        for (ParkScene::ArmCar& arm : scene->arm_cars)
            arm.car = *kept[arm.car];
        std::erase_if(scene->boned_cars, [&](const ParkScene::BonedCar& boned) { return !kept[boned.car]; });
        for (ParkScene::BonedCar& boned : scene->boned_cars)
            boned.car = *kept[boned.car];
        for (auto& [_, cars] : scene->ride_cars)
        {
            std::erase_if(cars, [&](usize car) { return !kept[car]; });
            for (usize& car : cars)
                car = *kept[car];
        }
        if (scene->riding)
            scene->riding = kept[*scene->riding];
        note_car_facts(scene);
    }

    void replace_ride_cars(render::Device* device, ParkScene* scene, const config::game::GameInstall* install, save::model::RideIndex ride_index)
    {
        drop_ride_cars(scene, ride_index);
        add_ride_cars(device, scene, install, ride_index, 1);
        board_tracked_ride(device, scene, install, ride_index);
    }

    void fit_car(simulation::Coaster* train, const rct3::park::object::ObjectModel* model, const units::Mass mass, const rct3::park::track::TrackRules* rules)
    {
        // A car riding an open trough swings in it, and a pool ride's car in its tube too, as their car files have them.
        const bool troughed = model->trough && (model->trough->open || (rules != nullptr && rules->pool_ride));
        train->trough = troughed ? std::optional(simulation::Trough { .damping = { model->trough->damping }, .centring = { model->trough->centring }, .friction = model->trough->friction, .pull = model->trough->pull, .length = model->swing_arm > 0 ? units::Distance { model->swing_arm } : simulation::slide_tuning().arm, .pivot = { model->swing_pivot } }) : std::nullopt;
        train->open_trough = !model->trough || model->trough->open;
        // A part held level stays level as it is drawn; one that swings swings as its car file has it, on an arm as
        // long as its shape's pivot is high, or a metre (chosen by eye) where its shape gives none.
        train->swinging.reset();
        train->swings.clear();
        if (const auto& part = model->car_part; part && !(part->moves.furthest && part->moves.furthest->value == 0))
        {
            const ovl::PartMoves& m = part->moves;
            train->swinging = simulation::SwingingPart {
                .line = glm::normalize(glm::mat3(part->pivot) * part->axis),
                .up = glm::normalize(glm::mat3(part->pivot) * part->up),
                .arm = { model->swing_arm > 0 ? model->swing_arm : 1.0f },
                .load = m.weight.value > 0 ? (m.weight.value + part->hung.value) / m.weight.value : 1.0f,
                .damping = m.damping,
                .centring = m.centring,
                .pull = m.pull,
                .spring = m.weight.value > 0 ? m.spring / m.weight.value : 0.0f,
                .friction = m.friction,
                .fastest = m.fastest,
                .furthest = m.furthest,
                .held_at_stops = part->held_at_stops,
                .turned_by_track = rules && rules->car_rotation,
            };
        }
        // A part that spins, or a car spinning whole, spins as its car file has it, its spring over its own weight.
        train->spinning.reset();
        train->spins.clear();
        if (const auto& spin = model->car_spin)
        {
            const ovl::PartMoves& m = spin->moves;
            train->spinning = simulation::SpinningPart {
                .lever = spin->lever,
                .damping = m.damping,
                .pull = m.pull,
                .gravity = m.gravity,
                .spring = m.weight.value > 0 ? m.spring / m.weight.value : 0.0f,
                .friction = m.friction,
                .fastest = m.fastest,
                .furthest = m.furthest,
                .stops = spin->stops,
                .rest = spin->settles ? simulation::SpinRest::Settles : simulation::SpinRest::Squares,
                .held_on_chains = spin->held_on_chains,
                .faced_by_track = rules && rules->car_facing,
            };
        }
        // How big a car is, for its wreck, from the finest look of its shape.
        train->car_bounds.reset();
        for (const rct3::park::object::ModelPart& part : model->levels.front().parts)
            for (const rct3::park::object::ModelVertex& v : part.vertices)
                train->car_bounds = train->car_bounds ? std::array { glm::min((*train->car_bounds)[0], v.position), glm::max((*train->car_bounds)[1], v.position) } : std::array { v.position, v.position };
        // shortcut: the train weighs its empty cars and links, upgrade with riders' weight.
        train->stalls_by_design = rules != nullptr && rules->trains_stall_by_design();
        if (model->mass > 0 && mass.value > 0)
        {
            train->rolling = model->rolling;
            train->resting = model->resting;
            train->drag = model->air;
            // Brakes and block brakes push each car as hard whatever it weighs: the heavier train, the less it is slowed.
            train->brake_pull *= train->mass.value / mass.value;
            train->boost_pull *= train->mass.value / mass.value;
            train->mass = mass;
        }
        if (rules != nullptr && rules->station_speed)
            train->station_speed = rules->station_speed->value;
        if (rules != nullptr)
        {
            train->water_pace = rules->water_pace;
            train->water_hold = rules->water_hold;
            train->gravity = rules->gravity;
            train->top_wait = rules->top_wait;
            train->top_short = rules->top_short;
            if (rules->launch_station_force > 0 && train->mass.value > 0)
                train->home_brake = rules->launch_station_force * static_cast<f32>(train->cars) / train->mass.value;
            if (rules->flow)
                train->flow = simulation::Coaster::Flow { .speed = rules->flow->speed.value, .force = rules->flow->force, .hold = rules->flow->hold, .alone = rules->flow->alone };
        }
    }

    void load_car_models(ParkScene* scene, const config::game::GameInstall* install, const rct3::park::ride::RideCars* cars)
    {
        load_models(install, cars->pieces, false, &scene->models, &scene->pictures, cars->designs);
    }

    void board_tracked_ride(render::Device* device, ParkScene* scene, const config::game::GameInstall* install, save::model::RideIndex ride_index)
    {
        const entt::entity entity = ride_index.value < scene->ride_entities.size() ? scene->ride_entities[ride_index.value] : entt::null;
        if (entity == entt::null)
            return;
        std::vector<usize>& cars = scene->ride_cars[entity];
        cars.clear();
        for (usize i = 0; i < scene->car_spots.size(); ++i)
            if (scene->car_spots[i].ride == ride_index)
                cars.push_back(i);
        if (cars.empty())
        {
            scene->ride_cars.erase(entity);
            return;
        }
        auto* fleet = scene->sim.registry.try_get<simulation::Trains>(entity);
        const save::model::Ride& ride = scene->rides.rides[ride_index.value];
        // A pool slide's cars swing in their trough as their car's file has them.
        if (fleet != nullptr)
            if (const auto model = scene->models.find(rct3::park::object::model_ref(&scene->cars[cars.front()])); model != scene->models.end())
            {
                // Each design weighs as its car's model has it; the first train's cars stand in the order it lists them.
                simulation::TrainKind kind;
                std::array<f32, 4> slowest { }; // Of the train's cars, the longest each of their station motions takes
                auto design = ride.trains.front().cars.begin();
                for (const usize car : cars)
                {
                    if (scene->car_spots[car].train != 0 || scene->car_spots[car].lift)
                        continue;
                    design = std::ranges::find_if(design, ride.trains.front().cars.end(), [](const save::model::Car& c) { return c.position_valid && c.design_slot >= 0; });
                    if (design == ride.trains.front().cars.end())
                        break;
                    if (const auto piece = scene->models.find(rct3::park::object::model_ref(&scene->cars[car])); piece != scene->models.end())
                    {
                        if (static_cast<usize>(design->design_slot) < kind.designs.size())
                            kind.designs[static_cast<usize>(design->design_slot)] = simulation::CarTraits { .mass = units::Mass { piece->second.mass } };
                        for (usize i = 0; i < slowest.size(); ++i)
                            slowest[i] = std::max(slowest[i], piece->second.station_motions[i]);
                    }
                    ++design;
                }
                const units::Mass mass = simulation::train_mass(&kind, &ride.trains.front());
                for (simulation::Coaster& train : fleet->trains)
                {
                    fit_car(&train, &model->second, mass, ride_index.value < scene->track_rules.size() ? &scene->track_rules[ride_index.value] : nullptr);
                    train.opening = { slowest[0] + slowest[1] };
                    train.closing = { slowest[2] + slowest[3] };
                }
            }
        // Each lift's car carries a train as long as its track, at its kind's speeds, letting it go as steeply as
        // that track points down at the top.
        const auto& lift_car = ride_index.value < scene->track_rules.size() ? scene->track_rules[ride_index.value].lift_car : std::nullopt;
        for (const usize car : lift_car&& fleet != nullptr && scene->courses[ride_index.value] ? cars : std::vector<usize> { })
        {
            const rct3::park::ride::CarSpot& spot = scene->car_spots[car];
            const auto model = scene->models.find(rct3::park::object::model_ref(&scene->cars[car]));
            if (!spot.lift || *spot.lift >= scene->courses[ride_index.value]->lifts.size() || model == scene->models.end() || model->second.carried.size() < 2)
                continue;
            const std::vector<glm::vec3>& track = model->second.carried;
            const rct3::park::track::LiftRun& run = scene->courses[ride_index.value]->lifts[*spot.lift];
            const glm::vec3 off = glm::mat3(rct3::park::track::lift_car_place(&(*scene->courses[ride_index.value]), run, &model->second, run.to)) * (track[track.size() - 1] - track[track.size() - 2]);
            const f32 drop = glm::length(off) > 0 ? std::clamp(-glm::normalize(off).y, 0.0f, 1.0f) : 0.0f;
            for (simulation::Coaster& train : fleet->trains)
                if (*spot.lift < train.lifts.size())
                {
                    simulation::Lift& l = train.lifts[*spot.lift];
                    l.carried = { rct3::park::track::carried_length(&model->second) };
                    l.up = lift_car->up;
                    l.down = lift_car->down;
                    l.drop = drop;
                }
        }
        if (fleet == nullptr || fleet->trains.empty() || !scene->courses[ride_index.value] || ride.trains.empty())
            return;
        // Riders of tracked rides board the first train as it waits at the station, seats front to back.
        // shortcut: rides built in the running park keep boarding straight in, upgrade with the station's
        // platform there.
        const auto file = install->find(std::format("tracks/Platforms/{}/{}.common.ovl", ride.platform_style, ride.platform_type));
        const auto platform = file ? rct3::park::ride::load_platform(&*file) : std::unexpected(std::string("no platform file"));
        walk_ride(device, scene, entity, &ride, [&](const glm::mat4& entrance, const glm::mat4& exit) {
            std::vector<glm::vec3> seats;
            // A car without its model (from a file the game lacks) seats its share of the train at its middle.
            const auto first_train = std::ranges::count(cars, usize { 0 }, [&](usize car) { return scene->car_spots[car].train; });
            const usize share = (scene->sim.registry.get<simulation::CycleRide>(entity).capacity + first_train - 1) / std::max<usize>(first_train, 1);
            for (const usize car : cars)
            {
                const rct3::park::ride::CarSpot& spot = scene->car_spots[car];
                if (spot.train != 0)
                    continue;
                const auto model = scene->models.find(rct3::park::object::model_ref(&scene->cars[car]));
                const glm::mat4 place = rct3::park::track::moved_along(&(*scene->courses[ride_index.value]), &scene->saved_cars.at(scene->cars[car].id), { spot.front_wheels, spot.rear_wheels }, fleet->trains.front().start - ride.trains.front().distance.value);
                if (model == scene->models.end())
                    seats.insert(seats.end(), share, glm::vec3(place[3]));
                else
                    for (const glm::mat4& seat : model->second.seat_places)
                        seats.emplace_back((place * seat)[3]);
            }
            const auto remove_cv_t = platform.value_or(rct3::park::ride::Platform { });
            return rct3::park::ride::track_ride_ways(&remove_cv_t, seats, &entrance, &exit);
        });
    }

    void animate_scenery(render::Device* device, ParkScene* scene, save::model::PlacedObjectIndex object)
    {
        const usize k = object.value;
        const auto model = k < scene->objects.size() ? scene->models.find(rct3::park::object::model_ref(&scene->objects[k])) : scene->models.end();
        // Rides' parts move with their rides (doors as guests pass, chains while the ride runs), so only what the
        // scenery lists hold moves on its own, and stalls, whose one motion loops open or closed.
        const auto owner = k < scene->objects.size() ? scene->attractions.find(scene->objects[k].id) : scene->attractions.end();
        const bool stall = owner != scene->attractions.end() && owner->second.kind == rct3::park::AttractionRef::Kind::Stall;
        if (model == scene->models.end() || !model->second.rig || scene->objects[k].hidden || (!stall && (!rct3::park::scenery_list(model->second.category) || owner != scene->attractions.end())))
            return;
        ParkScene::BonedRide& boned = scene->boned_rides.emplace_back();
        boned.object = object;
        boned.placed = rct3::park::object::placed_transform(&scene->objects[k], &model->second, &scene->grid, &scene->fitted);
        auto [meshes, bones] = rct3::park::boned_meshes(&scene->objects[k], &model->second, &scene->grid);
        boned.mesh = std::move(meshes);
        boned.bones = std::move(bones);
        boned.first_seat = scene->seat_carriers.size();
        // Half its footprint's diagonal and a tile over, for what stands taller than wide.
        boned.reach = scene->grid.tile_size_x * (std::hypot(static_cast<f32>(model->second.squares[0]), static_cast<f32>(model->second.squares[1])) / 2 + 1);
        add_textures(device, scene, boned.mesh.mesh.batches);
    }

    namespace
    {
        /// The park's people read and handed to the simulation, with the rides, path items, animals and the rest it runs.
        void start_simulation(
            render::Device* device, ParkScene* scene, const config::game::GameInstall* install, const save::SaveFile* file, const save::ObjectIndex* index, const std::optional<parkfile::SavedPark>* saved, const save::model::WorldModel* world, const std::expected<save::model::ParkModel, save::Error>* park_model, const ui::StringTable* strings, random::Seed seed, const simulation::RatingModel* ratings, const simulation::BirdRates* bird_rates, const simulation::CrashTuning* crashes,
            const simulation::BalloonTuning* balloons, const simulation::MoodTuning* moods)
        {
            const auto log = logging::logger("park");
            auto people = profiling::section("ReadPeople", [&] { return save::model::load_people(file, index); });
            // Saves made before people were kept start them again from the original park.
            const parkfile::SavedPeople* kept = *saved && (*saved)->people ? &*(*saved)->people : nullptr;
            if (people && kept != nullptr)
                *people = kept->model;
            if (people)
            {
                scene->people = std::move(*people);
                // People go by the id they are saved under; those taken in before rct3++ gave them one get theirs now.
                std::unordered_set<save::model::PeopleObjectId> person_ids;
                for (save::model::Staff& s : scene->people.staff)
                    if (s.person.id == 0 || !person_ids.insert(s.person.id).second)
                        person_ids.insert(s.person.id = simulation::actions::new_person_id(&scene->people));
                for (save::model::Guest& g : scene->people.guests)
                    if (g.person.id == 0 || !person_ids.insert(g.person.id).second)
                        person_ids.insert(g.person.id = simulation::actions::new_person_id(&scene->people));
                load_people_models(device, scene, install, seed);
                load_zoo_animals(scene, install);
                load_wild_birds(device, scene, install);
                profiling::section("Simulation", [&] {
                    scene->sim.ratings = *ratings;
                    scene->sim.bird_rates = *bird_rates;
                    scene->sim.crashes = *crashes;
                    scene->sim.balloons = *balloons;
                    scene->sim.moods = *moods;
                    simulation::import_paths(&scene->sim, world->paths, &scene->grid);
                    // The saved ones by their place in scene.people, null for those not drawn.
                    const auto by_look = [](usize count, std::span<const entt::entity> placed, const auto& records) {
                        std::vector<entt::entity> out(count, entt::null);
                        for (usize i = 0; i < placed.size() && i < records.size(); ++i)
                        {
                            if (const auto look = records[i].look; look && std::cmp_less(*look, count))
                                out[static_cast<usize>(*look)] = placed[i];
                        }
                        return out;
                    };
                    const auto placed = kept != nullptr ? parkfile::place_guests(&scene->sim, kept) : std::vector<entt::entity> { };
                    auto guests = kept != nullptr ? by_look(scene->people.guests.size(), placed, kept->guests) : simulation::import_guests(&scene->sim, &scene->people);
                    simulation::import_stalls(&scene->sim, &scene->rides, &scene->carried);
                    simulation::import_pools(&scene->sim, &scene->pools, scene->scenery_pool_extras);
                    const auto timings = simulation::flat_ride_timings(&scene->rides, scene->objects, [&](const save::model::PlacedObject& o) -> const rct3::park::object::ObjectModel* {
                        const auto found = scene->models.find(rct3::park::object::model_ref(&o));
                        return found != scene->models.end() ? &found->second : nullptr;
                    });
                    // Each kind's rules read once, before their courses are built and their trains boarded, however many of its rides the park has.
                    std::map<std::pair<std::string, std::string>, rct3::park::track::TrackRules> kinds;
                    for (const save::model::Ride& ride : scene->rides.rides)
                    {
                        const auto key = std::pair { ride.base.overlay_path, ride.base.symbol };
                        if (ride.kind == save::model::RideKind::Tracked && !kinds.contains(key))
                        {
                            const auto file = install->find(std::format("{}.common.ovl", ride.base.overlay_path));
                            kinds[key] = file ? rct3::park::track::load_track_rules(&*file, ride.base.symbol) : rct3::park::track::TrackRules { };
                        }
                        scene->track_rules.push_back(kinds.contains(key) ? kinds[key] : rct3::park::track::TrackRules { });
                    }
                    // The courses of the rides whose trains go round, for the simulation to run them on.
                    std::map<std::string, std::optional<rct3::park::track::PieceCatalogue>, std::less<>> catalogues;
                    const rct3::park::track::PieceShapeOf shape_of = [&](const save::model::TrackPiece& piece, const save::model::PlacedObject& object) -> std::optional<const rct3::park::track::PieceShape&> {
                        auto [at, added] = catalogues.try_emplace(object.overlay);
                        if (added)
                        {
                            if (const auto file = install->find(std::format("{}.common.ovl", object.overlay)))
                            {
                                if (auto loaded = rct3::park::track::load_piece_catalogue(&*file, object.overlay))
                                    at->second = std::move(*loaded);
                            }
                        }
                        return at->second ? rct3::park::track::shape_named(&*at->second, piece.symbol) : std::nullopt;
                    };
                    std::vector<std::optional<simulation::Coaster>> coasters(scene->rides.rides.size());
                    scene->courses.assign(scene->rides.rides.size(), std::nullopt);
                    for (usize i = 0; i < scene->rides.rides.size(); ++i)
                    {
                        if (auto course = rct3::park::track::track_course(&scene->rides.rides[i], scene->objects, &scene->models, &scene->grid, &scene->fitted, shape_of, scene->track_rules[i].cars_run))
                        {
                            coasters[i] = simulation::coaster_of(&*course, &scene->rides.rides[i]);
                            scene->courses[i] = std::move(*course);
                        }
                    }
                    const auto guests_room = simulation::ride_guests(&scene->rides, [&](std::string_view path) { return install->find(path); });
                    scene->ride_entities = simulation::import_rides(&scene->sim, &scene->rides, timings, coasters, guests_room);
                    for (usize i = 0; i < scene->ride_entities.size(); ++i)
                        if (scene->ride_entities[i] == entt::null && scene->courses[i])
                        {
                            scene->ride_entities[i] = simulation::import_climb_slide(&scene->sim, &scene->rides.rides[i], &(*scene->courses[i]));
                            if (scene->ride_entities[i] == entt::null)
                                scene->ride_entities[i] = simulation::import_walk_through(&scene->sim, &scene->rides.rides[i], &(*scene->courses[i]), guests_room[i]);
                        }
                    for (usize i = 0; const auto seating : simulation::ride_seatings(&scene->rides, [&](std::string_view path) { return install->find(path); }))
                        if (const entt::entity e = scene->ride_entities[i++]; seating && e != entt::null)
                            scene->ride_seatings[e] = static_cast<u8>(*seating);
                    simulation::bar_children(&scene->sim, scene->ride_entities, simulation::ride_flags(&scene->rides, [&](std::string_view path) { return install->find(path); }));
                    simulation::value_flat_rides(&scene->sim, scene->ride_entities, &scene->rides, simulation::ride_worths(&scene->rides, [&](std::string_view path) { return install->find(path); }));
                    for (const auto kind : simulation::ride_kinds(&scene->rides, [&](std::string_view path) { return install->find(path); }))
                        scene->ride_groups.push_back(kind ? simulation::ride_group(*kind) : simulation::RideGroup::Other);
                    const auto solid_tiles = track::boat_obstacles(scene);
                    simulation::import_boats(&scene->sim, &scene->rides, scene->ride_entities, scene->courses, &scene->grid, world->water.bodies, &solid_tiles);
                    // Each kind of boat handles as its train sets it.
                    for (usize k = 0; k < scene->cars.size(); ++k)
                        if (const usize ride = scene->car_spots[k].ride.value; ride < scene->ride_entities.size() && scene->ride_entities[ride] != entt::null)
                            if (auto* boats = scene->sim.registry.try_get<simulation::Boats>(scene->ride_entities[ride]))
                                if (const auto model = scene->models.find(rct3::park::object::model_ref(&scene->cars[k])); model != scene->models.end() && model->second.boat_handling.turn_most > 0)
                                    boats->handling = model->second.boat_handling;
                    simulation::link_stations(&scene->sim, scene->ride_entities, scene->courses, &scene->grid);
                    for (const save::model::RideShow& show : scene->shows)
                        stage_show(scene, &show);
                    for (usize i = 0; i < scene->ride_entities.size(); ++i)
                        if (auto* cycle = scene->ride_entities[i] == entt::null ? nullptr : scene->sim.registry.try_get<simulation::CycleRide>(scene->ride_entities[i]))
                            cycle->untested = rct3::park::track::awaits_first_lap(&scene->track_rules[i], &scene->rides.rides[i]);
                    for (usize i = 0; i < scene->rides.rides.size(); ++i)
                    {
                        const save::model::RideIndex ride { i };
                        seat_flat_ride(device, scene, ride);
                        // Lift cars are known only once the kind's rules are read, after the cars were added.
                        if (scene->track_rules[i].lift_car && scene->courses[i] && !scene->courses[i]->lifts.empty())
                            replace_ride_cars(device, scene, install, ride);
                        else
                            board_tracked_ride(device, scene, install, ride);
                    }
                    simulation::start_guests(&scene->sim);
                    if (kept != nullptr)
                    {
                        parkfile::place_guest_dice(&scene->sim, kept, placed);
                        parkfile::place_parties(&scene->sim, kept, placed);
                        parkfile::place_swimmers(&scene->sim, kept, placed);
                        parkfile::place_queues(&scene->sim, (*saved)->queues, placed);
                        parkfile::place_runs(&scene->sim, (*saved)->runs, placed);
                    }
                    else
                    {
                        simulation::keep_saved_queue_order(&scene->sim, &scene->people, guests, &scene->rides, scene->ride_entities);
                        simulation::board_saved_riders(&scene->sim, &scene->people, guests, &scene->rides, scene->ride_entities);
                        simulation::keep_saved_errands(&scene->sim, &scene->people, guests);
                        simulation::resume_saved_swimmers(&scene->sim, &scene->people, guests);
                        simulation::import_parties(&scene->sim, &scene->people, guests);
                    }
                    if (*saved && (*saved)->litter)
                        parkfile::place_litter(&scene->sim, *(*saved)->litter);
                    else
                        simulation::import_litter(&scene->sim, &scene->people, scene->park.time);
                    // The benches the game's park lists, and those placed in ours, which it does not.
                    // Each seats as many as its model has seats for.
                    std::vector<u64> benches = world->benches;
                    std::unordered_map<u64, usize> seats;
                    for (const save::model::PlacedObject& o : scene->objects)
                    {
                        const auto model = scene->models.find(rct3::park::object::model_ref(&o));
                        if (o.hidden || model == scene->models.end() || model->second.category != std::to_underlying(rct3::park::ItemCategory::Bench))
                            continue;
                        seats[o.id] = model->second.seat_places.size();
                        if (!std::ranges::contains(benches, o.id))
                            benches.push_back(o.id);
                    }
                    simulation::import_path_items(&scene->sim, scene->objects, scene->bins, benches, scene->signs);
                    simulation::import_flower_beds(&scene->sim, scene->objects, *saved && !(*saved)->flower_beds.empty() ? (*saved)->flower_beds : world->flower_beds, [&](const save::model::PlacedObject& o) {
                        const auto model = scene->models.find(rct3::park::object::model_ref(&o));
                        return model != scene->models.end() ? model->second.water_capacity : std::nullopt;
                    });
                    // What vandals broke stays broken until mended.
                    for (auto [e, item] : scene->sim.registry.view<simulation::PathItem>().each())
                    {
                        item.broken = scene->broken_objects.contains(item.object);
                        if (const auto bench = seats.find(item.object); bench != seats.end() && bench->second > 0)
                            item.seats = static_cast<u8>(std::min<usize>(bench->second, 255));
                    }
                    for (const save::model::PlacedObject& o : scene->objects)
                        if (const auto wall = rct3::park::edge_wall(&o, &scene->models, &scene->grid))
                            simulation::set_wall(&scene->sim, &*wall, true);
                    simulation::import_cover(&scene->sim, [&](std::span<const glm::vec3> points) { return rct3::park::overheads(points, scene->objects, &scene->models, &scene->grid, &scene->fitted); });
                    simulation::import_facilities(&scene->sim, &scene->rides, [&](const save::model::Ride& ride) -> std::optional<u32> {
                        const auto file = install->find(std::format("{}.common.ovl", ride.base.overlay_path));
                        return file ? rct3::park::special_attraction_kind(&*file, std::string_view(ride.base.symbol).substr(0, ride.base.symbol.find(':'))) : std::nullopt;
                    });
                    simulation::import_galleries(&scene->sim, &scene->rides, &scene->enclosures);
                    if (auto raw = save::model::read_raw_parts(file, index); !raw.objects.empty())
                    {
                        simulation::import_ride_events(&scene->sim, &raw, [&](u64 id) -> std::optional<units::Seconds> {
                            const auto o = std::ranges::find(scene->objects, id, &save::model::PlacedObject::id);
                            const auto model = o == scene->objects.end() ? scene->models.end() : scene->models.find(rct3::park::object::model_ref(&*o));
                            return model == scene->models.end() || model->second.animation_seconds.empty() ? std::nullopt : std::optional(units::Seconds { model->second.animation_seconds.front() });
                        });
                        scene->sim.registry.ctx().insert_or_assign(std::move(raw));
                    }
                    // Once every attraction and ride event is in, the thoughts about them.
                    if (kept == nullptr)
                        simulation::keep_saved_thoughts(&scene->sim, &scene->people, guests, scene->park.time);
                    simulation::import_sights(&scene->sim, scene->objects, [&](const save::model::PlacedObject& o) -> std::optional<simulation::PathItemKind> {
                        const auto model = scene->models.find(rct3::park::object::model_ref(&o));
                        return model == scene->models.end() ? std::nullopt : simulation::sight_of(model->second.category, model->second.feature);
                    });
                    simulation::import_item_setups(&scene->sim, world->item_setups);
                    simulation::import_scenery(&scene->sim, scene->objects, [&](const save::model::PlacedObject& o) {
                        const auto model = scene->models.find(rct3::park::object::model_ref(&o));
                        return model == scene->models.end() ? 0.0f : simulation::scenery_weight(model->second.category, model->second.feature);
                    });
                    simulation::import_gate(&scene->sim, scene->objects, [&](const save::model::PlacedObject& o) -> std::optional<std::array<i32, 2>> {
                        const auto model = scene->models.find(rct3::park::object::model_ref(&o));
                        if (model == scene->models.end() || model->second.category != std::to_underlying(rct3::park::ItemCategory::ParkEntrance))
                            return std::nullopt;
                        return model->second.squares;
                    });
                    simulation::keep_staff_in(&scene->sim, &scene->grid);
                    for (auto [e, gate] : scene->sim.registry.view<simulation::ParkGate>().each())
                        gate.closed = *park_model && (*park_model)->has_park && !(*park_model)->park.flags.has(save::model::ParkFlag::Open);
                    if (*park_model && (*park_model)->group_mix)
                        simulation::import_party_mix(&scene->sim, &(*(*park_model)->group_mix));
                    const auto placed_staff = kept != nullptr ? parkfile::place_staff(&scene->sim, kept) : std::vector<entt::entity> { };
                    auto staff = kept != nullptr ? by_look(scene->people.staff.size(), placed_staff, kept->staff) : simulation::import_staff(&scene->sim, &scene->people);
                    if (kept == nullptr)
                    {
                        std::vector<u64> displays;
                        std::ranges::transform(scene->fireworks.displays, std::back_inserter(displays), &particles::Display::object);
                        simulation::resume_saved_uses(&scene->sim, &scene->people, guests, staff, world->use_points, &scene->carried, displays);
                    }
                    simulation::import_passport_rules(&scene->sim, &scene->people, world->use_points, &scene->carried);
                    if (kept != nullptr && kept->passport)
                        scene->sim.registry.ctx().insert_or_assign(*kept->passport);
                    // The animals as our save kept them, else as the original park did.
                    if (kept != nullptr && (*saved)->animals)
                        parkfile::place_animals(&scene->sim, &(*(*saved)->animals), placed_staff);
                    else
                    {
                        const simulation::SavedZoo zoo {
                            .people = &scene->people,
                            .guests = guests,
                            .staff = kept == nullptr ? std::span<const entt::entity>(staff) : std::span<const entt::entity> { },
                            .objects = scene->objects,
                            .grid = &scene->grid,
                            .enclosures = &scene->enclosures,
                            .fence_upkeep = world->fence_upkeep,
                            .squares_of = [&](const save::model::PlacedObject* o) -> std::optional<std::array<i32, 2>> {
                                const auto model = scene->models.find(rct3::park::object::model_key(o));
                                return model != scene->models.end() ? std::optional(model->second.squares) : std::nullopt;
                            },
                            .door_of = [&](const save::model::PlacedObject* o) -> std::optional<glm::vec3> {
                                const auto model = scene->models.find(rct3::park::object::model_key(o));
                                if (model == scene->models.end() || !model->second.door_place)
                                    return std::nullopt;
                                return glm::vec3(rct3::park::object::placed_transform(o, &model->second, &scene->grid) * glm::vec4(*model->second.door_place, 1));
                            },
                            .name = [&](const save::model::ZooAnimal* z) { return ui::saved_animal_name(strings, z); },
                            .now = *park_model ? (*park_model)->clock.time : 0.0f,
                        };
                        simulation::import_saved_zoo(&scene->sim, &zoo);
                    }
                    if (!scene->sim.registry.view<const simulation::Animal>().empty())
                    {
                        const std::array<save::model::PlacedObject, 3> shapes { animal_crate(), animal_dart(false), animal_dart(true) };
                        load_models(install, shapes, false, &scene->models, &scene->pictures);
                        animals_changed(device, scene);
                    }
                    if (*saved && (*saved)->simulation)
                    {
                        parkfile::place_simulation(&scene->sim, &(*(*saved)->simulation));
                        scene->sim_time = (*saved)->simulation->unstepped.value;
                    }
                    // A save that kept the simulated park whole puts it in place of the one made again above, entity for
                    // entity, so the run goes on exactly as it would have; the scene's rides and people go over to its
                    // entities: the rides by their saved ids, the people by the entities they were saved as.
                    if (*saved && !(*saved)->world.empty() && kept != nullptr)
                    {
                        // Read first over the park's own paths, as below, so the places on them are checked too.
                        simulation::SimWorld trial { .paths = scene->sim.paths };
                        if (const auto check = parkfile::read_park_file((*saved)->world, &trial); !check)
                            log.warning("the simulated park kept: {}; it is made again from the rest of the save", check.error());
                        else
                        {
                            std::unordered_map<entt::entity, entt::entity> moved;
                            std::unordered_map<u64, entt::entity> rides_was;
                            for (const auto [e, attraction] : scene->sim.registry.view<const simulation::Attraction>().each())
                                if (attraction.saved != 0)
                                    rides_was.emplace(attraction.saved, e);
                            for (usize i = 0; i < placed.size() && i < kept->guests.size(); ++i)
                                moved[placed[i]] = static_cast<entt::entity>(kept->guests[i].entity);
                            for (usize i = 0; i < placed_staff.size() && i < kept->staff.size(); ++i)
                                if (placed_staff[i] != entt::null)
                                    moved[placed_staff[i]] = static_cast<entt::entity>(kept->staff[i].entity);
                            if (auto read = parkfile::read_park_file((*saved)->world, &scene->sim); !read)
                                log.error("the simulated park kept: {}", read.error()); // Read once above, so it does not fail here
                            for (const auto [e, attraction] : scene->sim.registry.view<const simulation::Attraction>().each())
                                if (const auto was = rides_was.find(attraction.saved); attraction.saved != 0 && was != rides_was.end())
                                    moved[was->second] = e;
                            const auto to = [&](entt::entity e) {
                                const auto found = moved.find(e);
                                return found != moved.end() ? found->second : entt::null;
                            };
                            const auto rekey = [&](auto& map) {
                                std::remove_cvref_t<decltype(map)> out;
                                for (auto& [e, value] : map)
                                    if (const entt::entity now = to(e); now != entt::null)
                                        out.emplace(now, std::move(value));
                                map = std::move(out);
                            };
                            for (entt::entity& e : scene->ride_entities)
                                e = to(e);
                            for (ParkScene::BonedRide& boned : scene->boned_rides)
                                boned.ride = to(boned.ride);
                            rekey(scene->ride_seatings);
                            rekey(scene->ride_seats);
                            rekey(scene->ride_cars);
                            for (entt::entity& e : guests)
                                e = to(e);
                            for (entt::entity& e : staff)
                                e = to(e);
                            // The books took in the run's counts kept with it as far as they had, and no further.
                            if (const auto& run = (*saved)->simulation)
                            {
                                scene->wages_seen = run->wages_seen;
                                scene->supplies_seen = run->supplies_seen;
                                scene->receipts_seen = run->receipts_seen;
                                scene->vandalism_seen = run->vandalism_seen;
                                scene->vandalism_warnings_seen = run->vandalism_warnings_seen;
                                scene->awards_month = run->awards_month;
                                scene->goals_day = run->goals_day;
                                scene->research_time = run->research_time;
                                scene->themes_judged = run->themes_judged;
                                scene->park.wind_wait = run->wind_wait;
                                scene->sites_due = run->sites_due;
                            }
                        }
                    }
                    for (const auto [e, upkeep] : scene->sim.registry.view<const simulation::Upkeep>().each())
                    {
                        if (upkeep.broken)
                            scene->broken_rides.push_back({ e });
                        if (upkeep.reliability.value < kLowReliability)
                            scene->unreliable_rides.push_back(e);
                    }
                    scene->known_guests.insert(guests.begin(), guests.end());
                    for (entt::entity& e : staff)
                        if (e != entt::null && !scene->sim.registry.all_of<simulation::Staff>(e))
                            e = entt::null;
                    scene->staff_walkers = std::move(staff);
                    scene->staff_walkers.resize(scene->people.staff.size(), entt::null);
                    for (ShownPerson& p : scene->shown_people)
                    {
                        if (!p.staff && p.saved < guests.size() && guests[p.saved] != entt::null && scene->sim.registry.all_of<simulation::Stride>(guests[p.saved]))
                        {
                            p.guest = guests[p.saved];
                            p.swimwear = simulation::in_swimwear(&scene->sim.registry, p.guest); // As the simulation has them, not as saved
                        }
                        // A vendor stands in their booth as saved, serving the riders handing over their tickets, and a
                        // lifeguard sits in their chair.
                        else if (p.staff && p.saved < scene->staff_walkers.size() && scene->staff_walkers[p.saved] != entt::null)
                        {
                            p.guest = scene->staff_walkers[p.saved];
                            scene->known_guests.insert(p.guest); // A keeper is not hired again
                        }
                    }
                });
            }
            else
                log.warning("people: {}", save::to_string(people.error()));
        }
    } // namespace

    std::expected<void, std::string> build_park_layout_parts(ParkScene* scene, const ui::Palette* palette, const ui::StringTable* strings, ui::ActionTable* interface_actions, std::span<const std::string_view> parts)
    {
        ui::Widget& root = scene->desktop->root();
        const auto wanted = [&](std::string_view part) { return parts.empty() || std::ranges::contains(parts, part); };
        // A part built again takes the place among the root's widgets of the one it had.
        const auto put = [&](std::string_view name, std::unique_ptr<ui::Widget> made) {
            if (const auto old = root.find(name))
                root.replace(&*old, std::move(made));
            else
                root.adopt(std::move(made));
        };
        const ui::BuildContext with { .actions = interface_actions, .palette = palette };
        if (wanted(ui::kToolRowPart))
        {
            auto row = ui::build_part(scene->layout, ui::kToolRowPart, &with);
            if (!row)
                return std::unexpected(std::format("layout: {}", row.error()));
            auto menus = ui::screens::park_view::read_tool_menus(scene->layout);
            if (!menus)
                return std::unexpected(std::format("layout: {}", menus.error()));
            auto made = std::make_unique<ui::screens::park_view::ToolRow>(std::string(kToolsName), skins::tool_row_style(palette), std::move(*row), std::move(*menus), strings);
            ui::screens::park_view::ToolRow& tools = *made;
            put(kToolsName, std::move(made));
            scene->tool_row_edge = tools.edge();
            // Only these menu items do anything yet; the rest show faded until their tools exist.
            for (usize t = 0; t < ui::screens::park_view::kParkToolCount; ++t)
            {
                for (const ui::screens::park_view::ToolMenuItem& entry : tools.menu(static_cast<ui::screens::park_view::ParkTool>(t)))
                    tools.set_available(
                        entry.item,
                        entry.item == ui::screens::park_view::ToolItem::DeleteOne || entry.item == ui::screens::park_view::ToolItem::DeleteArea || entry.item == ui::screens::park_view::ToolItem::ShapeGround || entry.item == ui::screens::park_view::ToolItem::PaintGround || entry.item == ui::screens::park_view::ToolItem::Water || entry.item == ui::screens::park_view::ToolItem::Waterfalls || entry.item == ui::screens::park_view::ToolItem::People || entry.item == ui::screens::park_view::ToolItem::Scenery
                            || entry.item == ui::screens::park_view::ToolItem::SeeThroughGround || entry.item == ui::screens::park_view::ToolItem::AnimalTiles || entry.item == ui::screens::park_view::ToolItem::Grid || entry.item == ui::screens::park_view::ToolItem::Contours || entry.item == ui::screens::park_view::ToolItem::PathHeights || entry.item == ui::screens::park_view::ToolItem::RideHeights || entry.item == ui::screens::park_view::ToolItem::Supports
                            || entry.item == ui::screens::park_view::ToolItem::Options || entry.item == ui::screens::park_view::ToolItem::About || entry.item == ui::screens::park_view::ToolItem::Save || entry.item == ui::screens::park_view::ToolItem::Load || entry.item == ui::screens::park_view::ToolItem::SavedStructures || ui::screens::build::build_list(entry.item) || ui::screens::management::management_topic(entry.item));
            }
        }
        if (wanted(ui::kParkBarPart))
        {
            auto bar = ui::screens::park_view::build_park_bar(scene->layout, palette, strings);
            if (!bar)
                return std::unexpected(std::format("layout: {}", bar.error()));
            put(kBarName, std::make_unique<ui::screens::park_view::ParkBar>(std::string(kBarName), skins::park_bar_style(), std::move(*bar), strings));
        }
        // The round panels stand over the tool row, as the path and land panels do, so a new row moves them too.
        for (const auto [panel, part] : { std::pair { kInfoName, ui::screens::info::kInfoPanelPart }, std::pair { kDesignPlacingName, ui::screens::info::kDesignPlacingPanelPart }, std::pair { kPlacingName, ui::screens::info::kPlacingPanelPart } })
        {
            if (!wanted(part) && !wanted(ui::kToolRowPart))
                continue;
            ui::screens::info::InfoPanelStyle style = skins::info_panel_style(palette);
            if (const auto read = ui::screens::info::read_info_panel(scene->layout, part, &style); !read)
                return std::unexpected(std::format("layout: {}", read.error()));
            style.raise = std::max(0.0f, skins::over_tool_row(scene->tool_row_edge) - style.margin.y);
            // One there already takes the new corner and keeps what it shows.
            if (auto open = root.find_as<ui::screens::info::InfoPanel>(panel))
                open->restyle(std::move(style));
            else
                root.adopt(std::make_unique<ui::screens::info::InfoPanel>(std::string(panel), std::move(style)));
        }
        // The drawer is made with the park, behind the bar; read again, it keeps its messages.
        if (std::ranges::contains(parts, ui::screens::park_view::kMessagesPart))
        {
            auto held = ui::screens::park_view::build_message_drawer(scene->layout, strings);
            if (!held)
                return std::unexpected(std::format("layout: {}", held.error()));
            if (auto drawer = root.find_as<ui::screens::park_view::MessageDrawer>(kMessagesName))
                drawer->take_part(std::move(*held));
        }
        return { };
    }

    std::expected<ParkScene, std::string> create_park_scene(
        render::Device* device, const config::game::GameInstall* install, const ui::StringTable* strings, const ui::Palette* palette, const ui::InterfaceLayout* layout, ui::ActionTable* interface_actions, const config::game::GameOptions* options, const std::filesystem::path* path, random::Seed seed, const simulation::RatingModel* ratings, const simulation::BirdRates* bird_rates, const simulation::CrashTuning* crashes, const simulation::BalloonTuning* balloons, const simulation::MoodTuning* moods,
        const ParkLoadReport& report)
    {
        const profiling::Scope zone("LoadPark");
        const auto log = logging::logger("park");
        const auto begin = [&](ParkLoadStage stage) {
            if (report)
                report(stage);
        };
        // ── 1. Read the file ──
        // A game save, or one of ours over the game save it started from. What it reads stays for the steps below;
        // the save file reads from `bytes`.
        begin(ParkLoadStage::ReadFile);
        auto bytes = profiling::section("ReadFile", [&] { return read_file(path); });
        if (!bytes)
            return std::unexpected(bytes.error());
        // One of ours: the original park it started from, with the player's changes put over it below.
        std::optional<parkfile::SavedPark> saved;
        if (parkfile::is_park_file(*bytes))
        {
            auto read = parkfile::read_saved_park(*bytes);
            if (!read)
                return std::unexpected(read.error());
            saved = std::move(*read);
            *bytes = std::move(saved->base);
            // A run saved goes on from its own seed, whatever this one was opened with.
            if (saved->simulation)
                seed = saved->simulation->seed;
        }
        // What an original park holds that loading never looks at is told once the park is in.
        std::optional<save::FieldReads> reads;
        if (!saved)
            reads.emplace(*bytes);
        const auto file = profiling::section("ParseSave", [&] { return save::read_save(*bytes, { .verify_checksum = false }); });
        if (!file)
            return std::unexpected(std::string(save::to_string(file.error())));
        const save::ObjectIndex index(&*file);
        auto world = save::model::load_world(&*file, &index);
        if (!world)
            return std::unexpected(std::string(save::to_string(world.error())));
        if (saved)
        {
            world->terrain = std::move(saved->grid);
            world->paths = std::move(saved->paths);
            world->objects = std::move(saved->objects);
            world->bins = std::move(saved->bins);
            world->signs = std::move(saved->signs);
        }
        if (world->terrain.empty())
            return std::unexpected("the park has no ground");

        ParkScene scene;
        scene.interface_actions = interface_actions;
        interface_actions->pressed.clear();
        scene.base = *bytes;
        scene.surface_detail = options->choice(config::game::GameOption::SurfaceDetail);
        scene.relief_maps = scene.surface_detail >= 2;
        scene.texture_detail = options->get(config::game::GameOption::TextureDetail);
        scene.grid = std::move(world->terrain);
        scene.seed = seed;
        scene.layout = layout;
        scene.sim.seed = seed;
        scene.sim.gameplay = random::stream(seed, random::RandomStream::Gameplay);
        scene.file = *path;
        log.info("{}: seed {} ({})", path->string(), random::seed_text(seed), saved && saved->simulation ? "kept with the save" : "--seed repeats it");
        scene.camera = rct3::park::overview(&scene.grid);
        scene.day_clock = park_day(&*file, &index, &*world, options);
        if (saved)
        {
            scene.camera = saved->camera;
            const simulation::DayClock from_file = scene.day_clock;
            const simulation::DayMode mode = saved->day_mode.value_or(from_file.mode);
            scene.day_clock = simulation::start_day(saved->progress.day_time, simulation::day_window(mode, from_file.park_hours), from_file.transition);
            scene.day_clock.mode = mode;
            scene.day_clock.park_hours = from_file.park_hours;
        }
        scene.opening_camera = scene.camera;

        // ── 2. Pools ──
        begin(ParkLoadStage::Ground);
        {
            // The park's own pools, then those the player laid, which the park keeps as squares. A park from the game
            // has its pools taken in as squares too, the pieces and rooms it placed for them left for those the squares
            // place, so the pool tool works on them; a park saved since keeps them as squares itself, unless saved before
            // the pools were kept as they are now.
            if (!world->pool_segments.empty())
            {
                if (!saved || !saved->pools)
                {
                    scene.pools = rct3::park::pools::saved_pools(&*world, world->objects);
                    // A room's scenery may be kept twice on its tile, once not named by the room: both go, or the one left
                    // over hides the room, a plain prop that cannot be opened.
                    const auto room = [&](const save::model::PlacedObject& o) { return std::ranges::any_of(scene.pools.rooms, [&](const rct3::park::pools::PoolRoom& r) { return r.col == o.col && r.row == o.row && r.symbol == o.symbol; }); };
                    std::erase_if(world->objects, [&](const save::model::PlacedObject& o) { return std::ranges::contains(world->changing_rooms, o.id, &save::model::ChangingRoomState::object_ref) || room(o); });
                    rct3::park::pools::drop_saved_pool_pieces(&scene.pools, rct3::park::kPoolOverlay, &world->objects);
                }
                world->pool_water.clear();
            }
            if (saved && saved->pools)
                scene.pools = *saved->pools;
            scene.saved_pool_water = world->pool_water.size();
            std::ranges::copy(rct3::park::pools::pool_water(&scene.pools), std::back_inserter(world->pool_water));
        }

        // ── 3. Ground, water and GPU textures ──
        // Built one by one; whatever fails leaves the rest for destroy_park_scene.
        const auto fail = [&](std::string message) -> std::expected<ParkScene, std::string> {
            destroy_park_scene(device, &scene);
            return std::unexpected(std::move(message));
        };
        const render::VertexLayout ground_layout { sizeof(rct3::park::GroundVertex), kGroundAttributes };
        // Also drawn into the map at the end.
        rct3::park::ground::GroundImages images;
        {
            // The ground itself is built on the first frame (rebuild_ground), with the pavings known by then; the
            // paths' and queues' pictures are read here.
            const rct3::park::ground::GroundPathMap paths = rct3::park::ground::ground_path_map(world->paths, &scene.grid);
            const rct3::park::ground::GroundQueues queues = rct3::park::ground::ground_queues(world->paths, &scene.grid);
            scene.footpaths.pavings_stale = true;
            scene.footpaths.paths = world->paths;
            scene.footpaths.water = world->water;
            scene.footpaths.pools = world->pool_water;
            scene.footpaths.waterfalls = saved && saved->waterfalls ? *saved->waterfalls : world->waterfalls;
            scene.enclosures = saved && saved->animals ? saved->animals->enclosures : world->enclosures;
            scene.footpaths.pictured = paths.styles;
            if (auto water = create_park_water(device, &scene.water, { }, &ground_layout); !water)
                return fail(water.error());
            // Their mesh is built with the ground's water, on the first frame.
            scene.waterfalls.detail = static_cast<rct3::park::WaterfallDetail>(options->choice(config::game::GameOption::WaterfallDetail));
            create_park_waterfalls(device, &scene.waterfalls, &ground_layout);
            auto ground = device->create_pipeline({ .shader = render::Shader::Lit, .layout = ground_layout, .blend = render::BlendMode::Alpha, .label = "ground" });
            if (!ground)
                return fail(ground.error());
            scene.ground_pipeline = *ground;
            auto ground_depth = device->create_pipeline({ .shader = render::Shader::Lit, .layout = ground_layout, .colour_write = false, .label = "ground depth" });
            if (!ground_depth)
                return fail(ground_depth.error());
            scene.ground_depth_pipeline = *ground_depth;
            auto ground_faded = device->create_pipeline({ .shader = render::Shader::Lit, .layout = ground_layout, .blend = render::BlendMode::Faded, .depth_write = false, .fade = kFadedGround, .label = "faded ground" });
            if (!ground_faded)
                return fail(ground_faded.error());
            scene.ground_faded_pipeline = *ground_faded;
            const std::vector<std::byte> noise = rct3::park::ground::variation_texels();
            // Without it the ground is drawn plain.
            if (auto variation = device->create_texture({ .width = rct3::park::ground::kVariationSize, .height = rct3::park::ground::kVariationSize, .pixels = noise, .label = "ground variation" }))
                scene.variation = *variation;

            for (const std::string_view name : rct3::park::ground::kGroundFiles)
            {
                const auto found = install->find(name);
                if (!found)
                    continue;
                if (const auto added = rct3::park::ground::add_ground_images(&images, &*found); !added)
                    log.warning("{}: {}", name, added.error());
            }
            std::vector<rct3::park::ground::TunnelPictures> tunnels;
            for (const rct3::park::ground::TunnelStyle& style : rct3::park::ground::kTunnelStyles)
            {
                const std::string name = rct3::park::ground::tunnel_texture_file(style.name);
                const auto found = install->find(name);
                auto loaded = found ? rct3::park::ground::load_tunnel_pictures(&*found, &style) : std::unexpected(std::string("not found"));
                if (loaded && *loaded)
                    tunnels.push_back(std::move(**loaded));
                else
                    log.warning("{}: {}", name, loaded ? "no picture" : loaded.error());
            }
            rct3::park::ground::add_tunnel_images(&images, tunnels);
            for (usize i = 0; i < paths.styles.size(); ++i)
            {
                const std::string name = rct3::park::ground::path_texture_file(paths.styles[i]);
                const auto found = install->find(name);
                const auto missing = found ? rct3::park::ground::add_path_images(&images, &*found, paths.styles[i], static_cast<u8>(i)) : std::expected<usize, std::string>(std::unexpected("not found"));
                if (!missing)
                    log.warning("{}: {}", name, missing.error());
                else if (*missing > 0)
                    log.warning("{}: {} ground pictures missing", name, *missing);
            }
            for (usize i = 0; i < queues.paintings.size(); ++i)
            {
                const std::string name = rct3::park::ground::queue_texture_file(queues.paintings[i].style);
                const auto found = install->find(name);
                const auto added = found ? rct3::park::ground::add_queue_image(&images, &*found, &queues.paintings[i], static_cast<u8>(i)) : std::expected<bool, std::string>(std::unexpected("not found"));
                if (!added)
                    log.warning("{}: {}", name, added.error());
                else if (!*added)
                    log.warning("{}: no ground picture", name);
            }
            // The arrows the path tool and stall placing lay on the ground, by their own names.
            for (const std::string_view arrow : { rct3::park::ground::kPathArrowPicture, rct3::park::ground::kStallArrowPicture })
            {
                const auto tool = install->find(rct3::park::ground::kPathToolFile);
                const auto added = tool ? rct3::park::ground::add_named_image(&images, &*tool, arrow, arrow) : std::expected<bool, std::string>(false);
                if (!added || !*added)
                    log.warning("{}: no {}", rct3::park::ground::kPathToolFile, arrow);
            }
            fit_texture_detail(&scene, &images);
            // Simple terrain textures: every land surface and cliff face one colour, the average of its picture.
            if (options->flag(config::game::GameOption::SimpleTerrain))
            {
                for (usize i = 0; i <= std::numeric_limits<u8>::max(); ++i)
                    for (const rct3::park::GroundPaint paint : { rct3::park::GroundPaint::Surface, rct3::park::GroundPaint::Cliff })
                        if (const auto found = images.find(rct3::park::ground::ground_key(paint, static_cast<u8>(i))); found != images.end())
                        {
                            const i32 halvings = ovl::texture::texture_halvings(0, found->second.width, found->second.height);
                            found->second = ovl::texture::halved(std::move(found->second), halvings);
                        }
            }
            if (scene.relief_maps)
                rct3::park::add_relief_maps(&images, kGroundRelief);
            auto textures = ui::upload_textures(device, &images, ovl::texture::MipAlpha::Averaged);
            if (!textures)
                return fail(textures.error());
            scene.ground_textures = std::move(*textures);
            constexpr std::array<std::byte, 4> kWhite { std::byte { 255 }, std::byte { 255 }, std::byte { 255 }, std::byte { 255 } };
            auto blank = device->create_texture({ 1, 1, render::TextureFormat::Rgba8, kWhite, "blank ground" });
            if (!blank)
                return fail(blank.error());
            scene.blank = *blank;
        }
        // The park's settings, for its fence, state, gate and guest mix below.
        const auto park_model = save::model::load_park(&*file, &index);

        // ── 4. Objects ──
        begin(ParkLoadStage::Objects);
        {
            if (const auto flow_file = install->find(rct3::park::water::kFlowFile))
            {
                // The water running down slides; without it they are drawn dry.
                if (auto flow = rct3::park::water::load_flow_picture(&*flow_file))
                {
                    const std::map<std::string, ovl::texture::RgbaImage, std::less<>> flow_picture { { std::string(rct3::park::water::kFlowPicture), *flow } };
                    if (auto uploaded = ui::upload_textures(device, &flow_picture))
                        scene.object_textures.merge(*uploaded);
                }
                else
                    logging::logger("park").warning("flowing water: {}", flow.error());
            }
            if (const auto falls_file = install->find(rct3::park::water::kJetFile))
            {
                // The jets' pictures; without them the jets are drawn as plain see-through water.
                std::map<std::string, ovl::texture::RgbaImage, std::less<>> pictures;
                for (const rct3::park::water::JetPicture& picture : rct3::park::water::kJetPictures)
                    for (const auto& [texture, key] : { std::pair { picture.texture, picture.key }, std::pair { picture.layer_texture, picture.layer_key } })
                    {
                        if (auto image = rct3::park::water::load_flow_picture(&*falls_file, texture))
                            pictures.emplace(key, std::move(*image));
                        else
                            logging::logger("park").warning("jets: {}", image.error());
                    }
                if (auto uploaded = ui::upload_textures(device, &pictures))
                    scene.object_textures.merge(*uploaded);
            }
            scene.modelled_plants = options->flag(config::game::GameOption::Trees3D);
            load_models(install, world->objects, scene.modelled_plants, &scene.models, &scene.pictures);
            scene.objects = std::move(world->objects);
            scene.own_objects = scene.objects.size();
            scene.bins = std::move(world->bins);
            scene.signs = std::move(world->signs);
            scene.adverts = saved && saved->adverts ? std::move(*saved->adverts) : std::move(world->adverts);
            if (saved)
            {
                scene.rides = std::move(saved->rides);
                scene.led_signs.hidden.insert(saved->no_queue_signs.begin(), saved->no_queue_signs.end());
                scene.broken_objects.insert(saved->broken_items.begin(), saved->broken_items.end());
            }
            else if (auto rides = save::model::load_rides(&*file, &index))
                scene.rides = std::move(*rides);
            else
                log.warning("rides: {}", save::to_string(rides.error()));
            if (saved && saved->shows)
                scene.shows = std::move(*saved->shows);
            else if (auto shows = save::model::load_shows(&*file, &index))
                scene.shows = std::move(*shows);
            else
                log.warning("shows: {}", save::to_string(shows.error()));
        }

        // ── 5. What the park builds ──
        {
            // What a park does not keep but builds when it loads: supports under raised paths and track, railings
            // along queues and fences round rides.
            std::vector<save::model::PlacedObject> built;
            const auto largest_id = [&] { return std::max(save::model::last_look_id(scene.objects), save::model::last_look_id(built)); };
            if (const auto found = install->find(std::format("{}.common.ovl", rct3::park::support::kSupportOverlay)))
            {
                if (const auto sets = rct3::park::support::load_support_sets(&*found))
                {
                    // Tops, caps and beams are fitted to the points they join, so their shapes are needed first.
                    std::vector<save::model::PlacedObject> sized;
                    const auto size = [&](const rct3::park::support::SupportPiece& piece) {
                        save::model::PlacedObject& o = sized.emplace_back();
                        o.symbol = piece.symbol;
                        o.overlay = std::string(rct3::park::support::kSupportOverlay);
                    };
                    for (const auto& [_, list] : *sets)
                    {
                        for (const rct3::park::support::SupportSet& set : list)
                        {
                            for (const auto& piece : { set.top, set.cap })
                            {
                                if (piece)
                                    size(*piece);
                            }
                            std::ranges::for_each(set.beams, size);
                        }
                    }
                    load_models(install, sized, false, &scene.models, &scene.pictures);
                    const auto started = std::chrono::steady_clock::now();
                    rct3::park::support::BuiltSupports columns = rct3::park::support::support_columns(scene.objects, &scene.models, world->paths, &scene.grid, &*sets, largest_id(), supports_passed(&scene));
                    log.info("supports built in {} us", std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - started).count());
                    for (usize i = 0; i < columns.pieces.size(); ++i)
                        scene.columns.emplace(columns.pieces[i].id, columns.of[i].tile);
                    built = std::move(columns.pieces);
                    scene.fitted = std::move(columns.fitted);
                    scene.footpaths.support_sets = *sets;
                }
                else
                    log.warning("supports: {}", sets.error());
            }
            const usize supports = built.size();
            rct3::park::QueueFences fences = rct3::park::queue_fences(world->paths, &scene.grid, largest_id());
            log.info("{} supports, {} queue railings", supports, fences.pieces.size());
            built.insert(built.end(), std::make_move_iterator(fences.pieces.begin()), std::make_move_iterator(fences.pieces.end()));
            scene.leans = std::move(fences.leans);
            // Kept by tile, so a queue railed again (another fence, or the tile taken up) hides these first.
            scene.footpaths.railings = std::move(fences.of_tile);
            std::unordered_map<u64, const rct3::park::object::ObjectModel*> object_models;
            for (const save::model::PlacedObject& o : scene.objects)
            {
                if (const auto found = scene.models.find(rct3::park::object::model_ref(&o)); found != scene.models.end())
                    object_models.emplace(o.id, &found->second);
            }
            usize ride_fences = 0;
            const auto model_of = [&](u64 object) {
                const auto found = object_models.find(object);
                return found != object_models.end() ? found->second : nullptr;
            };
            for (const save::model::Ride& ride : scene.rides.rides)
            {
                std::vector<save::model::PlacedObject> pieces = rct3::park::ride::ride_fences(&ride, model_of, largest_id());
                ride_fences += pieces.size();
                for (const save::model::PlacedObject& piece : pieces)
                    scene.ride_fence_pieces[ride.base.id].push_back(piece.id);
                built.insert(built.end(), std::make_move_iterator(pieces.begin()), std::make_move_iterator(pieces.end()));
            }
            log.info("{} ride fences", ride_fences);
            // shortcut: built again when land is bought, not when a path is laid across the park's edge; follow
            // paths too when they can be laid there.
            static const std::string kNoFence;
            rct3::park::BoundaryFence boundary = rct3::park::boundary_fence(park_model ? park_model->park.fence_symbol : kNoFence, park_model ? park_model->park.fence_overlay : kNoFence, &scene.grid, world->paths, largest_id());
            log.info("{} park fence panels", boundary.pieces.size());
            for (const save::model::PlacedObject& panel : boundary.pieces)
                scene.fence_panels.push_back(panel.id);
            const usize first_panel = built.size();
            built.insert(built.end(), std::make_move_iterator(boundary.pieces.begin()), std::make_move_iterator(boundary.pieces.end()));
            scene.leans.merge(boundary.leans);
            // The animal enclosures' fences: the park keeps only which tiles are in which.
            rct3::park::BoundaryFence enclosed = rct3::park::enclosure_fences(&scene.enclosures, &scene.grid, { }, largest_id()); // Gates once the tracks are known
            log.info("{} enclosure fence panels", enclosed.pieces.size());
            for (const save::model::PlacedObject& panel : enclosed.pieces)
                scene.enclosure_panels.push_back(panel.id);
            built.insert(built.end(), std::make_move_iterator(enclosed.pieces.begin()), std::make_move_iterator(enclosed.pieces.end()));
            scene.leans.merge(enclosed.leans);
            scene.stepped_panels = std::move(enclosed.stepped);
            scene.gates_stale = true;
            scene.pool_openings = pool_openings(&scene);
            for (save::model::PlacedObject& piece : rct3::park::pools::pool_objects(&scene.pools, rct3::park::kPoolOverlay, largest_id(), scene.pool_openings))
            {
                scene.pool_pieces.push_back(piece.id);
                built.push_back(std::move(piece));
            }
            load_models(install, built, false, &scene.models, &scene.pictures);
            // The park names only the fences, so their panels take the fences' own colours.
            for (usize i = first_panel; i < built.size(); ++i)
            {
                if (const auto found = scene.models.find(rct3::park::object::model_ref(&built[i])); found != scene.models.end())
                    built[i].colours = found->second.default_colours;
            }
            scene.objects.insert(scene.objects.end(), std::make_move_iterator(built.begin()), std::make_move_iterator(built.end()));
            (void)fence_wear_changed(&scene);
            add_ride_cars(device, &scene, install, save::model::RideIndex { 0 }, scene.rides.rides.size());
            log.info("{} ride cars, {} on arms, {} vertices{}", scene.cars.size(), scene.arm_cars.size(), scene.car_meshes.own.size(), scene.car_lamps ? ", some with lamps" : "");
            refresh_pavings(&scene);
            if (options->flag(config::game::GameOption::OffMapTrees))
            {
                scene.off_map_stream = random::stream(seed, random::RandomStream::Scenery);
                // The park's own list where it has one; grown round its trees where not.
                const rct3::park::LandRings land = rct3::park::land_rings(&scene.grid, &scene.footpaths.water);
                std::vector<save::model::PlacedObject> trees = world->skirt_trees.empty() ? rct3::park::off_map_trees(scene.objects, 0, &scene.models, &scene.grid, &land, &*scene.off_map_stream) : rct3::park::listed_off_map_trees(world->skirt_trees, scene.objects, &scene.models, &scene.grid, &land);
                log.info("{} trees beyond the edge", trees.size());
                scene.objects.insert(scene.objects.end(), std::make_move_iterator(trees.begin()), std::make_move_iterator(trees.end()));
            }
        }

        // ── 6. Scene: ground redraw, effects, music, pipelines, chrome, sky ──
        begin(ParkLoadStage::Scene);
        {
            // The ground was drawn before the fences, walls and track were known; drawn again if one parts two paths
            // or track, a ride or a stall lies under the ground.
            scene.footpaths.walls = rct3::park::edge_walls(scene.objects, &scene.models, &scene.grid);
            scene.footpaths.pavings_stale = scene.footpaths.pavings_stale || !rct3::park::track::buried_hollows(scene.objects, &scene.models, &scene.grid).empty() || std::ranges::any_of(scene.footpaths.paths, [&](const save::model::PathTile& p) {
                                                return !p.elevation && std::ranges::any_of(rct3::park::kSides, [&](rct3::park::Side side) {
                                                    const auto edge = rct3::park::path::edge_height(&p, &scene.grid, side);
                                                    return edge && rct3::park::walled(&scene.footpaths.walls, { p.col, p.row }, side, *edge);
                                                });
                                            });
            scene.blend_band = options->get(config::game::GameOption::DetailBlendBand);
            scene.level_scales = level_scales(options);
            place_objects(&scene);
            std::ranges::transform(scene.places.transforms, std::back_inserter(scene.anchors), [](const glm::mat4& m) { return glm::vec3(m[3]); });
            scene.lamps = rct3::park::object::object_lamps(scene.objects, &scene.models, &scene.grid, &scene.fitted, scene.places.transforms, scene.places.models);
            log.info("{} lamps", scene.lamps.size());
            load_park_particles(device, &scene.particles, &install->root(), random::stream(seed, random::RandomStream::Particles));
            load_park_rain(device, &scene.rain, install);
            // The tunes are the music files the install has, by name.
            std::error_code missing;
            for (const auto& file : std::filesystem::directory_iterator(install->root() / "Music", missing))
                if (strings::equals_ignoring_case(file.path().extension().string(), ".wma"))
                    scene.tunes.push_back(file.path().stem().u16string());
            // Listed style by style, as the music folder's list of styles gives them.
            const auto genre_list = install->root() / "Music" / "MusicGenre.txt";
            const auto styles = config::read_text_file(&genre_list);
            scene.tune_labels = audio::order_by_style(&scene.tunes, styles && *styles ? **styles : std::string { });
            load_park_fireworks(device, &scene, &*file, saved && saved->displays ? std::optional<std::span<const particles::Display>>(*saved->displays) : std::nullopt);
            scene.recorder.flights = saved && saved->flights ? *saved->flights : rct3::park::flights_in(&*file);
            show_park_particles(&scene.particles, rct3::park::object::object_effects(scene.objects, &scene.models, &scene.grid, &scene.fitted, scene.places.transforms, scene.places.models));
            const render::VertexLayout crossing_layout { sizeof(CrossingVertex), kCrossingAttributes };
            for (auto [pipeline, desc] : { std::pair { &scene.object_pipeline, render::PipelineDesc { .shader = render::Shader::Lit, .layout = ground_layout, .label = "objects" } }, std::pair { &scene.cutout_pipeline, render::PipelineDesc { .shader = render::Shader::LitCutout, .layout = ground_layout, .label = "object cut-outs" } },
                                           std::pair { &scene.see_through_pipeline, render::PipelineDesc { .shader = render::Shader::Lit, .layout = ground_layout, .blend = render::BlendMode::Alpha, .depth_write = false, .label = "see-through objects" } }, std::pair { &scene.crossing_pipeline, render::PipelineDesc { .shader = render::Shader::LitCrossing, .layout = crossing_layout, .label = "crossing objects" } },
                                           std::pair { &scene.crossing_cutout_pipeline, render::PipelineDesc { .shader = render::Shader::LitCrossingCutout, .layout = crossing_layout, .label = "crossing object cut-outs" } }, std::pair { &scene.crossing_see_through_pipeline, render::PipelineDesc { .shader = render::Shader::LitCrossing, .layout = crossing_layout, .blend = render::BlendMode::Alpha, .depth_write = false, .label = "crossing see-through objects" } },
                                           std::pair { &scene.depth_only_pipeline, render::PipelineDesc { .shader = render::Shader::Lit, .layout = ground_layout, .colour_write = false, .label = "depth-only objects" } }, std::pair { &scene.crossing_depth_only_pipeline, render::PipelineDesc { .shader = render::Shader::LitCrossing, .layout = crossing_layout, .colour_write = false, .label = "crossing depth-only objects" } },
                                           std::pair { &scene.chrome_pipeline, render::PipelineDesc { .shader = render::Shader::LitChrome, .layout = ground_layout, .label = "chrome objects" } }, std::pair { &scene.crossing_chrome_pipeline, render::PipelineDesc { .shader = render::Shader::LitCrossingChrome, .layout = crossing_layout, .label = "crossing chrome objects" } },
                                           std::pair { &scene.jet_pipeline, render::PipelineDesc { .shader = render::Shader::LitLayerAdded, .layout = ground_layout, .blend = render::BlendMode::Alpha, .depth_write = false, .label = "jets" } } })
            {
                auto made = device->create_pipeline(desc);
                if (!made)
                    return fail(made.error());
                *pipeline = *made;
                // The models' front faces wind as the device's do (seen in the park: culling the other way turned
                // slides inside out).
                desc.cull = render::CullMode::Back;
                auto front = device->create_pipeline(desc);
                if (!front)
                    return fail(front.error());
                scene.front_only[made->id] = *front;
            }
            // The surroundings chrome parts mirror, from the install's picture for chrome; without it they draw white.
            if (const auto main = install->find(ui::game_skins::kMainOverlay))
            {
                if (auto overlay = ovl::Overlay::load(&*main))
                {
                    const ovl::texture::TexturePixels pixels = ovl::texture::TexturePixels::index(&*overlay);
                    std::map<std::string, ovl::texture::RgbaImage, std::less<>> chrome;
                    for (const auto part : { core::maybe(&overlay->common()), overlay->unique() })
                    {
                        if (!part)
                            continue;
                        for (const ovl::texture::TextureItem& item : ovl::texture::read_textures(&*overlay, &*part))
                            if (auto image = item.texture && item.name == "EnvMapChrome" ? pixels.first_frame(&*item.texture) : std::nullopt)
                                chrome.insert_or_assign(std::string(rct3::park::object::kChromePicture), std::move(*image));
                    }
                    if (auto uploaded = ui::upload_textures(device, &chrome))
                        scene.object_textures.merge(*uploaded);
                }
            }
            profiling::section("ObjectBuffers", [&] {
                const rct3::park::object::LevelPlan shown { };
                gather_object_inputs(&scene);
                if (auto built = build_objects(&scene, rct3::park::eye(&scene.camera), &shown, 0, scene.blend_band, &scene.level_scales, scene.show_supports, &scene.broken_panels, &scene.damaged_panels, &scene.stepped_panels))
                    show_objects(device, &scene, std::move(*built));
            });
            if (auto sky = load_sky(device, install, options, rct3::park::background_theme(world->sky_background), &scene); !sky)
                return fail(sky.error());
        }

        // ── 7. Park state ──
        {
            const auto& model = park_model;
            scene.park = simulation::park::park_state(model ? &*model : nullptr, &*world);
            scene.build = start_build_menus(install, model ? &model->content : nullptr);
            if (model)
            {
                scene.park_model = *model;
                scene.build.animals = { .adults = model->park.allow_adult_animals, .young = model->park.allow_baby_animals, .rescued = model->park.rescued_animals };
            }
            if (saved && saved->goals)
                scene.park_model.objectives = std::move(saved->goals->objectives);
            if (saved)
            {
                const parkfile::SavedProgress& p = saved->progress;
                scene.park.cash = p.cash;
                scene.park.loan = p.loan;
                scene.park.rating = p.rating;
                scene.park.rating_parts = p.rating_parts;
                scene.park.time = p.time;
                scene.park.zero_time = p.zero_time;
                scene.park.date = p.date;
                scene.park.weather = p.weather;
                scene.park.forecast = p.forecast;
                scene.park.temperature = p.temperature;
                scene.park.climate = p.climate;
                scene.park.weather_hold = p.weather_hold;
                scene.park.wind = p.wind;
                scene.park.wind_change = p.wind_change;
                scene.park.cheats_used = saved->cheats_used;
                scene.park_model.finance.max_loan = p.max_loan;
                scene.park_model.finance.interest_rate_percent = p.interest_rate_percent;
                if (!p.ledger.empty())
                    scene.park_model.finance.ledger.assign(p.ledger.begin(), p.ledger.begin() + static_cast<std::ptrdiff_t>(std::min(p.ledger.size(), save::model::kKeptMonths)));
                scene.ledger_month = p.ledger_month;
                if (p.cumulative)
                    scene.park_model.finance.cumulative = p.cumulative;
                save::model::Finance& m = scene.park_model.finance;
                m.cash_less_loan = p.cash_less_loan;
                m.company_value = p.company_value;
                m.expenditure = p.expenditure;
                m.income = p.income;
                m.park_value = p.park_value;
                m.share_price = p.share_price;
                m.weekly_profit = p.weekly_profit;
                save::model::Park& g = scene.park_model.park;
                g.park_rating = p.park_rating;
                g.guests_in_park = p.guests_in_park;
                g.adults_in_park = p.adults_in_park;
                g.teenagers_in_park = p.teenagers_in_park;
                g.children_in_park = p.children_in_park;
                g.guest_intake = p.guest_intake;
                g.publicity_level = p.publicity_level;
                scene.park_model.campaigns = saved->campaigns;
                if (const auto& standing = saved->standing)
                {
                    scene.park_model.awards = standing->awards;
                    scene.park.messages = { .list = { standing->messages.begin(), standing->messages.end() }, .last_serial = standing->last_serial };
                    scene.park_model.finance.entrance_fee = standing->entrance_fee;
                    scene.park.rating_bonus = standing->rating_bonus;
                }
                // The simulation counts its totals again from nought.
                scene.week_began = { .intake = -p.week_intake, .income = -p.week_income, .cash = p.week_cash };
            }
            else
                scene.week_began.cash = scene.park.cash.value_or(units::Money { }).value;
            scene.park.publicity = simulation::park::own_publicity(&scene.park_model.park.publicity_level, scene.park_model.campaigns);
            // Research goes on from where the save left it, with what it has invented since the original park.
            scene.research = saved && saved->research ? *saved->research : simulation::start_research(&scene.park_model.research);
            for (const u64 id : scene.research.invented)
                simulation::mark_invented(&scene.park_model.content, scene.shows, id);
            if (model && !scene.research.invented.empty())
                scene.build.offer = rct3::park::BuildOffer(&scene.park_model.content);
        }

        // ── 8. UI layout ──
        {
            // Under everything else, as part of the park.
            scene.desktop->root().add<ui::widgets::WorldLabels>(std::string(kHeightsName)).stays_behind = true;
            scene.desktop->root().add<ui::widgets::MoneyFloaters>(std::string(kMoneyName)).stays_behind = true;
            // Behind the bar, which it hangs from.
            // Under the bar, even while it is dragged.
            scene.desktop->root().add<ui::screens::park_view::MessageDrawer>(std::string(kMessagesName), skins::message_drawer_style(palette), *ui::screens::park_view::build_message_drawer(scene.layout, strings), strings).stays_behind = true;
            if (const auto built = build_park_layout_parts(&scene, palette, strings, interface_actions, { }); !built)
                return std::unexpected(built.error());
            auto paths = ui::screens::build::read_build_panel(scene.layout, ui::screens::build::kFootpathPanelPart);
            if (!paths)
                return std::unexpected(std::format("layout: {}", paths.error()));
            scene.desktop->root().add<ui::screens::build::FootpathPanel>(std::string(kFootpathPanelName), skins::footpath_panel_style(palette, scene.tool_row_edge, std::move(*paths)), strings);
        }

        // ── 9. People and simulation ──
        scene.attractions = rct3::park::attraction_objects(&scene.rides, scene.objects);
        for (usize k = 0; k < scene.objects.size(); ++k)
            animate_scenery(device, &scene, save::model::PlacedObjectIndex { k });
        start_simulation(device, &scene, install, &*file, &index, &saved, &*world, &park_model, strings, seed, ratings, bird_rates, crashes, balloons, moods);
        scene.fences_stale = !fence_crossings(&scene).empty(); // The safari tracks' courses are known now

        // ── 10. Tutorial, map and summary ──
        {
            auto tutorial = save::model::load_tutorial(&*file);
            if (!tutorial)
                log.warning("tutorial: {}", save::to_string(tutorial.error()));
            else if (*tutorial)
            {
                const auto guide_style = skins::tutorial_guide_style(palette);
                // The interface's layout was checked when the program started.
                if (auto held = ui::screens::tutorial::build_tutorial_guide(layout, palette))
                    scene.desktop->root().add<ui::screens::tutorial::TutorialGuide>(std::string(kGuideName), &guide_style, std::move(*held), strings, std::move(**tutorial));
            }
            scene.desktop->tooltip_style = skins::tooltip_style(palette);
            scene.map = park_map(&scene.grid, world->paths, &world->water, scene.objects, &scene.models, &scene.fitted, &scene.attractions, &scene.rides, &images, install);
            log.info("{}: {} by {} tiles", path->filename().string(), scene.grid.width, scene.grid.height);
            const auto drawn = std::ranges::count_if(scene.levels.steady, [](i8 l) { return l != rct3::park::object::kNotDrawn; }) + std::ranges::count_if(scene.levels.finer, [](i8 l) { return l != rct3::park::object::kNotDrawn; });
            const auto modelled = std::ranges::count_if(scene.objects, [&](const save::model::PlacedObject& o) { return !o.hidden && scene.models.contains(rct3::park::object::model_key(&o)); });
            const auto shown = std::ranges::count_if(scene.objects, [](const save::model::PlacedObject& o) { return !o.hidden; });
            log.info("{} objects in view, {} without a model, {} models, {} pictures", drawn, shown - modelled, scene.models.size(), scene.object_textures.size());
            watch_supports(&scene);
        }
        if (reads)
        {
            const save::LeftOut left = save::left_out(&*file, &*reads);
            for (const save::LeftOutClass& c : left.classes)
            {
                std::string fields;
                for (const std::string& f : c.fields)
                    fields += std::format("{}{}", fields.empty() ? "" : ", ", f);
                log.info("not carried over from {} ({} objects{}): {}", c.name, c.objects, c.untouched ? ", none of it read" : "", fields);
            }
            for (const save::LeftOnPurpose& p : left.on_purpose)
            {
                std::string fields;
                for (const std::string& f : p.fields)
                    fields += std::format("{}{}", fields.empty() ? "" : ", ", f);
                log.info("{} from {}: {}", p.kind == save::SkipKind::Rebuilt ? "rebuilt on load" : "not needed", p.name, fields);
            }
            scene.left_out = save::left_out_groups(&left.classes);
        }
        return scene;
    }

    void destroy_park_scene(render::Device* device, ParkScene* scene)
    {
        finish_builds(scene);
        destroy_park_water(device, &scene->water);
        destroy_park_waterfalls(device, &scene->waterfalls);
        destroy_led_signs(device, &scene->led_signs);
        destroy_advert_boards(device, &scene->advert_boards);
        destroy_picture_browsing(device, &scene->picture_browsing);
        destroy_park_glow(device, &scene->glow);
        destroy_park_lens(device, &scene->lens);
        if (scene->small_world)
            device->destroy_texture(scene->small_world);
        if (scene->upscaled_world)
            device->destroy_texture(scene->upscaled_world);
        destroy_park_particles(device, &scene->particles);
        destroy_park_fireworks(device, &scene->fireworks);
        destroy_park_rain(device, &scene->rain);
        destroy_park_occlusion(device, &scene->occlusion);
        destroy_save_browser(device, &scene->saves);
        destroy_save_browser(device, &scene->structures.browser);
        for (const GroundChunk& chunk : scene->ground_chunks)
        {
            for (const render::BufferHandle b : { chunk.vertices, chunk.indices })
            {
                if (b)
                    device->destroy_buffer(b);
            }
        }
        for (const ObjectChunk& chunk : scene->object_chunks)
            for (const ShownObjects* shown : { &chunk.steady, &chunk.finer, &chunk.coarser })
                for (const render::BufferHandle b : { shown->vertices, shown->indices })
                    if (b)
                        device->destroy_buffer(b);
        for (const render::PipelineHandle p : { scene->ground_pipeline, scene->ground_depth_pipeline, scene->ground_faded_pipeline, scene->object_pipeline, scene->cutout_pipeline, scene->see_through_pipeline, scene->crossing_pipeline, scene->crossing_cutout_pipeline, scene->crossing_see_through_pipeline, scene->depth_only_pipeline, scene->crossing_depth_only_pipeline, scene->chrome_pipeline, scene->crossing_chrome_pipeline, scene->jet_pipeline, scene->sky_pipeline })
        {
            if (p)
                device->destroy_pipeline(p);
        }
        for (const auto& [_, p] : scene->front_only)
            device->destroy_pipeline(p);
        scene->front_only.clear();
        destroy_park_map(device, &scene->map);
        drop_view_lines(device, scene);
        ui::destroy_textures(device, &scene->ground_textures);
        ui::destroy_textures(device, &scene->object_textures);
        ui::destroy_textures(device, &scene->people_textures);
        ui::destroy_textures(device, &scene->drawn_animals.textures);
        ui::destroy_textures(device, &scene->drawn_birds.textures);
        ui::destroy_textures(device, &scene->sky_textures);
        for (const render::TextureHandle t : { scene->blank, scene->variation })
        {
            if (t)
                device->destroy_texture(t);
        }
        if (scene->view_target)
            device->destroy_texture(scene->view_target);
        if (scene->placing.preview_target)
            device->destroy_texture(scene->placing.preview_target);
        if (scene->photo_target)
            device->destroy_texture(scene->photo_target);
        for (const render::TextureHandle t : { scene->shadow_drawings[0].still, scene->shadow_drawings[1].still, scene->shadow_map, scene->shadow_map_before, scene->shadow_views, scene->lamp_texture })
        {
            if (t)
                device->destroy_texture(t);
        }
        *scene = { };
    }

} // namespace rct3::scene::park
