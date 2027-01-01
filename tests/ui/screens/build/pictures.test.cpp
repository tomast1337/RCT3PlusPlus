// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/build/pictures.hpp"

#include "core/types.hpp"
#include "ui/desktop.hpp"
#include "ui/game_style.hpp"

#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::ui;
using namespace rct3::ui::screens::build;

namespace
{
    struct Fixture
    {
        Desktop desktop;
        PictureBrowser* window = nullptr;

        Fixture()
        {
            const auto style = game_skins::picture_browser_style(&builtin_palette());
            window = &desktop.root().add<PictureBrowser>("pictures", &style, *build_picture_browser(&builtin_layout(), &builtin_palette()), "", u"Queue", u"Unqueue", u"Suitable:");
            desktop.layout({ 0, 0, 1024, 768 });
            desktop.update({ });
            window->show_folder(u"My Pictures\\", { { .name = u"<Up>", .folder = true }, { .name = u"Trips", .folder = true }, { .name = u"logo.png", .picture = 7, .width = 64, .height = 16 } });
            desktop.layout({ 0, 0, 1024, 768 });
            desktop.update({ });
        }

        void click(const Widget* w)
        {
            const Rect& r = w->rect();
            const Point at { (r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2 };
            desktop.update({ at, true, true });
            desktop.update({ at, false, true });
        }
    };
} // namespace

TEST_CASE("the folders come first, in rows of their own, and a picture clicked is reported and may be queued")
{
    Fixture f;
    CHECK(f.window->title == u"My Pictures\\");
    REQUIRE(f.window->tiles().size() == 3);
    CHECK(f.window->tiles()[1]->rect().y0 == f.window->tiles()[0]->rect().y0);
    CHECK(f.window->tiles()[2]->rect().y0 > f.window->tiles()[0]->rect().y0);
    auto queue = f.window->find_as<widgets::Button>("content/queue");
    REQUIRE(queue);
    CHECK_FALSE(queue->enabled); // Nothing picked yet
    f.click(f.window->tiles()[2]);
    CHECK(f.window->take_opened() == std::optional<usize>(2));
    CHECK_FALSE(f.window->take_opened());
    f.desktop.update({ });
    CHECK(queue->enabled);
    queue->click();
    f.desktop.update({ });
    CHECK(f.window->take_queue());
}

TEST_CASE("a billboard offered for the picture is reported by its item")
{
    Fixture f;
    f.window->show_picture(7, 64, 16, u"logo.png", u"64x16 (~4:1)", { { .name = u"1x4 sign", .key = "Sign_1x4", .icon = "", .size = u"1 x 1", .price = u"$20", .item = 41 } });
    f.desktop.layout({ 0, 0, 1024, 768 });
    f.desktop.update({ });
    REQUIRE(f.window->signs().size() == 1);
    f.click(f.window->signs()[0]);
    CHECK(f.window->take_sign() == std::optional<usize>(41));
}

TEST_CASE("the queue's pictures may be unqueued, and the button shows only while there are any")
{
    Fixture f;
    auto unqueue = f.window->find_as<widgets::Button>("content/unqueue");
    REQUIRE(unqueue);
    CHECK_FALSE(unqueue->visible);
    f.window->show_queue({ u"My Pictures\\logo.png" });
    CHECK(unqueue->visible);
    unqueue->click();
    f.desktop.update({ });
    CHECK(f.window->take_unqueue() == std::optional<usize>(0));
}
