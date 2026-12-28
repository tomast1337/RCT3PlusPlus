// SPDX-License-Identifier: GPL-3.0-or-later
//
// The first-run screen against folders built in a temp directory: empty folders with the names an install
// has, no game data.
#include "ui/screens/find_game.hpp"

#include "ui/desktop.hpp"
#include "ui/game_style.hpp"
#include "ui/language.hpp"
#include "ui/translation_file.hpp"

#include <doctest/doctest.h>
#include <filesystem>
#include <fstream>

using namespace rct3;
using namespace rct3::ui;
using namespace rct3::ui::screens::find_game;
namespace fs = std::filesystem;

namespace
{

    struct Folders
    {
        fs::path root = fs::temp_directory_path() / "rct3pp_find_game";

        Folders()
        {
            fs::remove_all(root);
            fs::create_directories(root / "game" / "GUI");
            fs::create_directories(root / "game" / "Style");
            fs::create_directories(root / "half" / "gui");
            std::ofstream(root / "file.txt") << "x";
        }
        ~Folders()
        {
            std::error_code ec;
            fs::remove_all(root, ec);
        }
    };

    void type(Desktop* desktop, std::u16string_view text)
    {
        KeyboardState keys;
        for (const char16_t c : text)
            keys.presses.push_back({ .key = Key::Character, .character = c });
        desktop->update({ }, &keys);
    }

    void press(Desktop* desktop, Key key)
    {
        const KeyboardState keys { .presses = { { .key = key } } };
        desktop->update({ }, &keys);
    }

} // namespace

TEST_CASE("the banner takes the room above the window, and goes when there is too little")
{
    const FindGameStyle style;
    SUBCASE("a tall screen")
    {
        const auto layout = screen_layout({ 0, 0, 1280, 1024 }, 600, 400, &style);
        CHECK(layout.banner.height() == style.most_banner_height);
        CHECK(layout.banner.width() == style.most_banner_height * style.banner_aspect);
        CHECK(layout.banner.x0 + layout.banner.x1 == doctest::Approx(1280).epsilon(0.01)); // Centred across
        CHECK(layout.window.y0 == layout.banner.y1 + style.margin);
        CHECK(layout.window.width() == 600);
        CHECK(layout.window.height() == 400);
        CHECK(layout.banner.y0 == doctest::Approx(1024 - layout.window.y1).epsilon(0.01)); // Centred down
    }
    SUBCASE("a short screen shrinks it")
    {
        const auto layout = screen_layout({ 0, 0, 1280, 720 }, 600, 450, &style);
        CHECK(layout.banner.height() == 720 - 450 - 3 * style.margin);
        CHECK(layout.window.y1 <= 720 - style.margin);
    }
    SUBCASE("too short leaves it out")
    {
        const auto layout = screen_layout({ 0, 0, 800, 480 }, 600, 440, &style);
        CHECK(layout.banner.empty());
        CHECK(layout.window.y0 == (480 - 440) / 2); // Centred alone
    }
    SUBCASE("a narrow screen keeps its shape")
    {
        const auto layout = screen_layout({ 0, 0, 400, 1024 }, 380, 400, &style);
        CHECK(layout.banner.width() == doctest::Approx(400 - 2 * style.margin));
        CHECK(layout.banner.width() == doctest::Approx(layout.banner.height() * style.banner_aspect));
    }
}

TEST_CASE("each folder typed is checked, and only an install can be accepted")
{
    const Folders folders;
    const auto strings = own_strings(kDefaultLanguage);
    REQUIRE(strings);
    const auto style = game_skins::find_game_style(&builtin_palette());
    const std::vector<config::game::InstallCandidate> looked_in = { { "/games/one", "a place" }, { "/games/two", "another" } };
    const fs::path empty;
    Desktop desktop;
    auto& window = desktop.root().add<FindGameWindow>("find_game", &style, &*strings, looked_in, config::game::InstallProblem { }, &empty);
    desktop.layout({ 0, 0, 1024, 768 });
    desktop.update({ });
    desktop.set_keyboard_focus(&window.folder_box());

    CHECK_FALSE(window.checked());
    CHECK_FALSE(window.continue_button().enabled);
    CHECK(window.result().text.empty());
    REQUIRE(desktop.root().find("find_game/content/places"));

    SUBCASE("a folder that is not there")
    {
        type(&desktop, u"/games/rct3");
        CHECK(window.folder_box().text == u"/games/rct3");
        CHECK(window.result().text == u"This folder does not exist.");
        CHECK_FALSE(window.continue_button().enabled);
        press(&desktop, Key::Enter);
        CHECK_FALSE(window.take_accepted());
    }
    SUBCASE("a file, then a folder without Style")
    {
        const fs::path file = folders.root / "file.txt";
        window.set_folder(&file);
        CHECK(window.result().text == u"This is a file, not a folder.");
        const fs::path half = folders.root / "half";
        window.set_folder(&half);
        CHECK(window.result().text.starts_with(u"This folder has no Style folder"));
        CHECK_FALSE(window.continue_button().enabled);
    }
    SUBCASE("an install, accepted by Enter in the box")
    {
        const fs::path game = folders.root / "game";
        window.set_folder(&game);
        CHECK(window.checked());
        CHECK(window.result().text == u"The game is in this folder.");
        CHECK(window.continue_button().enabled);
        press(&desktop, Key::Enter);
        const auto accepted = window.take_accepted();
        REQUIRE(accepted);
        CHECK(accepted->root() == game);
        CHECK_FALSE(window.take_accepted()); // Once
    }
    SUBCASE("an install, accepted by Continue")
    {
        const fs::path game = folders.root / "game";
        window.set_folder(&game);
        window.continue_button().click();
        desktop.update({ });
        CHECK(window.take_accepted());
    }
    SUBCASE("Escape leaves")
    {
        press(&desktop, Key::Escape);
        CHECK(window.take_quit());
        CHECK_FALSE(window.take_quit());
        CHECK(desktop.root().find("find_game")); // The window stays for the owner to take down
    }
    SUBCASE("Choose is reported, and shows while the system's window is open")
    {
        const auto found = desktop.root().find_as<widgets::Button>("find_game/content/choose");
        REQUIRE(found);
        widgets::Button& choose = *found;
        choose.click();
        desktop.update({ });
        CHECK(window.take_choose());
        window.set_choosing(true);
        CHECK_FALSE(choose.enabled);
        CHECK(choose.text == u"Choosing...");
        window.set_choosing(false);
        CHECK(choose.enabled);
    }
}
