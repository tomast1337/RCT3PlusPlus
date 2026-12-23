// SPDX-License-Identifier: GPL-3.0-or-later
//
// Observation towers ridden up and down, on a saved park with them (a tower whose cabin turns as it climbs, and a
// balloon tower): each tower's car climbs it at the ride's speed, waits at the top and comes back down to its
// station, and its guests ride it. Pictured with the car up its tower, and back at the foot.
//
//   ./nob script scripts/tests/towers.ts -- --no-audio --park PATH

export {};

await until(() => park.loaded(), 1200, "the park");
await park.ready();
await frames(30);

const kTowers = /^(HersheyTower|Observation|DDObservation|Elevator):/;
const towers = rides.list().flatMap((r) => (kTowers.test(r.symbol) && !r.demolished ? [r.index] : []));
log("towers", towers.map((t) => `${rides.list()[t].symbol} "${rides.list()[t].name}"`).join(", "));
expect(towers.length > 0, "the park has a tower ridden up and down");

for (const t of towers) {
    const first = tracked(rides.list()[t], "the tower");
    const name = first.symbol.split(":")[0];
    log(name, "open", first.open, "course", first.trackLength?.toFixed(1), "m, customers", first.customers);
    expect(first.open === true, `${name} open`);
    expect((first.trainsAt ?? []).length === 1, `${name} runs one car`);

    // Its car climbs well up the tower, as fast as the ride's speed, and comes back down to its station with riders.
    const before = first.customers ?? 0;
    let highest = 0;
    let fastest = 0;
    let aboard = 0;
    let shot = false;
    for (let s = 0; s < 240; ++s) {
        await park.advance(1);
        const now = tracked(rides.list()[t], "the tower");
        const car = now.trainsAt![0];
        highest = Math.max(highest, car.front);
        fastest = Math.max(fastest, Math.abs(car.speed));
        aboard = Math.max(aboard, car.riders);
        // The car near the top of its tower, waiting there.
        if (!shot && car.station === null && car.speed === 0 && car.front > (now.trackLength ?? 0) * 0.8) {
            const c = now.cars[0];
            // From far enough off to see over the trees round its foot to the top of the tower: the camera looks
            // at the ground, from low down.
            const off = Math.max(5, (c.up ?? 0) / 2);
            camera.look({ col: c.col, row: c.row }, { col: c.col + off, row: c.row + off, up: 5 });
            await frames(20);
            await screenshot(`${name} top`);
            shot = true;
        }
    }
    const now = tracked(rides.list()[t], "the tower");
    log(
        name,
        "highest",
        highest.toFixed(1),
        "of",
        now.trackLength?.toFixed(1),
        "m, fastest",
        fastest.toFixed(2),
        "m/s, riders up to",
        aboard,
        "customers",
        now.customers,
        "lap",
        now.lapTime?.toFixed(1),
        "s, ratings",
        JSON.stringify(now.ratings),
    );
    expect(highest > (now.trackLength ?? 0) - 1, `${name}'s car up its tower, not ${highest.toFixed(1)} m`);
    expect(shot, `${name}'s car waiting at the top`);
    expect(aboard > 0, `${name} took riders up`);
    expect((now.customers ?? 0) > before, `${name}'s riders off at the foot, not ${(now.customers ?? 0) - before}`);
    expect((now.lapTime ?? 0) > 0, `${name}'s run timed`);

    // Back at the foot.
    await park.advanceUntil(
        () => tracked(rides.list()[t], "the tower").trainsAt![0].station === 0,
        120,
        `${name}'s car at its station`,
    );
    const c = tracked(rides.list()[t], "the tower").cars[0];
    camera.look({ col: c.col, row: c.row, up: c.up ?? 0 }, { col: c.col + 6, row: c.row + 6, up: (c.up ?? 0) + 30 });
    await frames(20);
    await screenshot(`${name} foot`);
}
