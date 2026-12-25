// SPDX-License-Identifier: GPL-3.0-or-later
//
// The game's keys in a park. The reset key takes the camera back to the view the park opened with. One key, one
// effect: a camera key moves the camera, but once the construction panel's piece list was clicked it has the
// keyboard, and the same key only goes to the list; Escape still puts the panel away.
//
//   ./nob script scripts/tests/game_keys.ts -- --no-intro --no-audio --seed 1

export {};

const kKind = "Corkscrew";

await park.open("Campaigns/Base/BlankLandscape.dat");
await until(() => ui.find("tools/Paths/Obj_Paths") !== undefined && build.flatRides() !== undefined, 1200, "tools");

/** How far the camera's target moves while `key` is held for a few frames. */
async function moved(key: string): Promise<number> {
    const [x0, , z0] = camera.view().target;
    keys.hold(key, true);
    await frames(20);
    keys.hold(key, false);
    await frames(2);
    const [x1, , z1] = camera.view().target;
    return Math.hypot(x1 - x0, z1 - z0);
}

const opened = camera.view().target;
expect((await moved("D")) > 0, "D to move the camera with nothing focused");
keys.press("R");
await frames(2);
const reset = camera.view().target;
expect(
    Math.hypot(reset[0] - opened[0], reset[2] - opened[2]) < 0.01,
    "R to take the camera back to where the park opened",
);

expect(build.pick(`tracks/coasters/${kKind}/${kKind}`, kKind, "designs"), `a ${kKind} coaster to build`);
await until(() => ui.find("design_browser") !== undefined, 600, "the designs window");
await frames(3);
await ui.click("design_browser/content/build");
await frames(10);
const { width, height } = map.size();
const at = { col: Math.floor(width / 2) - 10, row: Math.floor(height / 2) };
camera.look({ col: at.col + 6, row: at.row + 0.5 }, { col: at.col + 6, row: at.row + 24, up: 22 });
await frames(5);
const p = must(map.screen(at.col, at.row), `tile ${at.col}, ${at.row} in sight`);
pointer.move(p.x, p.y);
await frames(10);
await pointer.click(p.x, p.y);
await until(() => ui.find("placing/body/construction/list") !== undefined, 300, "the construction panel");

expect((await moved("D")) > 0, "D to move the camera with nothing focused");
const list = must(ui.find("placing/body/construction/list"), "the piece list shown");
await pointer.click(list.x, list.top + 0.03);
await frames(2);
const piece = build.construction()?.piece;
expect((await moved("D")) === 0, "D to leave the camera be while the piece list has the keyboard");
keys.press("Down");
await frames(2);
expect((await moved("Down")) === 0, "Down to step the list, not move the camera");
log("piece", piece, "then", build.construction()?.piece);
expect(build.construction()?.piece !== piece, "Down to step the piece list");
keys.press("Escape");
await frames(3);
expect(
    ui.find("placing/body/construction/list") === undefined,
    "Escape to put the panel away while the list has the keyboard",
);
build.stop();

// The keys page shows the commands not built yet greyed. Screenshot: the pointer light and flattening rows.
const files = `tools/Files/${must(ui.children("tools/Files"), "tools/Files shown")[0]}`;
if (!ui.find("tools/Files/File_GameOptions")) await ui.click(files);
await until(() => ui.find("tools/Files/File_GameOptions") !== undefined, 120, "the files menu");
await ui.click("tools/Files/File_GameOptions");
await until(() => ui.find("options") !== undefined, 120, "the options window");
await ui.click("options/content/File_GameOptions_Keyboard");
await frames(4);
const rows = "options/content/GameOptionsDialog_KeyBindingsHelp/key_list/view/content";
await scroll_to(`${rows}/KeySetting_FlattenTerrain`);
await frames(2);
expect(ui.find(`${rows}/KeySetting_TogglePointerLight`)?.disabled === true, "the pointer light row greyed");
await screenshot("keys_not_built");
