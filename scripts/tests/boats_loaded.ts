// SPDX-License-Identifier: GPL-3.0-or-later
//
// A park the game saved with boats out on its water: loaded, they are out where the park kept them, away from
// their dock, and sail on from there, not jumping back to the dock nor standing still. Pictured as loaded. Give it a
// park saved with a boat out (Fun Valley's swans, Monster Lake's hovercraft):
//
//   ./nob script scripts/tests/boats_loaded.ts -- --no-intro --no-audio --seed 1 --park PARK

export {};

const kBoats =
    /rowingboat|swan|canoe|bumperboat|jetski|windsurf|watertricycle|tourboat|hovercraft|airboat|paddlesteamer/i;
const kAway = 2; // Tiles from the nearest of its dock's squares that count as out on the water
const kTile = 4; // Metres a tile
const kFrames = 180; // Frames watched after loading, a sixtieth of a second each
const kMostStep = 0.5; // Metres a boat may move in a frame: the fastest boats sail some 15 a second

await until(() => park.loaded(), 1200, "the park");
await frames(2);
const hires = rides
    .list()
    .map((r, i) => ({ r, i }))
    .filter(
        (h): h is { r: RideInfo & { kind: "tracked" }; i: number } =>
            h.r.kind === "tracked" && kBoats.test(h.r.symbol) && h.r.cars.length > 0,
    );
expect(hires.length > 0, "a boat ride in the park");
const cars = (i: number) => tracked(rides.list()[i], "a boat ride").cars;
const from_dock = (r: RideInfo & { kind: "tracked" }, c: { col: number; row: number }) =>
    Math.min(...r.platformSquares.map((s) => Math.hypot(c.col - (s.col + 0.5), c.row - (s.row + 0.5))));
// The boats out at load, by ride and boat.
const out = hires.flatMap(({ r, i }) =>
    cars(i)
        .map((c, b) => ({ i, b, at: c, away: from_dock(r, c) }))
        .filter((o) => o.away > kAway),
);
log(
    "boats out at load",
    out.map((o) => `${rides.list()[o.i].symbol} #${o.b} ${o.away.toFixed(1)} tiles out`).join(", "),
);
expect(out.length > 0, "a boat out on the water as the park was saved");

const first = out[0];
const surface = map.tile(Math.floor(first.at.col), Math.floor(first.at.row))?.water ?? 0;
camera.look(
    { col: first.at.col, row: first.at.row, up: surface },
    { col: first.at.col + 3, row: first.at.row + 4, up: surface + 6 },
);
await frames(20);
await screenshot("boats_out_at_load");

// Watched frame by frame: never a jump, as to the dock, and on the move, not left standing where it was drawn.
let worst = 0;
let last = out.map((o) => cars(o.i)[o.b]);
for (let n = 0; n < kFrames; ++n) {
    await frames(1);
    const now = out.map((o) => cars(o.i)[o.b]);
    for (const [k, c] of now.entries())
        worst = Math.max(worst, Math.hypot(c.col - last[k].col, c.row - last[k].row) * kTile);
    last = now;
}
for (const [k, o] of out.entries()) {
    const moved = Math.hypot(last[k].col - o.at.col, last[k].row - o.at.row) * kTile;
    log(`${rides.list()[o.i].symbol} #${o.b}`, "moved", moved.toFixed(2), "m in", kFrames, "frames");
    expect(moved > 0.3, `boat ${o.b} sailing on from where it was kept, not standing still (${moved.toFixed(2)} m)`);
}
log("most a frame", worst.toFixed(3), "m");
expect(worst < kMostStep, `no boat jumping ${kMostStep} m or more in a frame, not ${worst.toFixed(3)}`);
