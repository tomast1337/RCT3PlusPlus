// SPDX-License-Identifier: GPL-3.0-or-later
//
// Mountain Rescue's chairlift runs: its chairs go out along one cable and come back along the other over the same
// track, round a whole lap through both its stations, and its guests ride it. Pictured at the far station.
//
//   ./nob script scripts/tests/chairlift.ts -- --no-audio

export {};

await park.open("Campaigns/Base/MountainRescue.dat");
await park.ready();
await frames(30);
const lift = must(
    rides.list().find((r) => r.symbol === "Chair:trr"),
    "the chairlift in the park",
).index;
const info = tracked(rides.list()[lift], "the chairlift");
log("chairlift", info.trains, "chairs, course", info.trackLength?.toFixed(1), "m, stops", info.stops);
// Out and back over the same pieces: twice the way from one station to the other.
expect((info.trackLength ?? 0) > 400, `a lap out and back, not ${info.trackLength} m`);
expect(info.stops === 1, `two stations, not ${(info.stops ?? -1) + 1}`);
expect(info.open === true, "the chairlift open");

const before = info.customers ?? 0;
await park.advance(120);
const now = tracked(rides.list()[lift], "the chairlift");
log("moving", now.moving, "customers", now.customers, "riders", now.riders);
expect((now.moving ?? 0) > 0, "chairs under way");
expect((now.customers ?? 0) > before, `riders taken in two minutes, not ${(now.customers ?? 0) - before}`);
// Fronts past the far station's turn, on the way back.
const lap = now.trackLength ?? 0;
const trains = now.trainsAt ?? [];
const back = trains.filter((t) => t.front > lap / 2).length;
expect(back > 0, "chairs on the way back");

// The far station, where the chairs come off one cable and go back on the other.
expect(now.cars.length === trains.length, "one car to a chair");
let turning = 0;
for (let t = 0; t < trains.length; ++t)
    if (Math.abs(trains[t].front - lap / 2) < Math.abs(trains[turning].front - lap / 2)) turning = t;
const far = now.cars[turning];
camera.look(far, { col: far.col - 8, row: far.row + 4, up: 10 });
await frames(30);
await screenshot("far station");
