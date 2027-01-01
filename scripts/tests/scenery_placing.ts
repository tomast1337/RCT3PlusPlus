// SPDX-License-Identifier: GPL-3.0-or-later
//
// Places scenery as a player would, on the game's blank landscape, beside the road in from the entrance:
// - a wall goes on the edge of its tile nearest the pointer, whichever way the player turned it, its price over
//   its ghost;
// - one pointed at where a wall already stands is refused, and with Shift it climbs onto the wall's top;
// - with Ctrl held the next item goes at the height of the one placed last, or of the one Ctrl went down over;
// - trees planted in a park with none grow woods beyond the map's edge too;
// - the placing panel's first tab opens the item's list again rolled to it, and the panel shows the item the pointer is on there.
//
//   ./nob script scripts/tests/scenery_placing.ts -- --no-audio

export {};

await park.open("Campaigns/Base/BlankLandscape.dat");
await until(
    () => ui.find("tools/Paths/Obj_Paths") !== undefined && build.flatRides() !== undefined,
    1200,
    "the build lists",
);
const paths = map.paths();
const gate = paths.reduce((a, b) => (b.row > a.row ? b : a));
// Grass beside the road, a few tiles in.
const col = gate.col + 2;
const row = gate.row - 4;
camera.look({ col: col + 0.5, row: row + 0.5 }, { col: col + 0.5, row: row + 9.5, up: 20 });
await frames(3);

type Placing = NonNullable<ReturnType<typeof build.placing>>;
/** What placing shows with the pointer resting on point `c`, `r` of the map, in tiles. */
async function hover(c: number, r: number): Promise<{ x: number; y: number; placing: Placing }> {
    const at = map.screen(c, r);
    expect(at !== undefined, `point ${c},${r} in sight`);
    pointer.move(at!.x, at!.y);
    await frames(3);
    const placing = build.placing();
    expect(placing !== undefined, "something placing");
    return { ...at!, placing: placing! };
}

expect(build.pick("Style/Vanilla/Style", "STD4BrickWall3h"), "a brick wall in the scenery lists");
await frames(2);
// Each edge in turn, numbered as turns go: -X, +Z, +X, -Z.
const edges: [number, number][] = [
    [0.1, 0.5],
    [0.5, 0.9],
    [0.9, 0.5],
    [0.5, 0.1],
];
for (const [turns, [dc, dr]] of edges.entries()) {
    const { placing } = await hover(col + dc, row + dr);
    log("wall at", dc, dr, "turns", placing.site?.turns, placing.problem);
    expect(
        placing.site?.turns === turns,
        `the wall on edge ${turns} with the pointer at ${dc},${dr}, not ${placing.site?.turns}`,
    );
    expect(placing.problem === "none", `the wall placeable on edge ${turns}, not ${placing.problem}`);
}
const first = await hover(col + 0.1, row + 0.5);
const ground = first.placing.site!.height;
expect(first.placing.price > 0, `the wall's price shown, not ${first.placing.price}`);
await screenshot("ghost_fits");
await pointer.click(first.x, first.y);
const again = await hover(col + 0.1, row + 0.5);
expect(
    again.placing.problem === "blocked",
    `a second wall refused where the first stands, not ${again.placing.problem}`,
);
await screenshot("ghost_refused");
pointer.shift(true);
await frames(3);
const raised = await hover(col + 0.1, row + 0.5);
log("with Shift", raised.placing.problem, "height", raised.placing.site?.height, "from", ground);
expect(raised.placing.problem === "none", `the wall raised with Shift onto the first, not ${raised.placing.problem}`);
expect(raised.placing.site!.height > ground, "the raised wall above the first");
await pointer.click(raised.x, raised.y);
pointer.shift(false);
build.stop();
await frames(2);
await screenshot("walls");

// The park has no trees, so nothing grows beyond its edge until some are planted.
const size = map.size();
const edge = { col: size.width / 2, row: -4 };
camera.look(edge, { col: size.width / 2, row: 30, up: 40 });
await frames(10);
await screenshot("edge_before");
camera.look({ col: col + 0.5, row: row + 0.5 }, { col: col + 0.5, row: row + 9.5, up: 20 });
await frames(3);
expect(build.pick("Style/Vanilla/Style", "Common_Linden_2"), "a tree in the scenery lists");
await frames(2);
for (let i = 0; i < 3; ++i) {
    const tree = await hover(col + 0.5, row - 2.5 - 2 * i);
    expect(tree.placing.problem === "none", `tree ${i} placeable, not ${tree.placing.problem}`);
    await pointer.click(tree.x, tree.y);
}
// With Ctrl held the next one goes at the height of the one placed last: here one raised with Shift.
const lifting = await hover(col + 0.5, row - 8.5);
pointer.shift(true);
await frames(2);
pointer.move(lifting.x, lifting.y - 0.05);
await frames(3);
const lifted = build.placing()!.site!.height;
expect(lifted > lifting.placing.site!.height, "a tree raised with Shift");
await pointer.click(lifting.x, lifting.y - 0.05);
pointer.shift(false);
await frames(2);
pointer.control(true);
const held = await hover(col + 2.5, row - 2.5);
log("with Ctrl", held.placing.site?.height, "after one placed at", lifted);
expect(
    held.placing.site?.height === lifted,
    `with Ctrl at the raised tree's height ${lifted}, not ${held.placing.site?.height}`,
);
await screenshot("ctrl_held");
pointer.control(false);
await frames(2);
// Ctrl going down over a tree on the ground takes that tree's height instead.
const on_tree = await hover(col + 0.5, row - 2.5);
pointer.move(on_tree.x, on_tree.y - 0.03);
await frames(3);
pointer.control(true);
await frames(2);
expect(build.placing()?.held === 0, `the ground tree's height held, not ${build.placing()?.held}`);
const taken = await hover(col + 2.5, row - 2.5);
expect(
    taken.placing.site?.height === on_tree.placing.site?.height,
    `with Ctrl at the ground tree's height ${on_tree.placing.site?.height}, not ${taken.placing.site?.height}`,
);
pointer.control(false);
// The placing panel's first tab, its list's picture, opens the list again with the tree marked; pointing at another
// item there shows that one in the panel until the pointer leaves it.
const rows = "build_list/content/list/view/content";
if (ui.find("build_list/close")) await ui.click("build_list/close");
await frames(2);
expect(
    build.placing()?.shown.endsWith("/Common_Linden_2") === true,
    `the panel shows the tree, not ${build.placing()?.shown}`,
);
await ui.click("placing/Obj_Scenery_TreesNPlants");
await until(() => ui.find(`${rows}/Common_Linden_2`) !== undefined, 120, "the tree's list opened again at the tree");
await frames(2);
// The list rolls to the marked tree, so its row is in view.
const view = must(ui.find("build_list/content/list/view"), "the list's view");
const inView = (name: string) => {
    const r = ui.find(`${rows}/${name}`);
    return r !== undefined && r.top >= view.top && r.bottom <= view.bottom;
};
await until(() => inView("Common_Linden_2"), 30, "the tree's row rolled into view");
await screenshot("list_again");
const other = must(
    must(ui.children(rows), "the list's rows").find((name) => name !== "Common_Linden_2" && inView(name)),
    "another item in view in the list",
);
const at = must(ui.find(`${rows}/${other}`), `${other} shown`);
pointer.move(at.x, at.y);
await frames(3);
log("pointing at", other, "panel shows", build.placing()?.shown);
expect(
    build.placing()?.shown.endsWith(`/${other}`) === true,
    `the panel shows ${other}, not ${build.placing()?.shown}`,
);
await screenshot("list_hover");
await hover(col + 2.5, row - 2.5);
expect(
    build.placing()?.shown.endsWith("/Common_Linden_2") === true,
    `the panel back to the tree, not ${build.placing()?.shown}`,
);
build.stop();
camera.look(edge, { col: size.width / 2, row: 30, up: 40 });
await frames(10);
await screenshot("edge_after");
quit(0);
