// SPDX-License-Identifier: GPL-3.0-or-later
//
// Crazy golf played: in a park the game saved with a crazy golf course, guests pay at its entrance, walk on to each
// hole in turn, strike their ball and walk after it till it drops, a party together on one hole while the next waits,
// and leave by its exit once off the last. Keeps screenshots mid-round, of a swing and of a ball rolling.
//
//   ./nob script scripts/tests/mini_golf.ts -- --no-intro --no-audio --seed 1 --park PARK

export {};

await until(() => park.loaded(), 1200, "the park");
await frames(10);
const course = must(
    rides.list().find((r) => r.kind === "tracked" && r.symbol.startsWith("CrazyGolf")),
    "a crazy golf course in the park",
);
const info = () => tracked(rides.list()[course.index], "the crazy golf course");
log("course", course.name, "pieces", info().pieces, "track", JSON.stringify(info().track));
if (info().open !== true) expect(rides.setState(course.index, "open") == null, "the course opened");
await park.advanceUntil(() => info().joined === true, 10, "the course run by the park");
log("capacity", info().capacity, "queue", info().queue, "ratings", JSON.stringify(info().ratings));

const golfers = () =>
    people
        .list()
        .filter((p) => !p.staff && "state" in p && p.state === "riding" && p.golf !== undefined)
        .map((p) => p as Person & { state: "riding"; golf: NonNullable<(Person & { state: "riding" })["golf"]> });
// Guests in the park and on the way to the course, so a few are on it soon.
if ((info().riders ?? 0) < 3) park.dropParties(40, 4);
await park.advanceUntil(() => golfers().length >= 3, 900, "guests playing the course");

// Each phase seen over a while, and holes played in order: a player's hole only goes up.
const seen = new Set<string>();
const holes = new Map<PersonIndex, number>();
let backwards = false;
// A close look at a player the moment they strike, and at a ball while it rolls: from two sides, as the park's
// trees may stand in the way of one.
const close_look = async (at: { col: number; row: number }, name: string) => {
    for (const [side, [dc, dr]] of [
        [1, 1],
        [-1, 1],
    ].entries()) {
        camera.look({ col: at.col, row: at.row, up: 0.5 }, { col: at.col + dc, row: at.row + dr, up: 3 });
        await frames(3);
        await screenshot(`${name}_${side}`);
    }
};
let swung = false;
let rolled = false;
for (let t = 0; t < 240 && (!swung || !rolled || seen.size < 7); ++t) {
    await park.advance(0.25);
    for (const p of golfers()) {
        seen.add(p.golf.phase);
        if ((holes.get(p.index) ?? 0) > p.golf.hole) backwards = true;
        holes.set(p.index, p.golf.hole);
        if (!swung && p.golf.phase === "swinging" && p.at !== null) {
            swung = true;
            await close_look(p.at, "mini_golf_swing");
        } else if (!rolled && p.golf.phase === "rolling" && p.golf.ball !== null) {
            rolled = true;
            await close_look(p.golf.ball, "mini_golf_rolling");
        }
    }
}
log("phases", JSON.stringify([...seen]), "holes", JSON.stringify([...holes.values()]));
expect(!backwards, "holes played in order");
for (const phase of ["walking on", "swinging", "rolling", "to ball", "walking off"])
    expect(seen.has(phase), `a player ${phase}`);
expect(
    [...holes.values()].some((h) => h > 0),
    "a player on past the first hole",
);

// Round and out at the exit: one seen playing is off the course again, walking the paths.
const played = [...holes.keys()];
const out = () =>
    people
        .list()
        .some((p) => played.includes(p.index) && "state" in p && p.state !== "riding" && p.state !== "queueing");
await park.advanceUntil(out, 1200, "a player out at the exit");
log("customers", info().customers, "playing", golfers().length);
