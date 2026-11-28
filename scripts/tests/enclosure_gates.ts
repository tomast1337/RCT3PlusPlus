// SPDX-License-Identifier: GPL-3.0-or-later
//
// A safari ride's track through an animal enclosure. On the game's blank landscape a small enclosure is fenced,
// then a safari transport's station is laid beside it and a run of straights through it: where the track goes in
// and comes out the fence takes its gate piece in place of a panel. The view menu's walk view shows the pen's tiles
// all walkable, the low track across it too. Tested, the ride's cars open each gate as they
// come to it, and it shuts again behind them.
//
//   ./nob script scripts/tests/enclosure_gates.ts -- --no-audio

export {};

type Tile = { col: number; row: number };

await park.open("Campaigns/Base/BlankLandscape.dat");
await until(() => ui.find("tools/Paths/Obj_Paths") !== undefined && build.flatRides() !== undefined, 1200, "tools");
const { width, height } = map.size();
const centre = { col: Math.floor(width / 2), row: Math.floor(height / 2) };
camera.look(
    { col: centre.col + 0.5, row: centre.row + 0.5 },
    { col: centre.col + 0.5, row: centre.row + 14.5, up: 30 },
);
await frames(5);

// The enclosure, first: three by three, three tiles east of the middle, where the track will run through.
const a = { col: centre.col + 3, row: centre.row };
const gates = () =>
    map.objects().filter((o) => o.overlay.startsWith("Enclosures/Fences/") && o.symbol.endsWith("Gate"));
build.stop();
await frames(5);
expect(build.pick("Enclosures/Fences/Wood/Wood_Stub", "Wood"), "the wooden fence in the enclosure list");
pointer.move(...on_view(a.col, a.row - 1));
await frames(2);
pointer.press();
await frames(2);
pointer.move(...on_view(a.col + 2, a.row + 1));
await frames(3);
pointer.release();
await frames(10);
build.stop();
await frames(10);
expect(map.tile(a.col, a.row)!.enclosure >= 0, "the pen fenced");
expect(gates().length === 0, "no gate yet");

expect(build.pick("tracks/TrackedRides/SafariTransport/SafariTransport", "SafariTransport"), "a safari ride to build");
await until(() => build.construction() !== undefined, 600, "the construction panel");
await frames(10);
const ride = build.construction()!.ride;
const pieces = () => tracked(rides.list()[ride], "the ride").pieces;

// The station in the middle, then straights east through the pen.
const at = must(map.screen(centre.col, centre.row), `tile ${centre.col}, ${centre.row} in sight`);
pointer.move(at.x, at.y);
await frames(10);
let station = false;
for (let i = 0; i < 8 && !station; ++i) {
    const special = `placing/body/construction/special${i}`;
    if (ui.find(special) === undefined) continue;
    await ui.click(special);
    await frames(10);
    station = (build.construction()?.piece ?? "").toLowerCase().includes("station");
}
expect(station, "a station piece to start with");
await pointer.click(at.x, at.y);
await frames(30);
expect(pieces() === 1, "the station laid");
const run: Tile[] = [];
for (let n = 0; n < 7; ++n) {
    const next = build.construction()!.ghostAt!;
    run.push({ col: next.col, row: next.row });
    const before = pieces();
    for (let i = 0; i < 3 && pieces() === before; ++i) {
        await ui.click("placing/body/construction/AttractionEditor_IconCurve0");
        await frames(10);
    }
    expect(pieces() === before + 1, "a straight laid");
}
log("run", JSON.stringify(run));
expect(
    run.some((t) => t.col === a.col + 1 && t.row === a.row),
    "the run through the pen",
);
await ui.click("placing/body/construction/complete");
await until(
    () => build.construction()?.completing === false && (build.construction()?.proposed ?? 0) > 0,
    600,
    "a way back round to the station",
);
await ui.click("placing/body/construction/complete");
await frames(10);
build.stop();
await frames(10);

log("gates", JSON.stringify(gates().map((g) => [g.col, g.row, g.symbol])));
expect(gates().length === 2, `a gate where the track goes in and one where it comes out, not ${gates().length}`);
camera.look({ col: a.col + 0.5, row: a.row + 0.5 }, { col: a.col - 2, row: a.row + 3.5, up: 3.5 });
await frames(200); // Till what building cost has floated away
expect(
    map.gates().length === 2 && map.gates().every((g) => g.step === "shut"),
    `both gates shut, not ${JSON.stringify(map.gates())}`,
);
await screenshot("safari_gates");

// The view menu's walk view tints the pen's tiles: all walked on, the low track across it too.
const walk_view = "tools/View/AnimalWalkingGridOff";
if (ui.find(walk_view) === undefined)
    await ui.click(`tools/View/${must(ui.children("tools/View"), "tools/View shown")[0]}`);
await frames(4);
await ui.click(walk_view);
await frames(10);
for (let col = a.col; col <= a.col + 2; ++col)
    for (let row = a.row - 1; row <= a.row + 1; ++row)
        expect(
            map.tile(col, row)!.walkable === true,
            `tile ${col}, ${row} walked on, not ${JSON.stringify(map.tile(col, row))}`,
        );
expect(map.tile(a.col - 1, a.row)!.walkable === undefined, "no walk outside the pen");
await screenshot("walk_view");
await ui.click(walk_view);
await frames(4);

// Tested, its cars open each gate as they come to it, and it shuts again behind them.
expect(rides.setState(ride, "testing") == null, "the ride tested");
await until(() => map.gates().some((g) => g.step === "open"), 3600, "a gate opened for the cars");
await frames(20);
await screenshot("safari_gate_open");
await until(() => map.gates().every((g) => g.step === "shut"), 3600, "the gates shut behind them");
