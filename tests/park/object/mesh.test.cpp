// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/object/mesh.hpp"

#include "core/empty.hpp"
#include "core/types.hpp"
#include "park/flexi_colours.hpp"
#include "park/ground/textures.hpp"
#include "park/item_category.hpp"

#include <algorithm>
#include <cstdint>
#include <doctest/doctest.h>
#include <utility>

using namespace rct3;
using namespace rct3::park;
using namespace rct3::park::object;

namespace
{
    save::model::TerrainGrid flat()
    {
        save::model::TerrainGrid g;
        g.width = 2;
        g.height = 1;
        g.tile_size_x = 4;
        g.tile_size_z = 4;
        g.cells.resize(2);
        return g;
    }

    ModelPart triangle(std::string texture, PartBlend blend)
    {
        ModelPart p;
        p.texture = std::move(texture);
        p.blend = blend;
        p.vertices = { { { 0, 0, 0 }, { 0, 1, 0 }, { 0, 0 } }, { { 0, 1, 0 }, { 0, 1, 0 }, { 0, 1 } }, { { 0, 0, 1 }, { 0, 1, 0 }, { 1, 0 } } };
        p.indices = { 0, 1, 2 };
        return p;
    }

    save::model::PlacedObject placed_object(std::string symbol, i32 col)
    {
        save::model::PlacedObject o;
        o.id = 1;
        o.owner_ref = 1;
        o.symbol = std::move(symbol);
        o.overlay = "Things/Things";
        o.col = col;
        o.base_height = 0;
        return o;
    }
} // namespace

TEST_CASE("objects are placed and batched by blending, then picture")
{
    ObjectModels models;
    ObjectModel tree;
    tree.levels = { { 100, { triangle("leaves", PartBlend::Cutout), triangle("bark", PartBlend::Opaque) }, { } } };
    ObjectModel glass;
    glass.levels = { { 100, { triangle("glass", PartBlend::Blended), triangle("bark", PartBlend::Opaque) }, { } } };
    models.emplace("Things/Things|Tree", tree);
    models.emplace("Things/Things|Glass", glass);

    save::model::PlacedObject hidden = placed_object("Tree", 0);
    hidden.hidden = true;
    const std::vector<save::model::PlacedObject> objects { placed_object("Tree", 0), placed_object("Glass", 1), placed_object("Rock", 1), hidden };
    const auto terrain_grid = flat();
    const ObjectMesh m = object_mesh(objects, &models, &terrain_grid);
    CHECK(m.drawn == 2);
    CHECK(m.missing == 1);

    REQUIRE(m.batches.size() == 3);
    CHECK(m.batches[0].blend == PartBlend::Opaque);
    CHECK(m.batches[0].texture == "bark");
    CHECK(m.batches[0].count == 6);
    CHECK(m.batches[1].blend == PartBlend::Cutout);
    CHECK(m.batches[2].blend == PartBlend::Blended);
    CHECK(m.batches[2].first == 9);
    CHECK(m.indices.size() == 12);
    CHECK(m.vertices.size() == 12);

    // The tree's bark stands on the middle of tile 0, the glass's bark on tile 1.
    const GroundVertex& first = m.vertices[m.indices[m.batches[0].first]];
    CHECK(first.position == glm::vec3(2, 0, 2));
    const GroundVertex& second = m.vertices[m.indices[m.batches[0].first + 3]];
    CHECK(second.position == glm::vec3(6, 0, 2));
    // Facing as the model's normal turned with the object, keeping the picture's coordinates.
    CHECK(first.colour == glm::vec4(1.0f));
    CHECK(glm::length(first.normal) == doctest::Approx(1));
    CHECK(m.vertices[m.indices[1]].uv == glm::vec2(0, 1));
}

TEST_CASE("a model is kept by its overlay and symbol")
{
    const auto tree = placed_object("Tree", 0);
    CHECK(model_key(&tree) == "Things/Things|Tree");
    // Found by its parts as by the joined key, among keys that share its start or sort right beside it.
    ObjectModels models;
    for (const char* key : { "Things/Things|Tre", "Things/Things|Tree", "Things/Things|Tree2", "Things/Things|Tref", "Things/Thing|Tree", "Things/Things0|Tree" })
        models.emplace(key, ObjectModel { });
    for (const char* symbol : { "Tree", "Tre", "Tree2", "Tref", "Tr", "Treee" })
    {
        const auto placed = placed_object(symbol, 0);
        CHECK(models.find(model_ref(&placed)) == models.find(model_key(&placed)));
    }
}

TEST_CASE("objects in other colours get their own batches and paintings")
{
    ModelPart wall = triangle("bricks", PartBlend::Opaque);
    wall.slots = 0b001;
    ObjectModels models;
    ObjectModel model;
    model.levels = { { 100, { wall }, { } } };
    models.emplace("Things/Things|Wall", model);

    save::model::PlacedObject grey = placed_object("Wall", 0);
    grey.colours = { 1, 27, 4 };
    save::model::PlacedObject same = placed_object("Wall", 1);
    same.colours = { 1, 5, 9 }; // Only slot 0 is used, so this paints alike
    save::model::PlacedObject red = placed_object("Wall", 1);
    red.colours = { 27, 27, 1 };
    red.id = 2;
    save::model::PlacedObject custom = placed_object("Wall", 1);
    custom.id = 3;
    const std::vector<save::model::PlacedObject> objects { grey, same, red, custom };
    const ColourOverrides overrides { { 3, { Rgb { 0x12, 0x34, 0x56 }, Rgb { 1, 1, 1 }, Rgb { } } } };
    const auto terrain_grid = flat();
    const ObjectMesh m = object_mesh(objects, &models, &terrain_grid, { }, &overrides);
    // Grey is colour 1, red colour 27; batches come in name order.
    REQUIRE(m.batches.size() == 3);
    CHECK(m.batches[0].texture == "bricks#123456#000000#000000");
    CHECK(m.batches[0].colours == FlexiColours { Rgb { 0x12, 0x34, 0x56 }, Rgb { }, Rgb { } });
    CHECK(m.batches[1].texture == painted_name("bricks", 0b001, flexi_colours({ 1, 0, 0 })));
    CHECK(m.batches[1].picture == "bricks");
    CHECK(m.batches[1].count == 6);
    CHECK(m.batches[2].texture == painted_name("bricks", 0b001, flexi_colours({ 27, 0, 0 })));

    PaletteImage picture;
    picture.width = 1;
    picture.height = 1;
    picture.indices = { 1 + kFlexiFullShade };
    picture.slots = 0b001;
    ModelPictures pictures;
    pictures.emplace("bricks", picture);
    const auto painted = paint_batches(m.batches, &pictures);
    REQUIRE(painted.size() == 3);
    const Rgb want = flexi_colour(27);
    CHECK(painted.at(m.batches[2].texture).pixels == std::vector<u8> { want.r, want.g, want.b, 255 });
    CHECK(painted.at(m.batches[0].texture).pixels == std::vector<u8> { 0x12, 0x34, 0x56, 255 });
}

namespace
{
    /// A finely modelled item up to 10 units away, a coarse one up to 50, and a billboard up to 200.
    ObjectModel three_levels()
    {
        ObjectModel m;
        Billboard board;
        board.texture = "flat";
        board.width = 2;
        board.height = 3;
        board.uv_min = { 0.25f, 0.0f };
        board.uv_max = { 0.75f, 1.0f };
        m.levels = { { 10, { triangle("fine", PartBlend::Opaque) }, { } }, { 50, { triangle("coarse", PartBlend::Opaque) }, { } }, { 200, { }, board } };
        return m;
    }
} // namespace

TEST_CASE("a level is the first that reaches as far as the viewer")
{
    const ObjectModel m = three_levels();
    CHECK(level_at(&m, 0) == 0u);
    CHECK(level_at(&m, 10) == 0u);
    CHECK(level_at(&m, 11) == 1u);
    CHECK(level_at(&m, 199) == 2u);
    CHECK_FALSE(level_at(&m, 201));
    CHECK(level_at(&m, 15, { .detail = 2, .distance = 2 }) == 0u);
}

TEST_CASE("detail stretches the finer levels and draw distance the last, which bounds them all")
{
    const ObjectModel m = three_levels(); // Levels reach 10, 50 and 200
    CHECK(level_at(&m, 15, { .detail = 2 }) == 0u);
    CHECK(level_at(&m, 250, { .detail = 2 }) == std::nullopt);
    CHECK(level_at(&m, 250, { .distance = 1.5f }) == 2u);
    CHECK(level_at(&m, 15, { .distance = 1.5f }) == 1u);
    // Finer levels never reach past where the item stops being drawn.
    CHECK(level_reach(&m, 1, { .detail = 3, .distance = 0.5f }) == doctest::Approx(100));
    CHECK(level_at(&m, 120, { .detail = 3, .distance = 0.5f }) == std::nullopt);
    CHECK(level_at(&m, 5, { .detail = 0 }) == 2u);
}

TEST_CASE("past the imposter distance walls and fences take their last level, other items as before")
{
    ObjectModel m = three_levels(); // Levels reach 10, 50 and 200
    m.category = std::to_underlying(rct3::park::ItemCategory::Wall);
    CHECK(level_at(&m, 30, { .walls_coarse_beyond = 20 }) == 2u);
    CHECK(level_at(&m, 5, { .walls_coarse_beyond = 20 }) == 0u);
    CHECK(level_at(&m, 5, { .walls_coarse_beyond = 0 }) == 2u);
    CHECK(level_at(&m, 30, { .walls_coarse_beyond = 1500 }) == 1u);
    CHECK_FALSE(level_at(&m, 250, { .walls_coarse_beyond = 20 }));
    m.category = std::to_underlying(rct3::park::ItemCategory::SmallScenery);
    CHECK(level_at(&m, 30, { .walls_coarse_beyond = 20 }) == 1u);
}

TEST_CASE("each item counts as one kind for its detail and draw distance")
{
    CHECK(detail_kind(static_cast<u32>(ItemCategory::Tree)) == DetailKind::Vegetation);
    CHECK(detail_kind(static_cast<u32>(ItemCategory::Fence)) == DetailKind::Fences);
    CHECK(detail_kind(static_cast<u32>(ItemCategory::Bench)) == DetailKind::Paths);
    CHECK(detail_kind(14) == DetailKind::Supports);
    CHECK(detail_kind(static_cast<u32>(ItemCategory::RideExit)) == DetailKind::Rides);
    CHECK(detail_kind(static_cast<u32>(ItemCategory::SmallScenery)) == DetailKind::Scenery);
}

TEST_CASE("objects are drawn at the level their distance calls for")
{
    ObjectModels models;
    models.emplace("Things/Things|Tree", three_levels());
    save::model::PlacedObject near = placed_object("Tree", 0);
    save::model::PlacedObject hidden = placed_object("Tree", 0);
    hidden.hidden = true;
    const std::vector<save::model::PlacedObject> objects { near, placed_object("Rock", 0), hidden };
    const auto terrain_grid = flat();
    const std::vector<glm::vec3> anchors = object_anchors(objects, &models, &terrain_grid);
    REQUIRE(anchors.size() == 3);
    CHECK(anchors[0] == glm::vec3(2, 0, 2));

    CHECK(object_levels(objects, &models, anchors, { 2, 5, 2 }) == ObjectLevels { 0, kNotDrawn, kNotDrawn });
    CHECK(object_levels(objects, &models, anchors, { 2, 0, 32 }) == ObjectLevels { 1, kNotDrawn, kNotDrawn });
    CHECK(object_levels(objects, &models, anchors, { 2, 0, 102 }) == ObjectLevels { 2, kNotDrawn, kNotDrawn });
    CHECK(object_levels(objects, &models, anchors, { 2, 0, 502 }) == ObjectLevels { kNotDrawn, kNotDrawn, kNotDrawn });

    const auto grid = flat();
    const ObjectMesh coarse = object_mesh(objects, &models, &grid, ObjectLevels { 1, kNotDrawn, kNotDrawn });
    REQUIRE(coarse.batches.size() == 1);
    CHECK(coarse.batches[0].texture == "coarse");
    CHECK(object_mesh(objects, &models, &grid, ObjectLevels { 2, kNotDrawn, kNotDrawn }).indices.empty());
    CHECK(object_mesh(objects, &models, &grid).batches[0].texture == "fine");
}

TEST_CASE("billboards stand on their anchor facing the viewer")
{
    ObjectModels models;
    models.emplace("Things/Things|Tree", three_levels());
    const std::vector<save::model::PlacedObject> objects { placed_object("Tree", 0) };
    const std::vector<glm::vec3> anchors { { 2, 1, 2 } };
    const ObjectMesh m = billboard_mesh(objects, &models, anchors, ObjectLevels { 2 }, { 2, 1, 100 });
    REQUIRE(m.batches.size() == 1);
    CHECK(m.batches[0].blend == PartBlend::Cutout);
    CHECK(m.batches[0].texture == "flat");
    CHECK(m.drawn == 1);
    REQUIRE(m.vertices.size() == 4);
    REQUIRE(m.indices.size() == 6);
    // Seen from +Z the quad spans X, two wide and three tall, the top at the picture's top.
    f32 low = 1e9f, high = -1e9f;
    for (const GroundVertex& v : m.vertices)
    {
        CHECK(v.position.z == doctest::Approx(2));
        low = std::min(low, v.position.x);
        high = std::max(high, v.position.x);
        CHECK((v.position.y == doctest::Approx(1) || v.position.y == doctest::Approx(4)));
        CHECK((v.uv.y == 0.0f) == (v.position.y == doctest::Approx(4)));
    }
    CHECK(low == doctest::Approx(1));
    CHECK(high == doctest::Approx(3));
    CHECK(billboard_mesh(objects, &models, anchors, ObjectLevels { 1 }, { 2, 1, 100 }).vertices.empty());
}

TEST_CASE("gathered billboards turn again to each new viewer")
{
    ObjectModels models;
    models.emplace("Things/Things|Tree", three_levels());
    const std::vector<save::model::PlacedObject> objects { placed_object("Tree", 0), placed_object("Tree", 1) };
    const std::vector<glm::vec3> anchors { { 2, 1, 2 }, { 8, 0, 2 } };
    Billboards boards = gather_billboards(objects, &models, anchors, ObjectLevels { 2, 2 });
    REQUIRE(boards.stands.size() == 2);
    CHECK(boards.mesh.drawn == 2);
    for (const glm::vec3 eye : { glm::vec3(2, 1, 100), glm::vec3(100, 1, 2) })
    {
        face_billboards(&boards, eye);
        const ObjectMesh once = billboard_mesh(objects, &models, anchors, ObjectLevels { 2, 2 }, eye);
        REQUIRE(once.vertices.size() == boards.mesh.vertices.size());
        for (usize i = 0; i < once.vertices.size(); ++i)
        {
            CHECK(boards.mesh.vertices[i].position.x == doctest::Approx(once.vertices[i].position.x));
            CHECK(boards.mesh.vertices[i].position.z == doctest::Approx(once.vertices[i].position.z));
        }
    }
    // Seen from +X the first board spans Z instead.
    CHECK(boards.mesh.vertices[0].position.x == doctest::Approx(2));
}

TEST_CASE("a leaning object's points rise with their distance from its anchor")
{
    ObjectModels models;
    ObjectModel panel;
    panel.levels = { { 100, { triangle("rail", PartBlend::Opaque) }, { } } };
    models.emplace("Things/Things|Rail", panel);
    const std::vector<save::model::PlacedObject> objects { placed_object("Rail", 0) };
    const Leans leans { { 1, glm::vec2(0.25f, 0.5f) } };
    const auto terrain_grid = flat();
    const ObjectMesh m = object_mesh(objects, &models, &terrain_grid, { }, &core::kEmpty<ColourOverrides>, &leans);
    REQUIRE(m.vertices.size() == 3);
    const glm::vec3 anchor = m.vertices[0].position;
    for (const GroundVertex& v : m.vertices)
    {
        const f32 level = v.position.y - 0.25f * (v.position.x - anchor.x) - 0.5f * (v.position.z - anchor.z);
        CHECK((level == doctest::Approx(0.0f) || level == doctest::Approx(1.0f)));
    }
    CHECK(m.vertices[2].position.y == doctest::Approx(0.5f * (m.vertices[2].position.z - anchor.z)));
    CHECK(m.vertices[2].position.y != doctest::Approx(0.0f));
    CHECK(m.vertices[1].position.y == doctest::Approx(1.0f)); // Straight above the anchor: not moved
}

TEST_CASE("objects near the edge of a level are drawn at both levels, crossing over through a band")
{
    ObjectModels models;
    models.emplace("Things/Things|Tree", three_levels()); // Levels reach 10, 50 and 200
    const std::vector<save::model::PlacedObject> objects { placed_object("Tree", 0) };
    const auto terrain_grid = flat();
    const std::vector<glm::vec3> anchors = object_anchors(objects, &models, &terrain_grid);
    const auto plan = [&](f32 distance) { return plan_levels(objects, &models, anchors, anchors[0] + glm::vec3(0, 0, distance), 0.2f); };

    CHECK(plan(5).steady == ObjectLevels { 0 });
    CHECK(plan(5).finer == ObjectLevels { kNotDrawn });
    // In the band before the first level's edge, and just past it: both levels, crossing from 8 to 10.
    for (const f32 d : { 9.0f, 10.5f })
    {
        const LevelPlan p = plan(d);
        CHECK(p.steady == ObjectLevels { kNotDrawn });
        CHECK(p.finer == ObjectLevels { 0 });
        CHECK(p.coarser == ObjectLevels { 1 });
        CHECK(p.bands[0] == glm::vec2(8, 10));
    }
    CHECK(plan(20).steady == ObjectLevels { 1 });
    // Past the last level it crosses into nothing, then is not drawn at all.
    CHECK(plan(210).finer == ObjectLevels { 2 });
    CHECK(plan(210).coarser == ObjectLevels { kNotDrawn });
    CHECK(plan(300).steady == ObjectLevels { kNotDrawn });
    CHECK(plan(300).finer == ObjectLevels { kNotDrawn });
    // Each kind's own scales: a tree's are the vegetation ones.
    LevelScales far { };
    far[static_cast<usize>(DetailKind::Vegetation)].distance = 2;
    CHECK(plan_levels(objects, &models, anchors, anchors[0] + glm::vec3(0, 0, 250), 0.2f, &far).steady == ObjectLevels { 2 });
    far = { };
    far[static_cast<usize>(DetailKind::Scenery)].distance = 2;
    CHECK(plan_levels(objects, &models, anchors, anchors[0] + glm::vec3(0, 0, 250), 0.2f, &far).steady == ObjectLevels { kNotDrawn });
    // Without a band, objects jump.
    CHECK(plan_levels(objects, &models, anchors, anchors[0] + glm::vec3(0, 0, 9), 0).steady == ObjectLevels { 0 });
}

TEST_CASE("each vertex of a mesh knows the object it belongs to")
{
    ObjectModels models;
    models.emplace("Things/Things|Tree", three_levels());
    const std::vector<save::model::PlacedObject> objects { placed_object("Rock", 0), placed_object("Tree", 0), placed_object("Tree", 1) };
    const auto terrain_grid = flat();
    const ObjectMesh mesh = object_mesh(objects, &models, &terrain_grid);
    CHECK(mesh.owners == std::vector<u32> { 1, 1, 1, 2, 2, 2 });
    const auto grid = flat();
    const std::vector<glm::vec3> anchors = object_anchors(objects, &models, &grid);
    CHECK(gather_billboards(objects, &models, anchors, ObjectLevels { kNotDrawn, kNotDrawn, 2 }).mesh.owners == std::vector<u32> { 2, 2, 2, 2 });
}

TEST_CASE("one-sided parts get batches of their own, apart from two-sided ones in the same picture")
{
    ObjectModels models;
    ObjectModel slide;
    ModelPart shell = triangle("slide", PartBlend::Opaque);
    shell.one_sided = true;
    slide.levels = { { 100, { shell, triangle("slide", PartBlend::Opaque) }, { } } };
    models.emplace("Things/Things|Slide", slide);
    const std::vector<save::model::PlacedObject> objects { placed_object("Slide", 0) };
    const auto terrain_grid = flat();
    const ObjectMesh m = object_mesh(objects, &models, &terrain_grid);
    REQUIRE(m.batches.size() == 2);
    CHECK(m.batches[0].texture == m.batches[1].texture);
    CHECK(m.batches[0].one_sided != m.batches[1].one_sided);
    CHECK(m.batches[0].count == 3);
}

TEST_CASE("parts painted like the ground take the pictures of the tile they stand on, laid as the terrain is")
{
    ObjectModels models;
    ObjectModel block;
    ModelPart top = triangle(std::string(kGroundSurfacePicture), PartBlend::Opaque);
    ModelPart side = triangle(std::string(kGroundCliffPicture), PartBlend::Opaque);
    for (ModelVertex& v : side.vertices)
        v.normal = { 0, 0, 1 };
    block.levels = { { 100, { top, side }, { } } };
    models.emplace("Things/Things|Block", block);

    save::model::TerrainGrid grid = flat();
    grid.at(0, 0).surface = 3;
    grid.at(1, 0).surface = 5;
    grid.at(1, 0).cliff_style = 2;
    const std::vector<save::model::PlacedObject> objects { placed_object("Block", 0), placed_object("Block", 1) };
    const ObjectMesh m = object_mesh(objects, &models, &grid);

    std::vector<std::string> textures;
    for (const ObjectBatch& b : m.batches)
        textures.push_back(b.texture);
    std::ranges::sort(textures);
    CHECK(textures == std::vector<std::string> { ground::ground_key(GroundPaint::Cliff, 0), ground::ground_key(GroundPaint::Cliff, 2), ground::ground_key(GroundPaint::Surface, 3), ground::ground_key(GroundPaint::Surface, 5) });

    // Laid by place, not by the model's own coordinates: a top by x and z, a side by x and height.
    for (usize i = 0; i < m.vertices.size(); ++i)
    {
        const GroundVertex& v = m.vertices[i];
        CAPTURE(i);
        if (std::abs(v.normal.y) > 0.5f)
            CHECK(v.uv == glm::vec2 { v.position.x / kTextureSpan, v.position.z / kTextureSpan });
        else
            CHECK(v.uv == glm::vec2 { v.position.x / kTextureSpan, -v.position.y / kTextureSpan });
    }
}

TEST_CASE("a shell leaves its tube of the launcher as placed, flying the way the tube points")
{
    rct3::park::object::ObjectModel launcher;
    launcher.tubes = { { .position = { 1, 2, 0 }, .up = { 0, 1, 0 } }, { .position = { 0, 2, 0 }, .up = glm::normalize(glm::vec3(1, 1, 0)) } };
    // Turned a quarter round the vertical, standing at (10, 0, 20).
    const glm::mat4 placed = glm::rotate(glm::translate(glm::mat4(1.0f), { 10, 0, 20 }), glm::half_pi<f32>(), glm::vec3(0, 1, 0));
    const auto first = rct3::park::object::launch_point(&placed, &launcher, 0);
    CHECK(first.position.x == doctest::Approx(10));
    CHECK(first.position.y == doctest::Approx(2));
    CHECK(first.position.z == doctest::Approx(19));
    CHECK(first.axes[1].y == doctest::Approx(1));
    const auto second = rct3::park::object::launch_point(&placed, &launcher, 1);
    CHECK(second.axes[1].z == doctest::Approx(-std::sqrt(0.5f)));
    // Past the last tube, the first again.
    CHECK(rct3::park::object::launch_point(&placed, &launcher, 2).position == first.position);
    // Without tubes, straight up from where it stands.
    const ObjectModel object_model;
    const auto bare = rct3::park::object::launch_point(&placed, &object_model, 5);
    CHECK(bare.position.x == doctest::Approx(10));
    CHECK(bare.axes[1].y == doctest::Approx(1));
}

TEST_CASE("a lamp that takes a slot's colour takes it from the object's light colours where it has them")
{
    ObjectModels models;
    ObjectModel car;
    car.lights = { { .position = { 0, 1, 0 }, .colour_slot = 1, .radius = 3 } };
    models.emplace("Things/Things|Car", car);
    save::model::PlacedObject plain = placed_object("Car", 0);
    plain.colours = { 0, 2, 0 };
    save::model::PlacedObject lit = plain;
    lit.light_colours = std::array<i32, 3> { 0, 5, 0 };
    const auto terrain_grid = flat();
    const std::vector<Lamp> lamps = object_lamps(std::vector { plain, lit }, &models, &terrain_grid);
    REQUIRE(lamps.size() == 2);
    const auto rgb = [](usize slot) {
        const Rgb c = flexi_colour(slot);
        return glm::vec3(c.r, c.g, c.b) / 255.0f;
    };
    CHECK(lamps[0].colour == rgb(2));
    CHECK(lamps[1].colour == rgb(5));
    CHECK(lamps[1].radius == 3);
}

TEST_CASE("a plant's points sway by its sway times their height over its foot, each plant in its own phase")
{
    ObjectModels models;
    ObjectModel plant;
    plant.sway = 0.2f;
    plant.levels = { { 100, { triangle("leaves", PartBlend::Cutout) }, { } } };
    ObjectModel bench;
    bench.levels = { { 100, { triangle("wood", PartBlend::Opaque) }, { } } };
    models.emplace("Things/Things|Plant", plant);
    models.emplace("Things/Things|Bench", bench);
    const std::vector<save::model::PlacedObject> objects { placed_object("Plant", 0), placed_object("Plant", 1), placed_object("Bench", 0) };
    const auto terrain_grid = flat();
    const ObjectMesh m = object_mesh(objects, &models, &terrain_grid);
    REQUIRE(m.vertices.size() == 9);
    // Batched by picture: the bench's wood first, then both plants' leaves.
    for (usize i = 0; i < 3; ++i)
        CHECK(m.vertices[i].sway.x == 0.0f);
    CHECK(m.vertices[3].sway.x == 0.0f); // At the foot
    CHECK(m.vertices[4].sway.x == doctest::Approx(0.2f));
    CHECK(m.vertices[3].sway.y == m.vertices[4].sway.y);
    CHECK(m.vertices[3].sway.y != doctest::Approx(m.vertices[6].sway.y));
}
