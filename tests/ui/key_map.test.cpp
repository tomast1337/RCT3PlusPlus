// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/key_map.hpp"

#include "core/types.hpp"

#include <doctest/doctest.h>

using namespace rct3::ui;

namespace
{
    KeyboardState pressed(std::initializer_list<KeyPress> presses)
    {
        KeyboardState keyboard;
        keyboard.presses = presses;
        return keyboard;
    }

    bool same(const KeyPress* a, const KeyPress* b)
    {
        return a->key == b->key && a->shift == b->shift && a->control == b->control && a->character == b->character;
    }
} // namespace

TEST_CASE("the table follows the commands")
{
    const auto table = commands_table();
    REQUIRE(table.size() == kCommandCount);
    for (usize i = 0; i < table.size(); ++i)
        CHECK(static_cast<usize>(table[i].command) == i);
}

TEST_CASE("the usual keys arrive as the presses the widgets know")
{
    const KeyMap map;
    const KeyboardState keyboard = pressed(
        {
            { Key::PageDown, false, true },
            { Key::Shortcut, false, true, U'c' },
            { Key::Delete, true, false },
            { Key::Character, false, false, U'q' },
            { Key::F12 },
        });
    const auto out = map.translate(&keyboard);
    REQUIRE(out.keyboard.presses.size() == 4);
    const KeyPress key_press { Key::Tab, false, true };
    CHECK(same(&out.keyboard.presses[0], &key_press));
    const KeyPress key_press_2 { Key::Copy };
    CHECK(same(&out.keyboard.presses[1], &key_press_2));
    const KeyPress key_press_3 { Key::Cut };
    CHECK(same(&out.keyboard.presses[2], &key_press_3));
    const KeyPress key_press_4 { Key::Character, false, false, U'q' };
    CHECK(same(&out.keyboard.presses[3], &key_press_4));
    CHECK(out.commands == std::vector { Command::DeveloperWindows });
}

TEST_CASE("a command's usual keys do nothing once it is moved")
{
    KeyMap map;
    map.bind(Command::Cancel, { Key::F4 });
    const KeyboardState keyboard = pressed({ { Key::Escape }, { Key::F4 }, { Key::Left, false, true } });
    const auto out = map.translate(&keyboard);
    REQUIRE(out.keyboard.presses.size() == 2);
    const KeyPress key_press { Key::Escape };
    CHECK(same(&out.keyboard.presses[0], &key_press));
    const KeyPress key_press_2 { Key::Left, false, true };
    CHECK(same(&out.keyboard.presses[1], &key_press_2)); // Not a command
}

TEST_CASE("binding keys takes them from other commands")
{
    KeyMap map;
    map.bind(Command::DefaultButton, { Key::Escape });
    CHECK(map.keys(Command::Cancel).empty());
    CHECK(map.command_of({ Key::Escape }) == Command::DefaultButton);
    const KeyboardState keyboard = pressed({ { Key::Escape }, { Key::Enter } });
    const auto out = map.translate(&keyboard);
    REQUIRE(out.keyboard.presses.size() == 1);
    const KeyPress key_press { Key::Enter };
    CHECK(same(&out.keyboard.presses[0], &key_press));
    map.reset();
    CHECK(map == KeyMap { });
}

TEST_CASE("the file keeps only what differs from the usual keys")
{
    CHECK(KeyMap { }.text() == "{}\n");
    KeyMap map;
    map.set_keys(Command::NextPage, { { Key::F6 }, { Key::Shortcut, U'n', true, false } });
    map.set_keys(Command::DeveloperWindows, { });
    const std::string text = map.text();
    CHECK(text == "{\n    \"next_page\": [\n        \"F6\",\n        \"Ctrl+N\"\n    ],\n    \"developer_windows\": []\n}\n");
    CHECK(KeyMap::parse(text) == map);
}

TEST_CASE("the file reports what it cannot read and keeps the rest")
{
    std::vector<rct3::config::FileProblem> problems;
    const KeyMap map = KeyMap::parse(R"({ "cancel": ["F4", "Space", 3], "nothing": ["F5"], "copy": "F6" })", problems);
    CHECK(map.keys(Command::Cancel) == std::vector { KeyCombo { Key::F4 } });
    CHECK(map.keys(Command::Copy) == KeyMap { }.keys(Command::Copy));
    CHECK(problems.size() == 4);
}

TEST_CASE("game keys come out besides the presses, which still reach the interface")
{
    const KeyMap map;
    CHECK(map.play_key(PlayCommand::NextRide) == KeyCombo { Key::Letter, U'n', false, true });
    const KeyboardState keyboard = pressed({ { Key::Letter, false, false, U'p' }, { Key::Character, false, false, U'p' }, { Key::Escape } });
    const auto out = map.translate(&keyboard);
    CHECK(out.play == std::vector { PlayCommand::TogglePause, PlayCommand::ExitGame });
    REQUIRE(out.keyboard.presses.size() == 2); // The letter only for the game; the text and the Escape go on
    CHECK(out.keyboard.presses[0].key == Key::Character);
    CHECK(out.keyboard.presses[1].key == Key::Escape);
}

TEST_CASE("binding a game key takes it from other game commands only, and fixed keys stay")
{
    KeyMap map;
    map.bind_play(PlayCommand::ResetCamera, KeyCombo { Key::Letter, U'p' });
    CHECK_FALSE(map.play_key(PlayCommand::TogglePause));
    map.bind_play(PlayCommand::ScreenSnapshot, KeyCombo { Key::F12 });
    CHECK(map.keys(Command::DeveloperWindows) == std::vector { KeyCombo { Key::F12 } });
    map.bind_play(PlayCommand::FlattenTerrain, KeyCombo { Key::F3 });
    CHECK_FALSE(map.play_key(PlayCommand::FlattenTerrain));
    CHECK(play_command_info(PlayCommand::FlattenTerrain).fixed == u"Alt");

    const KeyMap read = KeyMap::parse(map.text());
    CHECK(read == map);
    CHECK(map.text().find("\"toggle_pause\": []") != std::string::npos);
    map.reset();
    CHECK(map == KeyMap { });
}
