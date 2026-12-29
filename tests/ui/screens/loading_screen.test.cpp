// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/loading_screen.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "ui/layout.hpp"

#include <array>
#include <doctest/doctest.h>
#include <string_view>

using namespace rct3::ui;
using namespace rct3::ui::font;
using namespace rct3::ui::screens::loading_screen;

namespace
{
    Glyph square(f32 size, f32 advance)
    {
        return { { 0, -size, size, 0 }, { 0, 0, 1, 1 }, 9, advance };
    }

    bool inside(Rect inner, Rect outer)
    {
        return inner.x0 >= outer.x0 && inner.y0 >= outer.y0 && inner.x1 <= outer.x1 && inner.y1 <= outer.y1;
    }

    usize quads_with(const DrawList* list, TextureId texture)
    {
        usize n = 0;
        for (const Batch& b : list->batches())
        {
            if (b.kind == BatchKind::Quads && b.texture == texture)
                n += b.index_count / 6;
        }
        return n;
    }

    usize shapes(const DrawList* list)
    {
        usize n = 0;
        for (const Batch& b : list->batches())
        {
            if (b.kind == BatchKind::Shapes)
                n += b.index_count / 6;
        }
        return n;
    }

    // The built-in column, drawn on `screen` with a logo twice as wide as tall and all its parts.
    struct Drawn
    {
        View view = *build_view(&builtin_layout(), &builtin_palette());
        FontSet fonts;
        DrawList list;
        std::array<Stage, 3> stages = { { { u"a", StageState::Done }, { u"aa", StageState::Current }, { u"aaa", StageState::Waiting } } };

        Drawn()
        {
            const std::array<CodedGlyph, 1> glyphs = { { { u'a', square(6, 7) } } };
            for (const FontRole role : { FontRole::Small, FontRole::Medium, FontRole::Large })
                fonts.set(role, Font::from_glyphs(glyphs, 10, 2));
            view.logo->picture = Picture { 5, 512, 256 };
        }

        void draw(Rect screen, const Content* content)
        {
            list.clear();
            rct3::ui::screens::loading_screen::draw(&list, screen, &view, &builtin_palette(), &fonts, content);
        }

        Rect part(std::string_view name) const
        {
            return rct3::core::as_pointer(view.column->find(name))->rect();
        }
    };
} // namespace

TEST_CASE("the column stands in the middle, on screens of every shape, its parts in order")
{
    Drawn d;
    const Content all { u"aa", d.stages, u"a", u"aa", 0.5f };
    for (const Rect screen : { Rect { 0, 0, 1280, 720 }, Rect { 0, 0, 640, 480 }, Rect { 0, 0, 3840, 2160 }, Rect { 0, 0, 480, 900 } })
    {
        CAPTURE(screen.x1);
        d.draw(screen, &all);
        for (const char* name : { "logo", "heading", "bar", "stages", "details" })
        {
            CHECK_FALSE(d.part(name).empty());
            CHECK(inside(d.part(name), screen));
        }
        CHECK(d.part("logo").y1 <= d.part("heading").y0);
        CHECK(d.part("heading").y1 <= d.part("bar").y0);
        CHECK(d.part("bar").y1 <= d.part("stages").y0);
        CHECK(d.part("stages").y1 <= d.part("details").y0);
        // The logo keeps its shape, centred.
        CHECK(d.part("logo").width() / d.part("logo").height() == doctest::Approx(2).epsilon(0.02));
        CHECK((d.part("logo").x0 + d.part("logo").x1) / 2 == doctest::Approx(screen.width() / 2).epsilon(0.01));
        // The block is centred up and down.
        CHECK(d.part("logo").y0 - screen.y0 == doctest::Approx(screen.y1 - d.part("details").y1).epsilon(0.02));
    }
}

TEST_CASE("parts left out take no room")
{
    Drawn d;
    const Content nothing;
    d.draw({ 0, 0, 1280, 720 }, &nothing);
    for (const char* name : { "heading", "bar", "stages", "details" })
        CHECK(d.part(name).empty());
    CHECK((d.part("logo").y0 + d.part("logo").y1) / 2 == doctest::Approx(360).epsilon(0.01));
    d.view.logo->picture.reset();
    d.draw({ 0, 0, 1280, 720 }, &nothing);
    CHECK(d.part("logo").empty());
}

TEST_CASE("the bar fills from the left, its ends round however little is done")
{
    const Rect bar { 100, 50, 500, 66 };
    CHECK(bar_fill(bar, 0).empty());
    CHECK(bar_fill(bar, 0.5f).x1 == doctest::Approx(300));
    CHECK(bar_fill(bar, 0.01f).width() == doctest::Approx(16)); // As wide as it is tall
    CHECK(bar_fill(bar, 2).x1 == doctest::Approx(500));
    CHECK(bar_fill(bar, 0.5f).y0 == bar.y0);
}

TEST_CASE("progress counts the stages done and reads as a percentage")
{
    CHECK(stage_progress(0, 4) == 0);
    CHECK(stage_progress(1, 4) == doctest::Approx(0.25));
    CHECK(stage_progress(7, 4) == 1);
    CHECK(stage_progress(0, 0) == 1);
    CHECK(percent_text(0.25f) == u"25%");
    CHECK(percent_text(1.4f) == u"100%");
    CHECK(percent_text(0.666f) == u"67%");
}

TEST_CASE("the screen draws the logo, its text, the bar and a marker per stage")
{
    const Rect screen { 0, 0, 1280, 720 };
    Drawn d;

    SUBCASE("everything")
    {
        const Content content { u"aa", d.stages, u"a", u"aa", 0.5f };
        d.draw(screen, &content);
        CHECK(quads_with(&d.list, 5) == 1);
        // Heading 2 ("50%" has no glyph here); stages 1 + 2 + 3; detail 1, warning 2.
        CHECK(quads_with(&d.list, 9) == 11);
        // The track and its fill, and the markers: one each, two for the one under way.
        CHECK(shapes(&d.list) == 2 + 4);
    }
    SUBCASE("before the fonts, only the backdrop and the logo")
    {
        d.fonts = { };
        const Content no_content;
        d.draw(screen, &no_content);
        CHECK(quads_with(&d.list, 5) == 1);
        CHECK(quads_with(&d.list, 9) == 0);
        CHECK(shapes(&d.list) == 0);
    }
    SUBCASE("nothing done yet: an empty track")
    {
        d.view.logo->picture.reset();
        const Content short_text { u"aa", { }, { }, { }, 0.0f };
        d.draw(screen, &short_text);
        CHECK(shapes(&d.list) == 1);
    }
}
