// SPDX-License-Identifier: GPL-3.0-or-later
//
// A water cannon spraying riders as their cars go by: places cannons on paths beside the tracks of rides with
// trains, waits for a guest at one to swing it on to someone riding out on the track, keeps a few screenshots from
// overhead, and checks in the developer windows' editor that the rider is drenched. Give it a busy park the game saved
// with coasters or other rides with trains. Whether a cannon swings on to a rider soon depends on the seed; with some
// none does in the time it waits, so try another:
//
//   ./nob script scripts/tests/cannon_riders.ts -- --no-intro --no-audio --seed 3 --park PARK

export {};

await until(() => park.loaded(), 1200, "the park");
await until(() => build.flatRides() !== undefined, 1200, "the build lists");
await frames(10);
// Where each ride's cars go, away from its stations: their places over two minutes, three squares or more from a
// platform.
const tracked = rides
    .list()
    .map((r, i) => ({ r, i }))
    .filter(({ r }) => r.kind === "tracked" && r.trains > 0 && r.cars.length > 0);
expect(tracked.length > 0, "a ride with trains in the park");
const passes = new Map<number, { col: number; row: number }[]>();
for (let t = 0; t < 60; ++t) {
    await park.advance(2);
    for (const { i } of tracked) {
        const ride = rides.list()[i];
        if (ride.kind !== "tracked") continue;
        const clear = (c: { col: number; row: number }) =>
            ride.platformSquares.every((q) => Math.hypot(q.col + 0.5 - c.col, q.row + 0.5 - c.row) >= 3);
        passes.set(i, [...(passes.get(i) ?? []), ...ride.cars.filter(clear)]);
    }
}
// A cannon beside each of a few rides' tracks, the more to catch a passing car: on the nearest free path square,
// off queues and on the ground, one and a half to three squares from where its cars go.
const cannons = () => park.pathItems().filter((i) => i.kind === "water cannon").length;
const paths = map.paths().filter((p) => !p.queue && !p.raised);
for (const way of [...passes.values()].filter((w) => w.length > 0).slice(0, 8)) {
    const near = (p: { col: number; row: number }) =>
        Math.min(...way.map((c) => Math.hypot(c.col - (p.col + 0.5), c.row - (p.row + 0.5))));
    const spots = paths.filter((p) => near(p) >= 1.5 && near(p) <= 3).sort((a, b) => near(a) - near(b));
    for (const tile of spots.slice(0, 6)) {
        camera.look({ col: tile.col + 0.5, row: tile.row + 0.5 }, { col: tile.col + 0.5, row: tile.row + 8.5, up: 25 });
        await frames(3);
        expect(build.pick("Style/Vanilla/CapeTyphoon/Style", "WaterCannon"), "the water cannon in the scenery lists");
        await frames(2);
        const at = map.screen(tile.col, tile.row);
        if (at === undefined) continue;
        pointer.move(at.x, at.y);
        await frames(3);
        const was = cannons();
        if (build.placing()?.problem === "none") await pointer.click(at.x, at.y);
        build.stop();
        await frames(1);
        if (cannons() > was) {
            log("cannon placed", tile.col, tile.row);
            break;
        }
    }
}
expect(cannons() > 0, "water cannons placed beside tracks");
// A firer spraying a rider whose car is out on its track, clear of the station.
const spraying = () => {
    const list = people.list();
    for (const firer of list) {
        if (firer.state === undefined || firer.lingering !== "water cannon" || firer.spraying === undefined) continue;
        const rider = list[firer.spraying];
        if (rider.state !== "riding" || rider.reaction === undefined || rider.ride === undefined) continue;
        const ride = rides.list()[rider.ride];
        const platform = ride.kind === "tracked" ? ride.platformSquares : [];
        if (platform.every((q) => Math.hypot(q.col + 0.5 - rider.col, q.row + 0.5 - rider.row) > 2))
            return { firer, rider };
    }
    return undefined;
};
await park.advanceUntil(() => spraying() !== undefined, 7200, "a water cannon spraying a rider out on the track");
const { firer, rider } = must(spraying(), "a water cannon spraying a rider");
log("firer", JSON.stringify(firer));
log("rider", JSON.stringify(rider));
// From overhead, over any roofs, the cannon and the rider's car both in sight. The water takes a moment to get
// there, so after the cannon has been on them a while, a few shots a few frames apart while it follows them, its jet
// landing where their car is.
await look_down((firer.col + rider.col) / 2, (firer.row + rider.row) / 2, rider.up + 18);
let shots = 0;
for (let f = 0; f < 60 && shots < 4; ++f) {
    const now = people.list()[firer.index];
    if (now.state === undefined || now.spraying !== rider.index) break;
    if (f >= 30 && f % 8 === 6) await screenshot(`cannon_rider_${++shots}`);
    await frames(1);
}
log("shots while on the rider", shots);
if (shots === 0) await screenshot("cannon_rider_1");
// Drenched at once, the moment it is on them.
keys.press("F12");
await until(() => editor.shown(), 60, "the editor among the developer windows");
editor.pick(rider.index);
await frames(2);
const wet = must(editor.guest(), "the rider in the editor").levels.wet ?? 0;
log("rider wet", wet);
expect(wet >= 0.99, `the sprayed rider drenched, not ${wet}`);
keys.press("F12");
await until(() => !editor.shown(), 60, "the editor put away");
