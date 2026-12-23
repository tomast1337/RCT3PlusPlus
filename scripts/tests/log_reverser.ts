// SPDX-License-Identifier: GPL-3.0-or-later
//
// A log flume's reverser: the log stops on the turntable, stands there while it turns round with it, waits its
// piece's holding time, then floats on facing back the way it came. Opened to guests, the ride takes riders.
// Screenshots of a log halfway round on the turntable and of one floating on facing back. Give it a park with a log
// flume that has a reverser (New Adventures Resort has one):
//
//   ./nob script scripts/tests/log_reverser.ts -- --no-intro --no-audio --seed 1 --park PARK

export {};

await until(() => park.loaded(), 1200, "the park");
await frames(2);
const flumes = rides
    .list()
    .filter((r): r is RideInfo & { kind: "tracked" } => r.kind === "tracked" && /logflume/i.test(r.symbol));
expect(flumes.length > 0, "a log flume in the park");
const info = (i: RideIndex) => tracked(rides.list()[i], "the log flume");

/** Looks at `car` from close by its side, paused so it stays there, and saves a screenshot named `name`. */
async function shoot(car: MapPoint, name: string): Promise<void> {
    await ui.click("bar/Top_Pause");
    const up = car.up ?? 0;
    const rise = 12; // High over the trees the park planted along its flume
    const eye = { col: car.col + 1, row: car.row + 1.5, up: up + rise };
    const past = up / rise;
    camera.look({ col: car.col - past, row: car.row - 1.5 * past, up: 0 }, eye);
    await frames(5);
    await screenshot(name);
    await ui.click("bar/Top_Pause");
}

let turning = 0; // Looks at a log standing still part way round
let floated = 0; // Looks at a log under way facing back
let halfwayShot = false;
let backShot = false;
const before = new Map(flumes.map((f) => [f.index, info(f.index).customers ?? 0]));
for (let k = 0; k < 300 * 10; ++k) {
    await park.advance(1 / 10);
    for (const f of flumes) {
        const r = info(f.index);
        let car = 0;
        for (const train of r.trainsAt ?? []) {
            for (const [c, turned] of train.turned.entries()) {
                const where = r.cars[car + c];
                const part = Math.abs(Math.sin(turned)) > 0.2;
                if (part && train.speed === 0) ++turning;
                if (Math.abs(Math.cos(turned) + 1) < 1e-3 && train.speed > 0.5) ++floated;
                if (!halfwayShot && where !== undefined && Math.abs(Math.sin(turned)) > 0.95 && train.speed === 0) {
                    halfwayShot = true;
                    await shoot(where, "log_reverser_halfway_round");
                }
                if (
                    !backShot &&
                    where !== undefined &&
                    Math.abs(Math.cos(turned) + 1) < 1e-3 &&
                    train.speed > 1 &&
                    turning > 0
                ) {
                    backShot = true;
                    await shoot(where, "log_reverser_floating_back");
                }
            }
            car += train.turned.length;
        }
    }
}
const riders = flumes.reduce((sum, f) => sum + (info(f.index).customers ?? 0) - (before.get(f.index) ?? 0), 0);
log("logs seen turning on the turntable", turning, "times; floating on facing back", floated, "; riders taken", riders);
expect(turning > 0, "a log turned round on a turntable");
expect(floated > 0, "a log floating on facing back");
expect(halfwayShot && backShot, "a log seen halfway round and facing back");
expect(riders > 0, "the log flume took riders");
