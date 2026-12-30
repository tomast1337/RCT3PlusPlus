// SPDX-License-Identifier: GPL-3.0-or-later
//
// The layout inspector, asked for with --layout-inspector: every part built alone in the frame when gone to with
// Down, the widget under the pointer and the one clicked told by path, kind and rectangle, a part its screen
// builds noted instead of shown, a changed file built again with the pick kept, and a file turned away told by
// its name over the arrangement before it. Its list and what it tells are in developer windows, read here with
// ui.layoutInspector().
//
//   ./nob script scripts/tests/layout_inspector.ts -- --no-intro --no-audio --seed 1 --layout-inspector
//
// Without --layout-inspector there is nothing to look at, and the script says so and ends.

export {};

for (let i = 0; i < 600 && ui.layoutInspector() === undefined; ++i) await frames(1);
// The developer windows dock around the frame over the first frames.
await frames(5);
if (ui.layoutInspector() === undefined) {
    log("not started with --layout-inspector: nothing checked");
    quit(0);
    await frames(1);
}
const shown = () => must(ui.layoutInspector(), "the layout inspector");

// ── 1. The first part, built alone: a widget hovered, then picked ──
expect(shown().part === "park.tool_row", `the first part is shown, not "${shown().part}"`);
expect(shown().parts.length > 20 && shown().parts[0].name === "park.tool_row", "the parts are listed");
const stage = must(ui.tree("stage"), "the frame");
expect(Math.abs(stage.rect[2] - stage.rect[0] - 1280) < 1e-3, "the frame is 1280 units wide");
expect(Math.abs(stage.rect[3] - stage.rect[1] - 720) < 1e-3, "and 720 high");
const row = must(stage.children?.[0], "the tool row in the frame");
let leaf = row;
while (leaf.children?.length) leaf = leaf.children[0];
// A widget is told from its part down; where it is on screen comes from its rectangle, in the desktop's units.
const told = `park.tool_row${leaf.path.slice(row.path.length)}`;
const desktop = must(ui.tree(""), "the desktop").rect;
const at = {
    x: (leaf.rect[0] + leaf.rect[2]) / 2 / (desktop[2] - desktop[0]),
    y: (leaf.rect[1] + leaf.rect[3]) / 2 / (desktop[3] - desktop[1]),
};
const size = `(${leaf.rect[2] - leaf.rect[0]} x ${leaf.rect[3] - leaf.rect[1]})`;
expect(shown().hovered === "Over: nothing", "nothing is hovered before the pointer comes");
pointer.move(at.x, at.y);
await frames(2);
expect(
    shown().hovered.startsWith(`Over: ${told}\n${leaf.kind}, `) && shown().hovered.endsWith(size),
    `the hovered widget is told: "${shown().hovered}", wanted ${told}, a ${leaf.kind}, ${size}`,
);
expect(shown().picked === "Picked: nothing", "hovering picks nothing");
await pointer.click(at.x, at.y);
expect(shown().picked.startsWith(`Picked: ${told}\n`), `the click picks: "${shown().picked}"`);
pointer.move(0.9, 0.3);
await frames(2);
expect(shown().picked.startsWith(`Picked: ${told}\n`), "the pick stays when the pointer leaves");
await screenshot("tool_row_picked");

// ── 2. A changed file builds the part again at once, and the pick is kept ──
const larger = await ui.reloadLayout({
    "mine.json": JSON.stringify({ templates: { tool_button: { kind: "image_button", size: [56, 56] } } }),
});
expect(larger.problem === undefined, `the file was taken: ${larger.problem}`);
await frames(2);
expect(shown().picked.startsWith(`Picked: ${told}\n`), "the pick is kept through a build");
expect(!shown().picked.endsWith(size), `the picked widget changed size: "${shown().picked}"`);
await screenshot("tool_row_larger");

// ── 3. A file turned away is told on screen, over the last arrangement that built ──
expect(shown().problem === undefined, "no problem is told while the files are good");
const wrong = await ui.reloadLayout({ "wrong.json": JSON.stringify({ "park.nothing": {} }) });
expect(wrong.problem !== undefined, "the file is turned away");
await frames(2);
expect(
    shown().problem === "wrong.json: no part named park.nothing",
    `the problem is told with the file's name alone: "${shown().problem}"`,
);
expect(!shown().picked.endsWith(size), "the arrangement before the file stays");
expect((ui.children("stage")?.length ?? 0) === 1, "the part is still shown");
await screenshot("file_turned_away");
const back = await ui.reloadLayout({ "mine.json": "", "wrong.json": "" });
expect(back.problem === undefined, `the built-in arrangement is read again: ${back.problem}`);
await frames(2);
expect(shown().problem === undefined, "the problem goes with the file");
expect(shown().picked.endsWith(size), "the tool row is as built in again");

// ── 4. Down through every part: each is built alone, or noted as built by its screen ──
const shots = ["park.bar", "dialogs.about", "options.dialog", "management.staff", "build.picker", "build.track"];
let built = 1;
let noted = 0;
for (let i = 0; i < 100; ++i) {
    const before = shown().part;
    keys.press("Down");
    await frames(3);
    const part = shown().part;
    if (part === before) break;
    const note = ui.find("stage_glass/note")?.text ?? "";
    const held = ui.children("stage")?.length ?? 0;
    expect(shown().parts.find((p) => p.name === part)?.built === (note === ""), `${part} is listed as it is shown`);
    if (note === "") {
        expect(held === 1, `${part} is built in the frame`);
        ++built;
    } else {
        expect(note.includes("built by its screen, not shown here"), `${part} has its note: "${note}"`);
        expect(held === 0, `${part} leaves the frame empty`);
        if (noted++ === 0) await screenshot("built_by_its_screen");
    }
    expect(shown().picked === "Picked: nothing", `${part} starts with nothing picked`);
    log(`${part}: ${note === "" ? "built" : "noted"}`);
    if (shots.includes(part)) await screenshot(part.replace(".", "_"));
}
log(`${built} parts built, ${noted} noted`);
expect(built > 10, "most parts are built alone");
expect(noted > 0, "a part its screen builds is noted");

keys.press("Home");
await frames(3);
expect(shown().part === "park.tool_row", "Home goes back to the first part");
