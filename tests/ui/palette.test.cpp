// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/palette.hpp"

#include "assets/embedded_files.hpp"
#include "config/json_text.hpp"

#include <doctest/doctest.h>
#include <string>
#include <string_view>

using namespace rct3;
using namespace rct3::ui;

TEST_CASE("the built-in palette file sets every colour")
{
    // The file is the only place the game's look is written, so every colour the interface reads is in it.
    const auto file = assets::embedded_file("ui/palette.json");
    REQUIRE(file);
    const auto root = config::parse_json_object(assets::as_text(*file));
    REQUIRE(root);
    Palette palette;
    each_palette_colour(&palette, [&](std::string_view section, std::string_view name, Color*) {
        INFO(section, ".", name);
        CHECK((root->contains(section) && (*root)[std::string(section)].contains(name)));
    });
    REQUIRE(parse_palette(assets::as_text(*file), Palette { }));
    CHECK(builtin_palette().text == hex("#000000"));
    CHECK(builtin_palette().accent == hex("#2484be"));
    CHECK(builtin_palette().veil == hex("#fbf9f8c0"));
}

TEST_CASE("the shipped dark theme sets every colour")
{
    // An example to copy whole: a colour it left out would stay light in a dark look.
    const auto file = assets::embedded_file("ui/themes/catppuccin_mocha.json");
    REQUIRE(file);
    const auto root = config::parse_json_object(assets::as_text(*file));
    REQUIRE(root);
    Palette palette;
    each_palette_colour(&palette, [&](std::string_view section, std::string_view name, Color*) {
        INFO(section, ".", name);
        CHECK((root->contains(section) && (*root)[std::string(section)].contains(name)));
    });
    const auto dark = parse_palette(assets::as_text(*file), builtin_palette());
    REQUIRE(dark);
    CHECK(dark->paper == hex("#1e1e2e"));
}

TEST_CASE("a palette file changes only the colours it names")
{
    const Palette base = builtin_palette();
    const auto dark = parse_palette(R"({ "ink": { "accent": { "value": "#203040", "about": "darker" }, "text": "#ffffffc0" } })", base);
    REQUIRE(dark);
    CHECK(dark->accent == Color { 0x20, 0x30, 0x40, 0xff });
    CHECK(dark->text == Color { 0xff, 0xff, 0xff, 0xc0 });
    CHECK(dark->paper == base.paper);
    CHECK(dark->selection == base.selection);

    SUBCASE("a name the palette lacks sets nothing")
    {
        const auto wrong = parse_palette(R"({ "ink": { "acent": "#203040" } })", base);
        REQUIRE_FALSE(wrong);
        CHECK(wrong.error().find("ink.acent") != std::string::npos);
        CHECK_FALSE(parse_palette(R"({ "blues": { "accent": "#203040" } })", base)); // In another group
    }
    SUBCASE("a value that is not a colour")
    {
        CHECK_FALSE(parse_palette(R"({ "ink": { "text": "black" } })", base));
        CHECK_FALSE(parse_palette(R"({ "ink": { "text": "#00000" } })", base));
        CHECK_FALSE(parse_palette(R"({ "ink": { "text": "#0000zz" } })", base));
        CHECK_FALSE(parse_palette(R"({ "ink": { "text": 0 } })", base));
        CHECK_FALSE(parse_palette(R"({ "ink": "#000000" })", base));
        CHECK_FALSE(parse_palette("[]", base));
    }
}
