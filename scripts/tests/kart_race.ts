// SPDX-License-Identifier: GPL-3.0-or-later
//
// Chequered Flag's go-karts in race mode: the karts race side by side in the track's two lanes, changing lanes
// on the way, till one is first round the ride's laps and wins. Then every kart comes in and parks in the station
// two by two, their riders get off together, a driver boards every kart, and only then does the next race set off,
// all the karts at once.
// Saved mid-race and loaded again, the race goes on where it was. Pictured racing, parked, and setting off again.
//
//   ./nob script scripts/tests/kart_race.ts -- --no-audio --seed 1

export {};

await park.open("Campaigns/Base/ChequeredFlag.dat");
await park.ready();
await frames(30);

const kStep = 0.5; // Park seconds between looks
const kMost = 900; // Park seconds a race and the next start may take
const karts = rides
    .list()
    .filter((r) => r.kind === "tracked" && r.race !== undefined && r.open === true)
    .map((r) => r.index);
expect(karts.length > 0, "an open kart ride in race mode");
const index = karts[0];
const ride = () => tracked(rides.list()[index], "the kart ride");
const race = () => must(ride().race, "the ride's race");
log("ride", ride().name, "karts", ride().trains, "laps", race().laps, "stage", race().stage);
expect(ride().trains >= 4, "several karts");

const look_at_karts = async (name: string) => {
    const cars = ride().cars;
    const col = cars.reduce((s, c) => s + c.col, 0) / cars.length;
    const row = cars.reduce((s, c) => s + c.row, 0) / cars.length;
    const near = cars.reduce((a, b) =>
        Math.hypot(b.col - col, b.row - row) < Math.hypot(a.col - col, a.row - row) ? b : a,
    );
    camera.look({ col: near.col, row: near.row, up: 0 }, { col: near.col + 3, row: near.row + 4, up: 8 });
    await frames(10);
    await screenshot(name);
};

// 1. Racing: karts beside each other in the two lanes, some moving between them.
let sideBySide = false;
let changing = false;
let pictured = false;
const until_stage = async (stage: string, what: string) => {
    for (let k = 0; k < kMost / kStep && race().stage !== stage; ++k) {
        await park.advance(kStep);
        const r = race();
        if (r.stage !== "running") continue;
        sideBySide = sideBySide || (r.lanes.some((l) => l < 0.1) && r.lanes.some((l) => l > 0.9));
        changing = changing || r.lanes.some((l) => l > 0.1 && l < 0.9);
        if (!pictured && ride().trainsAt!.every((t) => t.station === null)) {
            pictured = true;
            await look_at_karts("kart_race_racing");
        }
    }
    expect(race().stage === stage, `the race ${what}, not ${race().stage}`);
};
if (race().stage !== "running") await until_stage("running", "under way");

// 2. Saved mid-race and loaded again, it goes on where it was.
await park.advance(5);
await ui.click("bar/Top_Pause");
const before = race();
const fronts = ride().trainsAt!.map((t) => t.front);
await click_tool("Files");
await ui.click("tools/Files/File_SaveGame");
await until(() => ui.find("park_files") !== undefined, 120, "the save window");
await ui.click("park_files/content/open");
await until(() => ui.find("park_files") === undefined, 120, "the save window to close");
if (!ui.find("tools/Files/File_LoadGame")) await click_tool("Files");
await until(() => ui.find("tools/Files/File_LoadGame") !== undefined, 120, "the files menu");
await ui.click("tools/Files/File_LoadGame");
await until(() => ui.find("load_question") !== undefined, 120, "the question before loading");
await ui.click("load_question/content/answer1");
const first = "park_files/content/list/view/content/row0";
await until(() => ui.find(first) !== undefined, 120, "the save in the load window");
await ui.click(first);
await ui.click("park_files/content/open");
await until(() => park.loaded() && ui.find("park_files") === undefined, 1200, "the saved park");
await ui.click("bar/Top_Pause");
await until(() => ride().race !== undefined, 600, "the ride's race again");
const after = race();
log("saved", JSON.stringify(before), "loaded", JSON.stringify(after));
expect(after.stage === before.stage, `the race ${before.stage} as saved, not ${after.stage}`);
expect(
    after.lanes.every((l, k) => Math.abs(l - before.lanes[k]) < 0.01),
    "every kart in its lane as saved",
);
expect(
    ride().trainsAt!.every((t, k) => Math.abs(t.front - fronts[k]) < 0.5),
    "every kart where it was along the track",
);
await ui.click("bar/Top_Pause");

// 3. Won, the karts come in and park two by two.
await until_stage("over", "won");
log("winner", race().winner, "side by side", sideBySide, "changing lanes", changing);
expect(race().winner !== null, "a winner");
expect(sideBySide, "karts racing side by side in both lanes");
expect(changing, "a kart changing lanes");
let parked = false;
for (let k = 0; k < kMost / kStep && !parked; ++k) {
    await park.advance(kStep);
    parked = ride().trainsAt!.every((t) => t.station !== null);
}
expect(parked, "every kart in the station");
const lanes = race().lanes;
log("parked lanes", JSON.stringify(lanes));
expect(
    lanes.every((l) => l === 0 || l === 1),
    "every kart parked in a lane",
);
expect(Math.abs(lanes.filter((l) => l === 0).length - lanes.filter((l) => l === 1).length) <= 1, "two even rows");
await look_at_karts("kart_race_parked");

// 4. Their riders off, a driver boards every kart and the next race sets off, every kart at once.
await until_stage("running", "set off again");
const set_off = ride().trainsAt!;
const riders = set_off.reduce((s, t) => s + t.riders, 0);
log("next race riders", riders, "doors", set_off.map((t) => t.doors).join(","));
expect(
    set_off.every((t) => t.riders === 1),
    "a driver in every kart of the next race",
);
expect(
    set_off.every((t) => t.doors === "closing" || t.doors === "shut"),
    "every kart setting off together",
);
await park.advance(3);
await look_at_karts("kart_race_setting_off");
quit(0);
