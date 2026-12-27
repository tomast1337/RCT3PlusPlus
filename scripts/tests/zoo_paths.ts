// SPDX-License-Identifier: GPL-3.0-or-later
//
// Zoo animals find their way: an animal called to a toy on the far side of something in its enclosure that it keeps
// off (a rock, a tree, a building) walks round it, never across it, and gets to the toy. An animal off to eat goes to
// its house, and animals standing together stand apart.
// Screenshots: the animal setting off, on its way round, at the toy, and an animal at its house.
//
//   ./nob script scripts/tests/zoo_paths.ts -- --no-intro --no-audio --seed 1

export {};

type At = { col: number; row: number };
const byId = (id: number) =>
    must(
        animals.list().find((a) => a.id === id),
        `animal ${id}`,
    );
const tileOf = (at: At) => ({ col: Math.floor(at.col), row: Math.floor(at.row) });
const open = (col: number, row: number, enclosure: number) => {
    const t = map.tile(col, row);
    return t !== undefined && t.enclosure === enclosure && t.walkable === true;
};
// The tiles an animal standing on `start` can get to: steps to any of the eight tiles about, never across a corner
// kept off.
const reachable = (start: At, enclosure: number) => {
    const seen = new Set<string>([`${start.col},${start.row}`]);
    const todo = [start];
    while (todo.length > 0) {
        const { col, row } = todo.pop()!;
        for (let dc = -1; dc <= 1; ++dc)
            for (let dr = -1; dr <= 1; ++dr) {
                const key = `${col + dc},${row + dr}`;
                const cornerOpen =
                    dc === 0 || dr === 0 || (open(col + dc, row, enclosure) && open(col, row + dr, enclosure));
                if (seen.has(key) || !open(col + dc, row + dr, enclosure) || !cornerOpen) continue;
                seen.add(key);
                todo.push({ col: col + dc, row: row + dr });
            }
    }
    return seen;
};
// Whether the straight line from `a` to `b` crosses ground kept off.
const blocked = (a: At, b: At, enclosure: number) => {
    const steps = Math.ceil(Math.hypot(b.col - a.col, b.row - a.row) * 10);
    for (let i = 1; i < steps; ++i) {
        const t = tileOf({ col: a.col + ((b.col - a.col) * i) / steps, row: a.row + ((b.row - a.row) * i) / steps });
        if (!open(t.col, t.row, enclosure)) return true;
    }
    return false;
};
const kRadius = 6; // Tiles from the animal the ball may go, inside the toys' reach
const kFed = 0.3; // Hunger an animal set off to the ball is below

await park.open("Campaigns/Base/Wild/ScrubGardens.dat");
await park.ready();
await frames(30);

// 1. An animal standing about, and a tile it can get to only round something in the way, with no other animal
//    standing about nearer it, so a ball placed there calls that animal. Should another job take it first, the ball
//    is taken away and another chosen.
let called: { ball: number; player: number; to: At } | undefined;
for (let second = 0; second < 900 && called === undefined; ++second) {
    let plan: { player: number; to: At } | undefined;
    const idle = animals.list().filter((a) => a.job === "idle" && !a.crated && !a.escaped && a.enclosure >= 0);
    // One well fed, so hunger does not call it away before it gets there.
    for (const a of idle.filter((a) => a.hunger < kFed)) {
        if (plan !== undefined) break;
        const ways = reachable(tileOf(a.at), a.enclosure);
        const here = tileOf(a.at);
        for (let dc = -kRadius; dc <= kRadius && plan === undefined; ++dc)
            for (let dr = -kRadius; dr <= kRadius && plan === undefined; ++dr) {
                const to = { col: here.col + dc, row: here.row + dr };
                const middle = { col: to.col + 0.5, row: to.row + 0.5 };
                const far = Math.hypot(middle.col - a.at.col, middle.row - a.at.row);
                const nearest = idle.every(
                    (o) =>
                        o.id === a.id ||
                        o.enclosure !== a.enclosure ||
                        Math.hypot(middle.col - o.at.col, middle.row - o.at.row) > far + 1,
                );
                if (
                    far > 3 &&
                    far < kRadius &&
                    ways.has(`${to.col},${to.row}`) &&
                    nearest &&
                    blocked(a.at, middle, a.enclosure)
                )
                    plan = { player: a.id, to };
            }
    }
    if (plan === undefined) {
        await park.advance(1);
        continue;
    }
    const ball = must(animals.placeToy("enrichball", plan.to), "the ball placed beyond the obstacle");
    for (let wait = 0; wait < 20 && called === undefined; ++wait) {
        await park.advance(1);
        const toy = animals.toys().find((t) => t.id === ball);
        if (toy !== undefined && toy.player >= 0) called = { ball, player: toy.player, to: plan.to };
    }
    if (called === undefined) expect(animals.removeToy(ball), "the unplayed ball taken away");
}
const { ball, player, to } = must(called, "an animal called round something in its way");
const from = { ...byId(player).at };
const round = blocked(from, { col: to.col + 0.5, row: to.row + 0.5 }, byId(player).enclosure);
log(
    "called",
    byId(player).name,
    "from",
    from.col.toFixed(1),
    from.row.toFixed(1),
    "to",
    JSON.stringify(to),
    "line blocked",
    round,
);
// Seen from beside its way, high up, over what stands in it.
{
    const mid = { col: (from.col + to.col + 0.5) / 2, row: (from.row + to.row + 0.5) / 2 };
    const length = Math.hypot(to.col + 0.5 - from.col, to.row + 0.5 - from.row);
    const side = { col: -(to.row + 0.5 - from.row) / length, row: (to.col + 0.5 - from.col) / length };
    camera.look(mid, { col: mid.col + side.col * 7, row: mid.row + side.row * 7, up: 12 });
}
await frames(10);
await screenshot("zoo_paths_start");

// 2. The animal followed till it is at the ball, never on ground its kind keeps off.
let off = 0;
let shot = false;
let reached = false;
let walked = 0;
let last = from;
for (let i = 0; i < 800 && !reached; ++i) {
    await park.advance(0.25);
    const a = byId(player);
    const t = tileOf(a.at);
    if (!open(t.col, t.row, a.enclosure)) ++off;
    walked += Math.hypot(a.at.col - last.col, a.at.row - last.row);
    last = { ...a.at };
    const toy = animals.toys().find((x) => x.id === ball);
    if (toy === undefined) break;
    const left = Math.hypot(a.at.col - toy.at.col, a.at.row - toy.at.row);
    if (!shot && left < 0.6 * Math.hypot(from.col - toy.at.col, from.row - toy.at.row)) {
        await frames(5);
        await screenshot("zoo_paths_round");
        shot = true;
    }
    // Close enough to play, or it has already hit the ball.
    reached = left < 1 || toy.condition < 1;
}
const straight = Math.hypot(from.col - to.col - 0.5, from.row - to.row - 0.5);
log(
    "reached",
    reached,
    "walked",
    walked.toFixed(1),
    "tiles, straight",
    straight.toFixed(1),
    "steps on ground kept off",
    off,
);
expect(reached, "the animal got round to the ball");
expect(off === 0, `never on ground kept off, not ${off} times`);
await frames(5);
await screenshot("zoo_paths_ball");

// 3. Standing animals stand apart.
const standing = animals.list().filter((a) => !a.crated && a.job === "idle");
let closest = Infinity;
for (const a of standing)
    for (const b of standing)
        if (a.id < b.id && a.enclosure === b.enclosure)
            closest = Math.min(closest, Math.hypot(a.at.col - b.at.col, a.at.row - b.at.row));
log("closest standing pair", closest.toFixed(2), "tiles, of", standing.length);
expect(standing.length < 2 || closest > 0.05, "standing animals apart");

// 4. An animal off to eat, seen at its house.
const enclosure = byId(player).enclosure;
const house = animals.houses().find((h) => h.enclosure === enclosure);
if (house !== undefined) {
    await park.advanceUntil(
        () => animals.list().some((a) => a.enclosure === enclosure && a.job === "feeding"),
        600,
        "an animal off to eat",
    );
    const eater = must(
        animals.list().find((a) => a.enclosure === enclosure && a.job === "feeding"),
        "the eater",
    ).id;
    let near = Infinity;
    for (let i = 0; i < 480 && byId(eater).job === "feeding" && near > 2; ++i) {
        await park.advance(0.25);
        const a = byId(eater);
        near = Math.min(
            ...animals
                .houses()
                .filter((h) => h.enclosure === enclosure)
                .map((h) => Math.hypot(a.at.col - h.at.col, a.at.row - h.at.row)),
        );
    }
    const at = byId(eater).at;
    log(
        "eater",
        byId(eater).name,
        byId(eater).job,
        "at",
        at.col.toFixed(1),
        at.row.toFixed(1),
        "tiles from troughs",
        near.toFixed(1),
    );
    camera.look({ col: at.col, row: at.row }, { col: at.col + 6, row: at.row + 6, up: 8 });
    await frames(10);
    await screenshot("zoo_paths_house");
}
