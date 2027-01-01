// SPDX-License-Identifier: GPL-3.0-or-later
//
// A flat ride is rated by its test: placed on the game's blank landscape with its doors, and no path to it, its
// test results page says it is not assessed while it is closed; tested, the page shows its excitement, intensity
// and nausea a moment later; set to 4 circuits, they rise; closed again, it keeps them. A screenshot of each.
//
//   ./nob script scripts/tests/flat_ride_test.ts -- --no-audio

export {};

await park.open("Campaigns/Base/BlankLandscape.dat");
await until(() => ui.find("tools/Paths/Obj_Paths") !== undefined && build.flatRides() !== undefined, 1200, "tools");
// The merry-go-round, whose ratings rise with each circuit; else the smallest ride with doors that stands on land.
const landRides = build.flatRides()!.filter((i) => i.doors && !i.water);
const item = must(
    landRides.find((i) => i.symbol.startsWith("MerryGoRound")) ??
        landRides.sort((a, b) => a.width * a.length - b.width * b.length)[0],
    "a flat ride to place",
);
log(`placing ${item.symbol}, ${item.width} x ${item.length}`);
const { width, height } = map.size();
const col = Math.floor(width / 2) - 8;
const row = Math.floor(height / 2);
const last = row + item.length - 1;
const right = col + item.width - 1;
camera.look(
    { col: col + item.width / 2, row: row + item.length / 2 },
    { col: col + item.width / 2, row: row + item.length / 2 + 20, up: 60 },
);
await frames(5);

/** Clicks tile (c, r) for the placing step `step`. */
async function place(step: string, c: number, r: number): Promise<void> {
    const p = must(map.screen(c, r), `tile ${c}, ${r} in sight`);
    pointer.move(p.x, p.y);
    await frames(2);
    const before = build.placing();
    expect(before?.step === step && before.problem === "none", `${step} placeable, not ${JSON.stringify(before)}`);
    await pointer.click(p.x, p.y);
    await frames(2);
    expect(build.placing()?.step !== step, `the ${step} placed`);
}
expect(build.pick(item.overlay, item.symbol), "the ride picked");
await place("ride", col + ((item.width - 1) >> 1), row + ((item.length - 1) >> 1));
await place("entrance", col, last + 1);
await place("exit", right + 1, last);
const ride = must(
    rides.list().find((r) => r.kind === "flat" && !r.demolished),
    "the placed ride",
);

/** The ratings lines the test results page shows, as "label = value"; empty when it shows none. */
const ratings = () =>
    ["Excitement", "Intensity", "Nausea"]
        .map((k) => ui.find(`info/body/AttractionResultsDialogLabel_${k}_value`)?.text)
        .filter((v) => v !== undefined);
const note = () => ui.find("info/body/note")?.text ?? "";

rides.show(ride.index);
await until(() => ui.find("info/Attraction_TestResults") !== undefined, 120, "the ride's window");
await ui.click("info/Attraction_TestResults");
await frames(10);
log(`closed: note "${note()}", ratings ${JSON.stringify(ratings())}`);
expect(ratings().length === 0, "no ratings while it was never tested");
expect(note() === must(ui.text("AttractionResultsDialogLabel_NotAssessed"), "the not assessed text"), "not assessed");
await screenshot("closed");

expect(rides.setState(ride.index, "testing") == null, "the ride tested");
await until(() => ratings().length === 3, 120, "its ratings once tested");
log(`tested: ${JSON.stringify(ratings())}`);
await screenshot("tested");

// More circuits a round: its ratings rise within moments, each circuit adding its item's amounts.
const one = ratings();
await ui.click("info/Attraction_OpMode");
await frames(5);
const circuits = must(
    (ui.children("info/body") ?? []).find((n) => n.startsWith("RideOpModeDialog_NumCircuits") && !n.endsWith("_label")),
    `the circuits box, among ${JSON.stringify(ui.children("info/body"))}`,
);
await ui.click(`info/body/${circuits}/field`);
keys.press("Ctrl+A");
keys.type("4");
keys.press("Enter");
await frames(3);
await ui.click("info/Attraction_TestResults");
await until(
    () => ratings().length === 3 && JSON.stringify(ratings()) !== JSON.stringify(one),
    120,
    "its ratings after 4 circuits",
);
log(`4 circuits: ${JSON.stringify(ratings())}`);
const number = (line: string | undefined) => parseFloat(line ?? "");
expect(number(ratings()[1]) > number(one[1]), "its intensity up with more circuits");
await screenshot("four_circuits");

const tested = ratings();
expect(rides.setState(ride.index, "closed") == null, "the ride closed");
await frames(30);
log(`closed again: ${JSON.stringify(ratings())}`);
expect(JSON.stringify(ratings()) === JSON.stringify(tested), "the ratings kept once closed");
await screenshot("closed_again");
