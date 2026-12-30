// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/build/designs.hpp"

#include "core/types.hpp"
#include "ui/desktop.hpp"
#include "ui/game_style.hpp"

#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::ui;
using namespace rct3::ui::widgets;
using namespace rct3::ui::screens;
using namespace rct3::ui::screens::build;

namespace
{
    struct Fixture
    {
        Desktop desktop;
        DesignBrowser* window = nullptr;

        Fixture()
        {
            std::vector<TableColumn> columns { { u"Name", 0, Align::Start, true }, { u"Excitement", 80, Align::End, true } };
            std::vector<TableRow> rows { { { u"Zephyr", u"3.00" }, { std::nullopt, 3 }, 1 }, { { u"Custom track", u"" }, { }, 0 }, { { u"Avalanche", u"7.00" }, { std::nullopt, 7 }, 2 } };
            const auto browser_style = game_skins::design_browser_style(&builtin_palette());
            window = &desktop.root().add<DesignBrowser>("designs", &browser_style, *build_design_browser(&rct3::ui::builtin_layout(), &builtin_palette()), u"Designs", "", std::move(columns), std::move(rows), u"Build", u"Cancel");
            desktop.layout({ 0, 0, 1024, 768 });
            desktop.update({ });
        }

        void click(Point at)
        {
            desktop.update({ at, true, true });
            desktop.update({ at, false, true });
        }

        [[nodiscard]] std::vector<usize> ids() const
        {
            std::vector<usize> out;
            for (const TableRow& r : window->table().rows)
                out.push_back(r.id);
            return out;
        }
    };
} // namespace

TEST_CASE("the custom track stays the first row however the designs are sorted")
{
    Fixture f;
    CHECK(f.ids() == std::vector<usize> { 0, 2, 1 });
    // Press the excitement heading twice: highest first.
    const Rect& r = f.window->table().rect();
    f.click({ r.x1 - 30, r.y0 + 5 });
    f.click({ r.x1 - 30, r.y0 + 5 });
    CHECK(f.ids() == std::vector<usize> { 0, 2, 1 });
    f.click({ r.x1 - 30, r.y0 + 5 });
    CHECK(f.ids() == std::vector<usize> { 0, 1, 2 });
}

TEST_CASE("the window reports the custom track picked as it opens, then each row picked once")
{
    Fixture f;
    CHECK(f.window->take_picked() == std::optional<usize>(0));
    CHECK_FALSE(f.window->take_picked());
    f.window->table().select(2);
    f.desktop.update({ });
    CHECK(f.window->take_picked() == std::optional<usize>(1));
}

TEST_CASE("a locked design cannot be built")
{
    Fixture f;
    f.window->table().select(1);
    f.desktop.update({ });
    f.window->show_design(0, { { u"Locked", { } } }, false);
    auto build = dynamic_cast<Button*>(rct3::core::as_pointer(f.window->find("content/build")));
    REQUIRE(build != nullptr);
    build->click();
    f.desktop.update({ });
    CHECK_FALSE(f.window->take_build());
    f.window->show_design(0, { }, true);
    build->click();
    f.desktop.update({ });
    CHECK(f.window->take_build() == std::optional<usize>(2));
}

TEST_CASE("the layout file's designs window puts its parts where the window has them on a 1280 by 720 screen")
{
    Desktop desktop;
    const auto browser_style = game_skins::design_browser_style(&builtin_palette());
    auto& window = desktop.root().add<DesignBrowser>("designs", &browser_style, *build_design_browser(&rct3::ui::builtin_layout(), &builtin_palette()), u"Designs", "", std::vector<TableColumn> { { u"Name", 0, Align::Start, true } }, std::vector<TableRow> { { { u"Custom track" }, { }, 0 } }, u"Build", u"Cancel");
    desktop.layout({ 0, 0, 1280, 720 });
    desktop.update({ });
    desktop.layout({ 0, 0, 1280, 720 });

    CHECK(window.rect() == Rect { 250, 80, 1030, 640 });
    const Rect body = window.content().rect();
    // As the window laid them out in code: the list on the left six tenths, 8 units between the parts, the
    // buttons 22 units tall along the foot.
    const f32 split = body.width() * 0.6f;
    struct Want
    {
        std::string_view name;
        Rect rect; ///< From the top-left corner of the window's inside
    };
    for (const Want& want : {
             Want { "list", { 0, 0, split - 4, 468 } },
             Want { "details", { split + 4, 0, 759, 468 } },
             Want { "details/picture", { split + 4 + 299.6f / 2 - 70, 0, split + 4 + 299.6f / 2 + 70, 140 } },
             Want { "details/lines", { split + 4, 148, 759, 440 } },
             Want { "details/previous_train", { split + 4, 448, split + 24, 468 } },
             Want { "details/next_train", { 739, 448, 759, 468 } },
             Want { "details/train", { split + 32, 448, 731, 468 } },
             Want { "build", { 551, 476, 651, 498 } },
             Want { "cancel", { 659, 476, 759, 498 } },
         })
    {
        CAPTURE(want.name);
        const auto found = window.content().find(want.name);
        REQUIRE(found);
        CHECK(found->rect().x0 == doctest::Approx(body.x0 + want.rect.x0).epsilon(0.00001));
        CHECK(found->rect().y0 == doctest::Approx(body.y0 + want.rect.y0).epsilon(0.00001));
        CHECK(found->rect().x1 == doctest::Approx(body.x0 + want.rect.x1).epsilon(0.00001));
        CHECK(found->rect().y1 == doctest::Approx(body.y0 + want.rect.y1).epsilon(0.00001));
    }
    CHECK(window.content().find_as<Label>("details/train")->style.horizontal == Align::Centre);
}

TEST_CASE("a designs part without its build button is an error")
{
    const auto without = rct3::ui::parse_layout(R"({ "build.designs": { "kind": "group", "size": [300, 200], "children": [ { "kind": "table", "name": "list" }, { "kind": "group", "name": "details", "children": [ { "kind": "group", "name": "picture" }, { "kind": "group", "name": "lines" }, { "kind": "button", "name": "previous_train" }, { "kind": "button", "name": "next_train" } ] } ] } })", rct3::ui::builtin_layout());
    REQUIRE(without);
    const auto held = build_design_browser(&*without, &builtin_palette());
    REQUIRE(!held);
    CHECK(held.error() == "build.designs needs a button named build");
}
