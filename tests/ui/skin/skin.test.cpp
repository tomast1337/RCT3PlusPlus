// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/skin/skin.hpp"

#include "core/types.hpp"

#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::ui;
using namespace rct3::ui::skin;

namespace
{
    ovl::GuiSkin gui_skin(ovl::GuiSkinKind kind, std::vector<i32> coordinates)
    {
        return { static_cast<u32>(kind), "atlas", std::move(coordinates) };
    }
} // namespace

TEST_CASE("skin coordinates split into lines per kind")
{
    SUBCASE("rect lists two corners")
    {
        const auto gui_skin_2 = gui_skin(ovl::GuiSkinKind::Rect, { 4, 8, 20, 30 });
        const auto layout = skin_layout(&gui_skin_2);
        REQUIRE(layout);
        CHECK(layout->x_count == 2);
        CHECK(layout->xs[0] == 4);
        CHECK(layout->xs[1] == 20);
        CHECK(layout->ys[0] == 8);
        CHECK(layout->ys[1] == 30);
    }
    SUBCASE("three-cell kinds have four lines on their long axis")
    {
        const auto gui_skin_3 = gui_skin(ovl::GuiSkinKind::HorizontalThree, { 0, 2, 10, 12, 5, 9 });
        const auto h = skin_layout(&gui_skin_3);
        REQUIRE(h);
        CHECK(h->x_count == 4);
        CHECK(h->y_count == 2);
        const auto gui_skin_4 = gui_skin(ovl::GuiSkinKind::VerticalThree, { 5, 9, 0, 2, 10, 12 });
        const auto v = skin_layout(&gui_skin_4);
        REQUIRE(v);
        CHECK(v->x_count == 2);
        CHECK(v->y_count == 4);
    }
    SUBCASE("bad input is refused")
    {
        const auto gui_skin_5 = gui_skin(ovl::GuiSkinKind::NinePatch, { 0, 1, 2, 3 });
        CHECK_FALSE(skin_layout(&gui_skin_5));
        const auto gui_skin_6 = gui_skin(ovl::GuiSkinKind::HorizontalThree, { 0, 10, 6, 12, 0, 8 });
        CHECK_FALSE(skin_layout(&gui_skin_6));
        const ovl::GuiSkin gui_skin_7 { 77, "atlas", { } };
        CHECK_FALSE(skin_layout(&gui_skin_7));
    }
}

TEST_CASE("a rectangle given backwards is the picture mirrored")
{
    const auto gui_skin_2 = gui_skin(ovl::GuiSkinKind::Rect, { 20, 8, 4, 30 });
    const auto layout = skin_layout(&gui_skin_2);
    REQUIRE(layout);
    CHECK(layout->mirror_x);
    CHECK_FALSE(layout->mirror_y);
    CHECK(layout->xs[0] == 4);
    CHECK(layout->xs[1] == 20);
    const SkinPieces pieces = skin_pieces(&*layout, { 0, 0, 16, 22 }, 32, 32);
    REQUIRE(pieces.count == 1);
    CHECK(pieces.items[0].uv.x0 == doctest::Approx(20.0f / 32));
    CHECK(pieces.items[0].uv.x1 == doctest::Approx(4.0f / 32));
    CHECK(pieces.items[0].uv.y0 == doctest::Approx(8.0f / 32));

    const auto gui_skin_3 = gui_skin(ovl::GuiSkinKind::Rect, { 4, 30, 20, 8 });
    const auto upside_down = skin_layout(&gui_skin_3);
    REQUIRE(upside_down);
    CHECK(upside_down->mirror_y);
    CHECK(skin_pieces(&*upside_down, { 0, 0, 16, 22 }, 32, 32).items[0].uv.y0 == doctest::Approx(30.0f / 32));
}

TEST_CASE("a nine-patch keeps its corners and stretches the rest")
{
    const auto gui_skin_2 = gui_skin(ovl::GuiSkinKind::NinePatch, { 0, 4, 12, 16, 0, 4, 12, 16 });
    const auto layout = skin_layout(&gui_skin_2);
    REQUIRE(layout);
    const auto pieces = skin_pieces(&*layout, { 100, 200, 200, 260 }, 64, 32);
    REQUIRE(pieces.count == 9);
    const auto p = pieces.pieces();
    CHECK(p[0].target == Rect { 100, 200, 104, 204 });
    CHECK(p[4].target == Rect { 104, 204, 196, 256 });
    CHECK(p[8].target == Rect { 196, 256, 200, 260 });
    CHECK(p[4].uv.x0 == doctest::Approx(4.0f / 64));
    CHECK(p[4].uv.y1 == doctest::Approx(12.0f / 32));
}

TEST_CASE("a frame leaves the centre out")
{
    const auto gui_skin_2 = gui_skin(ovl::GuiSkinKind::Frame, { 0, 4, 12, 16, 0, 4, 12, 16 });
    const auto layout = skin_layout(&gui_skin_2);
    REQUIRE(layout);
    const auto pieces = skin_pieces(&*layout, { 0, 0, 50, 50 }, 16, 16);
    REQUIRE(pieces.count == 8);
    for (const SkinPiece& piece : pieces.pieces())
        CHECK_FALSE(piece.target == Rect { 4, 4, 46, 46 });
}

TEST_CASE("caps shrink in proportion when the target is too small")
{
    const auto gui_skin_2 = gui_skin(ovl::GuiSkinKind::HorizontalThree, { 0, 6, 10, 12, 0, 8 });
    const auto layout = skin_layout(&gui_skin_2);
    REQUIRE(layout);
    const auto pieces = skin_pieces(&*layout, { 0, 0, 4, 8 }, 16, 8);
    const auto p = pieces.pieces();
    REQUIRE(p.size() == 3);
    CHECK(p[0].target == Rect { 0, 0, 3, 8 });
    CHECK(p[1].target.width() == 0);
    CHECK(p[2].target == Rect { 3, 0, 4, 8 });
}

TEST_CASE("whole-texture skins and empty textures draw nothing yet")
{
    const auto gui_skin_2 = gui_skin(ovl::GuiSkinKind::WholeTexture, { });
    const auto whole = skin_layout(&gui_skin_2);
    REQUIRE(whole);
    CHECK(skin_pieces(&*whole, { 0, 0, 10, 10 }, 16, 16).count == 0);
    const auto gui_skin_3 = gui_skin(ovl::GuiSkinKind::Rect, { 0, 0, 4, 4 });
    const auto rect = skin_layout(&gui_skin_3);
    REQUIRE(rect);
    CHECK(skin_pieces(&*rect, { 0, 0, 10, 10 }, 0, 16).count == 0);
}

TEST_CASE("flipping mirrors y lines about the texture height")
{
    const auto gui_skin_2 = gui_skin(ovl::GuiSkinKind::VerticalThree, { 0, 8, 2, 4, 10, 20 });
    const auto layout = skin_layout(&gui_skin_2);
    REQUIRE(layout);
    const SkinLayout flipped = flipped_vertically(&*layout, 32);
    CHECK(flipped.ys[0] == 12);
    CHECK(flipped.ys[1] == 22);
    CHECK(flipped.ys[2] == 28);
    CHECK(flipped.ys[3] == 30);
}

TEST_CASE("draw_skin adds one quad per visible piece")
{
    const auto gui_skin_2 = gui_skin(ovl::GuiSkinKind::NinePatch, { 0, 4, 12, 16, 0, 4, 12, 16 });
    const auto layout = skin_layout(&gui_skin_2);
    REQUIRE(layout);
    DrawList list;
    draw_skin(&list, &*layout, { 0, 0, 40, 40 }, 9, 16, 16);
    CHECK(list.vertices().size() == 36);
    REQUIRE(list.batches().size() == 1);
    CHECK(list.batches()[0].texture == 9);
}
