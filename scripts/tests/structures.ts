// SPDX-License-Identifier: GPL-3.0-or-later
//
// The scenery menu's structure tools on the game's blank landscape. A tree and a wall are put down; a drag over
// their tiles marks them, and the panel saves what stands there as a structure under the name offered. The
// list of structures shows it; picked, it follows the pointer, turns a quarter with the panel's button, and a
// click builds both items again, and a park with money pays what they cost together. The tool stays out for another.
// Marked again, the panel's move button picks the first two up together and sets them down elsewhere for nothing,
// once; its copy button places copies of them, the tool out for another.
//
//   RCT3PP_DATA=<an empty folder> ./nob script scripts/tests/structures.ts -- --no-audio

export {};

/** How many shown objects there are of `symbol`. */
function count(symbol: string): number {
    return map.objects().filter((o) => o.symbol === symbol).length;
}

await park.open("Campaigns/Base/BlankLandscape.dat");
await until(
    () => ui.find("tools/Paths/Obj_Paths") !== undefined && build.flatRides() !== undefined,
    1200,
    "the build lists",
);
const gate = map.paths().reduce((a, b) => (b.row > a.row ? b : a));
const col = gate.col + 3;
const row = gate.row - 6;
camera.look({ col: col + 1.5, row: row + 0.5 }, { col: col + 1.5, row: row + 12.5, up: 25 });
await frames(3);

/** Picks `symbol` and puts one down at point `c`, `r` of the map. */
async function place(symbol: string, c: number, r: number): Promise<void> {
    expect(build.pick("Style/Vanilla/Style", symbol), `${symbol} in the scenery lists`);
    await frames(2);
    const at = must(map.screen(c, r), `tile ${c}, ${r} in sight`);
    pointer.move(at.x, at.y);
    await frames(3);
    expect(build.placing()?.problem === "none", `${symbol} placeable at ${c},${r}, not ${build.placing()?.problem}`);
    await pointer.click(at.x, at.y);
    build.stop();
    await frames(2);
}
const symbols = ["Common_Linden_2", "STD4BrickWall3h"];
await place(symbols[0], col + 0.5, row + 0.5);
await place(symbols[1], col + 1.1, row + 0.5);
const before = symbols.map(count);

// Picking out: the scenery menu's structures item opens its smaller menu; a drag marks the two tiles.
await ui.click("tools/Scenery/Obj_Scenery");
await ui.click("tools/Scenery/SavedSelection_SubMenu");
await ui.click("tools/Scenery/SavedSelection_Grab");
await frames(2);
expect(ui.find("structure_grab") !== undefined, "the picking out panel");
const from = must(map.screen(col + 0.5, row + 0.5), `tile ${col + 0.5}, ${row + 0.5} in sight`);
const to = must(map.screen(col + 1.5, row + 0.5), `tile ${col + 1.5}, ${row + 0.5} in sight`);
await pointer.drag([from.x, from.y], [to.x, to.y], 6);
await frames(3);
expect(structures.marked() === 2, `two tiles marked, not ${structures.marked()}`);
await screenshot("structure_marks");
await ui.click("structure_grab/SavedSelectionGrabber_SaveIcon");
await until(() => ui.find("structure_files") !== undefined, 120, "the save window");
await ui.click("structure_files/content/open");
await until(() => ui.find("structure_files") === undefined, 120, "the save window to close");

// Placing: the list shows the structure saved; picked, it follows the pointer.
await ui.click("tools/Scenery/SavedSelection_List");
const first = "structure_files/content/list/view/content/row0";
await until(() => ui.find(first) !== undefined, 120, "the structure in the list");
await frames(3);
await screenshot("structure_list");
await ui.click(first);
await ui.click("structure_files/content/open");
await until(() => structures.placing() !== undefined, 120, "the structure to place");
const site = { col: col + 1, row: row + 4 };
const at = must(map.screen(site.col + 0.5, site.row + 0.5), `tile ${site.col + 0.5}, ${site.row + 0.5} in sight`);
pointer.move(at.x, at.y);
await frames(3);
await ui.click("structure_place/IconAttractionEditorRotate");
pointer.move(at.x, at.y);
await frames(3);
const placing = structures.placing()!;
log("placing", JSON.stringify(placing));
expect(
    placing.items === 2 && placing.turns === 1,
    `both items, turned once (${placing.items} items, ${placing.turns} turns)`,
);
expect(placing.problem === "none" && placing.affordable, `room for it, not ${placing.problem}`);
expect(placing.cost > 0, "a price for the two items");
const cash = park.cash();
await pointer.click(at.x, at.y);
await frames(3);
for (let i = 0; i < symbols.length; ++i)
    expect(count(symbols[i]) === before[i] + 1, `one more ${symbols[i]}, not ${count(symbols[i]) - before[i]}`);
// The landscape is a park without money; one with money pays the cost.
if (cash !== undefined)
    expect(park.cash() === cash - placing.cost, `${placing.cost} paid, not ${cash - (park.cash() ?? 0)}`);
// Turned a quarter, the two items stand one above the other along the rows, on the tile pointed at and next to it.
const built = map
    .objects()
    .filter((o) => symbols.includes(o.symbol) && Math.abs(o.col - site.col) <= 2 && Math.abs(o.row - site.row) <= 2);
expect(
    built.length === 2 && built[0].col === built[1].col && Math.abs(built[0].row - built[1].row) === 1,
    `the two turned along the rows: ${JSON.stringify(built)}`,
);
expect(structures.placing() !== undefined, "the tool still out for another");
pointer.move(at.x + 40, at.y);
await frames(3);
await screenshot("structure_turned");
// The first Escape shuts the tool menu left open, the next puts the tool away.
for (let i = 0; i < 3 && structures.placing() !== undefined; ++i) {
    keys.press("Escape");
    await frames(2);
}
expect(structures.placing() === undefined, "the placing tool put away");

/** Takes out the picking out tool, opening the menus it is in when they are shut. */
async function grab(): Promise<void> {
    if (!ui.find("tools/Scenery/SavedSelection_Grab")) {
        if (!ui.find("tools/Scenery/SavedSelection_SubMenu")) await ui.click("tools/Scenery/Obj_Scenery");
        await ui.click("tools/Scenery/SavedSelection_SubMenu");
    }
    await ui.click("tools/Scenery/SavedSelection_Grab");
    await frames(2);
    expect(ui.find("structure_grab") !== undefined, "the picking out panel again");
}
/** The two items on row `r`, from column `c` on to `c` + 3. */
const on_row = (c: number, r: number) =>
    map.objects().filter((o) => symbols.includes(o.symbol) && o.row === r && o.col >= c && o.col <= c + 3);
/** Marks the tiles from (`c0`, `r`) to (`c1`, `r`). */
async function mark(c0: number, c1: number, r: number): Promise<void> {
    const a = must(map.screen(c0 + 0.5, r + 0.5), `tile ${c0}, ${r} in sight`);
    const b = must(map.screen(c1 + 0.5, r + 0.5), `tile ${c1}, ${r} in sight`);
    await pointer.drag([a.x, a.y], [b.x, b.y], 6);
    await frames(3);
}

// Moving: the first two marked and picked up, their ghost free, set down three tiles on and a row nearer.
await grab();
await mark(col, col + 1, row);
await ui.click("structure_grab/Staff_MovePincerLarge");
await until(() => structures.placing() !== undefined, 120, "the marked items to move");
const move_to = must(map.screen(col + 4.5, row + 1.5), "the tiles to move them to in sight");
pointer.move(move_to.x, move_to.y);
await frames(3);
const moving = structures.placing()!;
log("moving", JSON.stringify(moving));
expect(moving.items === 2 && moving.cost === 0, `both items, for nothing (${moving.items} items, ${moving.cost})`);
expect(moving.problem === "none", `room to move them, not ${moving.problem}`);
const cash_moving = park.cash();
await pointer.click(move_to.x, move_to.y);
await frames(3);
expect(on_row(col, row).length === 0, `nothing left where they stood: ${JSON.stringify(on_row(col, row))}`);
const moved = on_row(col + 2, row + 1);
expect(moved.length === 2, `the two set down where they were moved: ${JSON.stringify(moved)}`);
expect(park.cash() === cash_moving, "moving them cost nothing");
expect(structures.placing() === undefined, "the tool put away once they are set down");
await screenshot("structure_moved");

// Copying: the moved two marked, copies of them placed on a row nearer still, paid for, the tool out for another.
const cols = moved.map((o) => o.col);
await grab();
await mark(Math.min(...cols), Math.max(...cols), row + 1);
await ui.click("structure_grab/SavedSelection_List");
await until(() => structures.placing() !== undefined, 120, "the marked items to copy");
const copy_to = must(map.screen(col + 4.5, row + 7.5), "the tiles to copy them to in sight");
pointer.move(copy_to.x, copy_to.y);
await frames(3);
const copying = structures.placing()!;
expect(copying.items === 2 && copying.cost === placing.cost, `both items, priced (${copying.items}, ${copying.cost})`);
const before_copy = symbols.map(count);
await pointer.click(copy_to.x, copy_to.y);
await frames(3);
for (let i = 0; i < symbols.length; ++i)
    expect(
        count(symbols[i]) === before_copy[i] + 1,
        `a copy of ${symbols[i]}, not ${count(symbols[i]) - before_copy[i]}`,
    );
expect(on_row(col + 2, row + 1).length === 2, "the copied two still where they stood");
expect(structures.placing() !== undefined, "the tool still out for another copy");
pointer.move(copy_to.x + 40, copy_to.y);
await frames(3);
await screenshot("structure_copied");
quit(0);
