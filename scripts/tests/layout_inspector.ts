// SPDX-License-Identifier: GPL-3.0-or-later
//
// The layout inspector, asked for with --layout-inspector: the list of parts, each built alone in the frame
// when picked with Down, the widget under the pointer and the one clicked told by path, kind and rectangle, a
// part its screen builds noted instead of shown, a changed file built again with the pick kept, and a file
// turned away told on screen over the arrangement before it.
//
//   ./nob script scripts/tests/layout_inspector.ts -- --no-intro --no-audio --seed 1 --layout-inspector
//
// Without --layout-inspector there is nothing to look at, and the script says so and ends.

export {};

const text = (path: string) => ui.find(path)?.text ?? "";
for (let i = 0; i < 600 && ui.find("inspector/part") === undefined; ++i) await frames(1);
await frames(3);
if (ui.find("inspector/part") === undefined) {
    log("not started with --layout-inspector: nothing checked");
    quit(0);
    await frames(1);
}

// ── 1. The first part, built alone: a widget hovered, then picked ──
expect(text("inspector/part") === "Part: park.tool_row", `the first part is shown, not "${text("inspector/part")}"`);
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
expect(text("inspector/hover") === "Over: nothing", "nothing is hovered before the pointer comes");
pointer.move(at.x, at.y);
await frames(2);
expect(
    text("inspector/hover").startsWith(`Over: ${told}\n${leaf.kind}, `) && text("inspector/hover").endsWith(size),
    `the hovered widget is told: "${text("inspector/hover")}", wanted ${told}, a ${leaf.kind}, ${size}`,
);
expect(text("inspector/picked") === "Picked: nothing", "hovering picks nothing");
await pointer.click(at.x, at.y);
expect(text("inspector/picked").startsWith(`Picked: ${told}\n`), `the click picks: "${text("inspector/picked")}"`);
pointer.move(0.9, 0.3);
await frames(2);
expect(text("inspector/picked").startsWith(`Picked: ${told}\n`), "the pick stays when the pointer leaves");
await screenshot("tool_row_picked");

// ── 2. A changed file builds the part again at once, and the pick is kept ──
const larger = await ui.reloadLayout({
    "mine.json": JSON.stringify({ templates: { tool_button: { kind: "image_button", size: [56, 56] } } }),
});
expect(larger.problem === undefined, `the file was taken: ${larger.problem}`);
await frames(2);
expect(text("inspector/picked").startsWith(`Picked: ${told}\n`), "the pick is kept through a build");
expect(!text("inspector/picked").endsWith(size), `the picked widget changed size: "${text("inspector/picked")}"`);
await screenshot("tool_row_larger");

// ── 3. A file turned away is told on screen, over the last arrangement that built ──
expect(ui.find("stage_glass/problem") === undefined, "no problem is told while the files are good");
const wrong = await ui.reloadLayout({ "wrong.json": JSON.stringify({ "park.nothing": {} }) });
expect(wrong.problem !== undefined, "the file is turned away");
await frames(2);
expect(
    text("stage_glass/problem/text").includes("no part named park.nothing"),
    `the problem is told on screen: "${text("stage_glass/problem/text")}"`,
);
expect(!text("inspector/picked").endsWith(size), "the arrangement before the file stays");
expect((ui.children("stage")?.length ?? 0) === 1, "the part is still shown");
await screenshot("file_turned_away");
const back = await ui.reloadLayout({ "mine.json": "", "wrong.json": "" });
expect(back.problem === undefined, `the built-in arrangement is read again: ${back.problem}`);
await frames(2);
expect(ui.find("stage_glass/problem") === undefined, "the problem goes with the file");
expect(text("inspector/picked").endsWith(size), "the tool row is as built in again");

// ── 4. Down through every part: each is built alone, or noted as built by its screen ──
const shots = ["park.bar", "dialogs.about", "options.dialog", "management.staff", "build.picker", "build.track"];
let built = 1;
let noted = 0;
for (let i = 0; i < 100; ++i) {
    const before = text("inspector/part");
    keys.press("Down");
    await frames(3);
    const part = text("inspector/part").slice("Part: ".length);
    if (text("inspector/part") === before) break;
    const note = text("stage_glass/note");
    const shown = ui.children("stage")?.length ?? 0;
    if (note === "") {
        expect(shown === 1, `${part} is built in the frame`);
        ++built;
    } else {
        expect(note.includes("built by its screen, not shown here"), `${part} has its note: "${note}"`);
        expect(shown === 0, `${part} leaves the frame empty`);
        if (noted++ === 0) await screenshot("built_by_its_screen");
    }
    expect(text("inspector/picked") === "Picked: nothing", `${part} starts with nothing picked`);
    log(`${part}: ${note === "" ? "built" : "noted"}`);
    if (shots.includes(part)) await screenshot(part.replace(".", "_"));
}
log(`${built} parts built, ${noted} noted`);
expect(built > 10, "most parts are built alone");
expect(noted > 0, "a part its screen builds is noted");

keys.press("Home");
await frames(3);
expect(text("inspector/part") === "Part: park.tool_row", "Home goes back to the first part");
