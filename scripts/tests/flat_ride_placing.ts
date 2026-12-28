// SPDX-License-Identifier: GPL-3.0-or-later
//
// The round panel of a flat ride being placed, as in the game: the turn tab first, then its details, open at first
// (the name it will get, its tune, and a line saying why it may not stand where the pointer is), its colours when
// it has any to paint, and the levelling tabs. A name typed there and a tune picked there are the ride's once it stands. A stall's panel
// has its name too, without a tune or colours.
//
//   ./nob script scripts/tests/flat_ride_placing.ts -- --no-intro --no-audio --seed 1

export {};

await park.open("Campaigns/Base/BlankLandscape.dat");
await until(
    () =>
        ui.find("tools/Paths/Obj_Paths") !== undefined &&
        build.flatRides() !== undefined &&
        build.stalls() !== undefined,
    1200,
    "the build lists",
);
const item = must(
    build
        .flatRides()!
        .filter((i) => i.doors && !i.water)
        .sort((a, b) => a.width * a.length - b.width * b.length)[0],
    "a flat ride to place",
);
log(`placing ${item.symbol}, ${item.width} x ${item.length}`);
const paths = map.paths();
const gate = paths.reduce((a, b) => (b.row > a.row ? b : a));
const road = must(
    paths.find((p) => p.col === gate.col && p.row === gate.row - 4),
    "the road in from the entrance",
);
const col = road.col + 3;
const row = road.row - item.length - 3;
camera.look(
    { col: col + item.width / 2, row: row + item.length / 2 },
    { col: col + item.width / 2, row: row + item.length / 2 + 20, up: 50 },
);
await frames(5);
async function hover(c: number, r: number): Promise<{ x: number; y: number }> {
    const at = must(map.screen(c, r), `tile ${c},${r} in sight`);
    pointer.move(at.x, at.y);
    await frames(3);
    return at;
}

// 1. The tabs: turning, details open, colours, levelling.
expect(build.pick(item.overlay, item.symbol), "the ride picked");
await until(() => ui.find("placing/body/TT_AttractionDialogIconLabelButton") !== undefined, 120, "the details page");
await frames(2);
for (const tab of [
    "IconAttractionEditorRotate",
    "Guest_Rides",
    "TerrainFlattener_SmoothOff",
    "TerrainFlattener_SharpOff",
])
    expect(ui.find(`placing/${tab}`) !== undefined, `the ${tab} tab`);
expect(ui.find("placing/Guest_Rides")?.on === true, "the details page open at first");
const rotate = must(ui.find("placing/IconAttractionEditorRotate"), "the turn tab");
const details = must(ui.find("placing/Guest_Rides"), "the details tab");
log(
    "ring",
    ui
        .children("placing")!
        .map((c) => `${c} ${ui.find(`placing/${c}`)!.x.toFixed(3)},${ui.find(`placing/${c}`)!.y.toFixed(3)}`)
        .join("; "),
);
await screenshot("flat_ride_placing_ring");
expect(rotate.x < details.x, "the turn tab first round the ring");
const name = must(ui.find("placing/body/TT_AttractionDialogIconLabelButton")?.text, "the name box");
log("name", name);
expect(/ 1$/.test(name), `the name a first ride of its kind gets, not ${name}`);
expect(
    ui.find("placing/body/AttractionViewDialogMusicToolTip")?.text === ui.text("AttractionViewDialogNoMusic"),
    `no tune at first, not ${ui.find("placing/body/AttractionViewDialogMusicToolTip")?.text}`,
);

// 2. The status line says why it may not stand on the road, and nothing on grass.
await hover(road.col, road.row);
const refused = ui.find("placing/body/status_label")?.text ?? "";
log("on the road", refused);
expect(refused === ui.text("PlaceObject_Intersects"), `the road refusal told, not '${refused}'`);
await screenshot("flat_ride_placing_details");

// 3. A name and a tune, then placed: the ride takes them.
await ui.click("placing/body/TT_AttractionDialogIconLabelButton");
keys.press("Ctrl+A");
keys.type("Spinner by the gate");
keys.press("Enter");
await frames(3);
await ui.click("placing/body/AttractionViewDialogMusicToolTip");
await frames(3);
keys.press("End");
await frames(1);
keys.press("Enter");
await frames(3);
const tune = ui.find("placing/body/AttractionViewDialogMusicToolTip")?.text;
expect(tune !== ui.text("AttractionViewDialogNoMusic"), "a tune picked");
const at = await hover(col + ((item.width - 1) >> 1), row + ((item.length - 1) >> 1));
expect(ui.find("placing/body/status_label")?.text === "", "nothing told over the grass");
expect(build.placing()?.problem === "none", `placeable, not ${JSON.stringify(build.placing())}`);
await pointer.click(at.x, at.y);
await frames(5);
const ride = must(
    rides.list().find((r) => r.kind === "flat" && !r.demolished),
    "the placed ride",
);
log("placed", ride.name, ride.music);
expect(ride.name === "Spinner by the gate", `the typed name taken, not ${ride.name}`);
expect(ride.music !== "", "the picked tune taken");
// Its entrance is placed next, the panel showing the doors' looks, as when its window's entrance button is pressed.
expect(build.placing()?.step === "entrance", `the entrance placed next, not ${JSON.stringify(build.placing())}`);
await frames(3);
const doors = ui.children("placing/body") ?? [];
log("door looks", doors.join(", "));
expect(
    doors.length > 1 && ui.find("placing/body/status_label") === undefined,
    `the doors' looks to pick from, not ${doors}`,
);
await screenshot("flat_ride_placing_entrance");
build.stop();
await frames(3);

// 4. A stall: its name, no tune, no colours.
const stall = must(
    build.stalls()!.find((s) => s.overlay === "Style/Vanilla/Style" && s.goods.length > 0),
    "a plain stall",
);
expect(build.pick(stall.overlay, stall.symbol), "the stall picked");
await until(() => ui.find("placing/body/TT_AttractionDialogIconLabelButton") !== undefined, 120, "the stall's details");
await frames(2);
log("stall panel", ui.children("placing")!.join(", "), "|", ui.children("placing/body")!.join(", "));
expect(ui.find("placing/body/AttractionViewDialogMusicToolTip") === undefined, "no tune for a stall");
await hover(road.col + 1, road.row);
await screenshot("stall_placing_details");
build.stop();
