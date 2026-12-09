// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/skin/library.hpp"

#include "core/types.hpp"

#include <doctest/doctest.h>

using namespace rct3::ui;
using namespace rct3::ui::skin;

namespace
{
    SkinRef skin_ref(TextureId texture, f32 w = 10, f32 h = 10)
    {
        SkinRef s;
        s.layout.xs = { 0, w };
        s.layout.ys = { 0, h };
        s.layout.x_count = 2;
        s.layout.y_count = 2;
        s.texture = texture;
        s.texture_width = 64;
        s.texture_height = 64;
        return s;
    }
} // namespace

TEST_CASE("skins are found by name")
{
    SkinLibrary skins;
    const auto skin_ref_2 = skin_ref(1, 30, 20);
    skins.add("Frame", &skin_ref_2);
    REQUIRE(skins.find("Frame"));
    CHECK(skins.find("Frame")->texture == 1);
    CHECK(skins.find("Frame")->size() == std::array<f32, 2> { 30, 20 });
    CHECK_FALSE(skins.find("Missing"));
    CHECK(SkinRef { }.size() == std::array<f32, 2> { 0, 0 });
}

TEST_CASE("skins are found whatever the case of their name")
{
    SkinLibrary skins;
    const auto skin_ref_2 = skin_ref(2, 40, 40);
    skins.add("Obj_Rides_RollerCoasters", &skin_ref_2);
    REQUIRE(skins.find("Obj_Rides_Rollercoasters"));
    CHECK(skins.find("obj_rides_rollercoasters")->texture == 2);
    CHECK_FALSE(skins.find("Obj_Rides_Roller"));
}

TEST_CASE("state lookups fall back to the nearest member of the family")
{
    SkinLibrary skins;
    const auto skin_ref_2 = skin_ref(1);
    skins.add("ButtonUp", &skin_ref_2);
    const auto skin_ref_3 = skin_ref(2);
    skins.add("ButtonUpOver", &skin_ref_3);
    const auto skin_ref_4 = skin_ref(3);
    skins.add("ButtonDown", &skin_ref_4);

    CHECK(skins.find("Button", SkinState::Up)->texture == 1);
    CHECK(skins.find("Button", SkinState::UpOver)->texture == 2);
    CHECK(skins.find("Button", SkinState::Pressed)->texture == 3);
    CHECK(skins.find("Button", SkinState::DownOver)->texture == 3);
    CHECK(skins.find("Button", SkinState::Disabled)->texture == 1);

    SUBCASE("a skin without a family is used for every state")
    {
        const auto skin_ref_5 = skin_ref(9);
        skins.add("Plain", &skin_ref_5);
        CHECK(skins.find("Plain", SkinState::Pressed)->texture == 9);
        CHECK(skins.find("Plain", SkinState::UpOver)->texture == 9);
    }
    SUBCASE("nothing when neither family nor base exists")
    {
        CHECK_FALSE(skins.find("Nothing", SkinState::Up));
    }
}

TEST_CASE("drawing a missing skin draws nothing")
{
    DrawList list;
    draw_skin(&list, std::nullopt, { 0, 0, 10, 10 });
    CHECK(list.vertices().empty());
    const SkinRef s = skin_ref(4);
    draw_skin(&list, s, { 0, 0, 10, 10 });
    REQUIRE(list.batches().size() == 1);
    CHECK(list.batches()[0].texture == 4);
}

TEST_CASE("a skin with a coded frame draws the frame instead of its picture")
{
    SkinLibrary skins;
    const auto skin_ref_2 = skin_ref(1, 30, 20);
    skins.add("Frame", &skin_ref_2);
    CodedFrame frame;
    frame.layers.push_back({ inset_box(0, 0, 0, 0), Shape { }, { } });
    skins.set_coded("frame", frame); // Whatever the case
    REQUIRE(skins.find("Frame"));
    CHECK(skins.find("Frame")->size() == std::array<f32, 2> { 30, 20 });
    DrawList list;
    draw_skin(&list, skins.find("Frame"), { 0, 0, 30, 20 });
    CHECK(list.vertices().empty());
    CHECK(list.shape_vertices().size() == 4);
}

TEST_CASE("a coded frame can stand for a skin the library lacks")
{
    SkinLibrary skins;
    CodedFrame frame;
    frame.layers.push_back({ inset_box(0, 0, 0, 0), Shape { }, { } });
    skins.set_coded("Made", frame);
    REQUIRE(skins.find("Made"));
    DrawList list;
    draw_skin(&list, skins.find("Made"), { 0, 0, 10, 10 });
    CHECK(list.shape_vertices().size() == 4);
}
