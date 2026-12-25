// SPDX-License-Identifier: GPL-3.0-or-later
//
// The first-run screen, asked for with --find-game: where the game is looked for, the folder box with the
// folder the settings name (or the one found) and what is wrong with it, and Continue only for a complete
// install. A folder that does not exist is typed in and refused; the folder given as the script's argument,
// one holding gui and Style folders, is typed in and accepted. Escape then leaves.
//
//   ./nob script scripts/tests/find_game.ts -- --no-audio --find-game -- FOLDER
//
// The screen lists real folders: HOME, the program's folder and FOLDER all show in the screenshots.

export {};

const window = "find_game/content";
const text = (name: string) => ui.find(`${window}/${name}`)?.text ?? "";

await frames(10);
must(ui.find(`${window}/folder`), "the folder box");
expect(
    ui.find(`${window}/continue`)?.disabled === true || text("result") === "The game is in this folder.",
    "Continue waits for a folder that holds the game",
);
await screenshot("find_game");

// Whatever the box holds, replaced by a folder that is not there.
await ui.click(`${window}/folder`);
keys.press("Ctrl+A");
await frames(1);
keys.type("/games/rct3");
await frames(3);
expect(text("folder") === "/games/rct3", `the box holds what was typed, not ${text("folder")}`);
expect(text("result") === "This folder does not exist.", `a missing folder is refused, not "${text("result")}"`);
expect(ui.find(`${window}/continue`)?.disabled === true, "Continue is off for a missing folder");
keys.press("Enter");
await frames(2);
expect(ui.find(window) !== undefined, "Enter does not continue with a missing folder");
await screenshot("bad_folder");

const good = args()[0];
if (good) {
    keys.press("Ctrl+A");
    await frames(1);
    keys.type(good);
    await frames(3);
    expect(text("result") === "The game is in this folder.", `${good} is accepted, not "${text("result")}"`);
    expect(ui.find(`${window}/continue`)?.disabled !== true, "Continue is on for a good folder");
    await screenshot("good_folder");
} else log("no folder given: the accepted look is not shown");

keys.press("Escape");
await frames(5);
expect(false, "Escape leaves the program");
