// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "ui/draw_list_painter.hpp"
#include "ui/game_style.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <doctest/doctest.h>

using namespace rct3::ui;
using namespace rct3::ui::skin;

TEST_CASE("each coded skin draws shapes alone, within the rectangle its picture would cover")
{
    for (const game_skins::CodedSkin& coded : game_skins::coded_skins(&builtin_palette()))
    {
        CAPTURE(coded.skin);
        const Rect target { 20, 30, 220, 150 };
        DrawList list;
        draw_frame(&list, &coded.frame, target);
        CHECK(list.vertices().empty());
        REQUIRE_FALSE(list.shape_vertices().empty());
        for (const ShapeVertex& v : list.shape_vertices())
        {
            // Smoothing and soft shadows, grown with a frame drawn bigger than measured, reach a little past.
            CHECK(v.x >= target.x0 - 4);
            CHECK(v.x <= target.x1 + 4);
            CHECK(v.y >= target.y0 - 4);
            CHECK(v.y <= target.y1 + 4);
        }
    }
}

TEST_CASE("the game's look draws in code only the panels moved to code")
{
    SkinLibrary skins;
    game_skins::use_coded_skins(&skins, &builtin_palette());
    for (const game_skins::CodedSkin& coded : game_skins::coded_skins(&builtin_palette()))
    {
        CAPTURE(coded.skin);
        auto skin = skins.find(coded.skin);
        CHECK((skin && skin->coded) == (coded.look == PanelLook::Coded));
    }
}

TEST_CASE("the window frame leaves its middle empty for the window's background")
{
    DrawList list;
    const auto coded_frame = game_frames::window(&builtin_palette());
    draw_frame(&list, &coded_frame, { 0, 0, 300, 200 });
    // Shapes whose quads span the middle are outlines only: the middle point is outside every filled one.
    i32 filled_over_middle = 0;
    const auto vertices = list.shape_vertices();
    for (usize i = 0; i + 3 < vertices.size(); i += 4)
    {
        const ShapeVertex& a = vertices[i];
        const ShapeVertex& c = vertices[i + 2];
        const bool spans = a.x < 150 && c.x > 150 && a.y < 120 && c.y > 120;
        const bool outline_only = a.top[3] == 0 && a.bottom[3] == 0;
        if (spans && !outline_only)
            ++filled_over_middle;
    }
    CHECK(filled_over_middle == 0);
}

namespace
{
    Color pixel(const rct3::ovl::texture::RgbaImage* image, u32 x, u32 y)
    {
        const u8* p = &image->pixels[(usize { y } * image->width + x) * 4];
        return { p[0], p[1], p[2], p[3] };
    }
} // namespace

TEST_CASE("a layer cut along its diagonal keeps the half below it, however its box is stretched")
{
    CodedFrame frame;
    frame.width = 10;
    frame.height = 10;
    FrameLayer layer { corner_box(0, 0, 10, 10), Shape { }, { } };
    layer.shape.top = hex("#ff0000");
    layer.shape.bottom = hex("#ff0000");
    layer.cut_line = kBelowDiagonal;
    frame.layers.push_back(layer);
    for (const Rect target : { Rect { 0, 0, 40, 40 }, Rect { 0, 0, 80, 20 }, Rect { 0, 0, 16, 64 } })
    {
        CAPTURE(target.width());
        DrawList list;
        draw_frame(&list, &frame, target);
        const auto w = static_cast<u32>(target.width());
        const auto h = static_cast<u32>(target.height());
        auto picture = blank_picture(w, h, hex("#000000"));
        const PainterTextures painter_textures;
        paint_draw_list(&list, &painter_textures, &picture);
        // Well below the line from the top-left to the bottom-right, and well above it.
        CHECK(pixel(&picture, w / 8, h - h / 8 - 1).r == 255);
        CHECK(pixel(&picture, w - w / 8 - 1, h / 8).r == 0);
        CHECK(pixel(&picture, w / 2 - w / 8, h / 2 + h / 8).r == 255);
        CHECK(pixel(&picture, w / 2 + w / 8, h / 2 - h / 8).r == 0);
    }
}

TEST_CASE("an arrow button's arrow points its way, with no seam down its middle")
{
    // A scroll arrow drawn at four times its size: the arrow's base 48 wide, 24 to its point.
    const Rect target { 0, 0, 60, 60 };
    const auto drawn = [&](game_frames::Arrow way) {
        DrawList list;
        const auto coded_frame = game_frames::scroll_arrow(&builtin_palette(), way);
        draw_frame(&list, &coded_frame, target);
        auto picture = blank_picture(60, 60, hex("#000000"));
        const PainterTextures painter_textures;
        paint_draw_list(&list, &painter_textures, &picture);
        return picture;
    };
    const auto white = [](const auto& picture, u32 x, u32 y) { return pixel(&picture, x, y).r == 255; };
    const auto up = drawn(game_frames::Arrow::Up);
    CHECK(white(up, 30, 30));
    CHECK(white(up, 30, 37)); // On the line the halves meet along
    CHECK(white(up, 12, 38));
    CHECK_FALSE(white(up, 12, 20)); // Beside the point
    CHECK_FALSE(white(up, 30, 12)); // Beyond the point
    const auto left = drawn(game_frames::Arrow::Left);
    CHECK(white(left, 30, 30));
    CHECK(white(left, 37, 12));
    CHECK_FALSE(white(left, 20, 12));
    CHECK_FALSE(white(left, 12, 30));
}

TEST_CASE("the front backdrop stays round on a wide screen and its strip reaches the right edge")
{
    // A design drawn at a fifth of its size on a screen far wider than it.
    constexpr f32 kScale = 0.2f;
    const Rect screen { 0, 0, 400, 768 * kScale };
    const Rect design_screen { 0, 0, screen.x1 / kScale, 768 };
    DrawList list;
    const auto coded_frame = game_frames::front_backdrop(&builtin_palette(), design_screen);
    draw_frame(&list, &coded_frame, { 0, 0, 1024 * kScale, 768 * kScale });
    for (const ShapeVertex& v : list.shape_vertices())
    {
        if (v.edge[3] > 0) // Rings are round
            CHECK(v.local[2] == doctest::Approx(v.local[3]));
    }
    auto picture = blank_picture(400, static_cast<u32>(screen.y1), hex("#000000"));
    const PainterTextures painter_textures;
    paint_draw_list(&list, &painter_textures, &picture);
    const Color right = pixel(&picture, 399, 150);
    CHECK(right.b > 100);                 // The strip's blue, at the far right
    CHECK(pixel(&picture, 2, 2).b > 100); // Blue in the top-left corner
}

TEST_CASE("each piece of the front backdrop is the whole backdrop cut to that piece")
{
    const CodedFrame whole = game_frames::front_backdrop(&builtin_palette(), { 0, 0, 1024, 768 });
    const CodedFrame piece = game_frames::front_piece(&whole, { 512, 513, 1024, 768 });
    CHECK(piece.width == doctest::Approx(512));
    CHECK(piece.height == doctest::Approx(255));
    for (const FrameLayer& layer : piece.layers)
    {
        REQUIRE(layer.clip);
        CHECK(layer.clip->x0.offset >= 0);
        CHECK(layer.clip->y1.offset <= 255);
    }
}

TEST_CASE("a closed heading's box adds the plus's upright to the open one's minus")
{
    const CodedFrame open = game_frames::heading_box(&builtin_palette(), false);
    const CodedFrame closed = game_frames::heading_box(&builtin_palette(), true);
    REQUIRE(closed.layers.size() == open.layers.size() + 1);
    const Rect upright = frame_rect(&closed.layers.back().box, { 0, 0, 7, 7 }, closed.width, closed.height);
    CHECK(upright.width() < upright.height());
}

TEST_CASE("another palette recolours the frames drawn in code and the styles' text")
{
    Palette dark;
    dark.accent = { 200, 90, 20, 255 };
    dark.text = { 230, 230, 230, 255 };
    const auto uses = [](const CodedFrame& f, Color c) { return std::ranges::any_of(f.layers, [&](const FrameLayer& l) { return l.shape.top == c || l.shape.outline == c; }); };
    CHECK(uses(game_frames::window(&dark), dark.accent));
    CHECK_FALSE(uses(game_frames::window(&dark), builtin_palette().accent));
    CHECK(uses(game_frames::window(&builtin_palette()), builtin_palette().accent));
    CHECK(game_skins::window_style(&dark).title_colour == dark.text);
    CHECK(game_skins::list_box_style(&dark).text_colour == dark.text);
    CHECK(game_skins::window_style(&builtin_palette()).title_colour == builtin_palette().text);
}
