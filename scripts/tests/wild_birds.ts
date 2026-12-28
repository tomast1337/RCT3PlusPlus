// SPDX-License-Identifier: GPL-3.0-or-later
//
// Wild birds: a flock of ducks is added to a park with a lake and watched as it flies across, comes down on
// the lake it passes over and paddles; gulls are added and seen in the sky, at litter, and at a guest they flew at;
// fish are added to the lake and seen under the water; the Debug tab's button takes every bird out again.
//
//   ./nob script scripts/tests/wild_birds.ts -- --no-audio

export {};

await park.open("Campaigns/Base/GoWithTheFlow.dat");
await park.ready();
await frames(30);

// A tile well inside a lake.
const size = map.size();
let lake: { col: number; row: number } | undefined;
for (let row = 2; row < size.height - 2 && !lake; ++row)
    for (let col = 2; col < size.width - 2 && !lake; ++col) {
        const wet = (c: number, r: number) => map.tile(c, r)?.water;
        if (
            [wet(col, row), wet(col + 1, row), wet(col - 1, row), wet(col, row + 1), wet(col, row - 1)].every(
                (w) => w !== undefined,
            )
        )
            lake = { col: col + 0.5, row: row + 0.5 };
    }
expect(lake !== undefined, "a lake in the park");
const { col, row } = lake!;
const flock = () => park.wildBirds().filter((b) => b.kind === "duck");
expect(debug.use("add_ducks") === 12, "a flock of twelve ducks");
const inside = (b: { col: number; row: number }) =>
    b.col > 8 && b.row > 8 && b.col < size.width - 8 && b.row < size.height - 8;
await park.advanceUntil(() => flock().some(inside), 240, "ducks over the park");
await ui.click("bar/Top_Pause");
await frames(3);
const flying = must(flock().find(inside), "ducks over the park");
await look_down(flying.col, flying.row, 24);
await screenshot("ducks flying in");
await ui.click("bar/Top_Pause");
await park.advanceUntil(() => flock().some((b) => b.resting), 240, "ducks down on the water");
const down = flock().find((b) => b.resting)!;
await look_down(down.col, down.row, 9);
await park.advance(5);
await screenshot("ducks on the lake");
await park.advance(10);
await screenshot("ducks paddling");
expect(
    flock().every((b) => map.tile(Math.floor(b.col), Math.floor(b.row))?.water !== undefined || !b.resting),
    "resting ducks on water",
);

// Gulls crossing, the park held still while the camera goes to one.
expect(debug.use("add_gulls") === 3, "three gulls");
const over = () =>
    park
        .wildBirds()
        .find((b) => b.kind === "gull" && b.col > 8 && b.row > 8 && b.col < size.width - 8 && b.row < size.height - 8);
await park.advanceUntil(() => over() !== undefined, 240, "a gull over the park");
await ui.click("bar/Top_Pause");
await frames(3);
const crossing = must(over(), "a gull over the park");
await look_down(crossing.col, crossing.row, 24);
await screenshot("gulls in the sky");
await ui.click("bar/Top_Pause");

// Gulls at litter: they come down by a piece and stand.
debug.use("drop_litter", 60);
await park.advance(4);
expect(debug.use("add_gulls") === 3, "three more gulls");
await park.advanceUntil(
    () => park.wildBirds().some((b) => b.kind === "gull" && b.resting),
    240,
    "a gull on the ground",
);
const standing = must(
    park.wildBirds().find((b) => b.kind === "gull" && b.resting),
    "a standing gull",
);
await ui.click("bar/Top_Pause");
await frames(3);
await look_down(standing.col, standing.row, 10);
await screenshot("a gull at litter");
await ui.click("bar/Top_Pause");

// A gull that has pecked at a few pieces goes for a guest: seen as it strikes, and the guest doubling over.
debug.use("drop_litter", 200);
for (let i = 0; i < 4; ++i) debug.use("add_gulls");
// Height above the ground at a bird or fish, from the tile's corners, for the camera's map points.
const ground = (b: { col: number; row: number }) => {
    const corners = must(map.tile(Math.floor(b.col), Math.floor(b.row)), "the tile").corners;
    return corners.reduce((sum, c) => sum + c, 0) / corners.length;
};
// The camera `back` metres off a bird or fish towards the map's left edge, its eye at world height `y`, looking
// down at the ground `ahead` metres past it (the view always looks at a point on the ground); a tile is 4 m.
const look_at = async (b: { col: number; row: number }, back: number, y: number, ahead: number) => {
    const eye = { col: b.col - back / 4, row: b.row };
    camera.look({ col: b.col + ahead / 4, row: b.row }, { ...eye, up: y - ground(eye) });
    await frames(2);
};
// Followed from 6 m off, a shot every few frames, till it strikes and a little after, as the guest doubles over.
const near = () => park.wildBirds().find((b) => b.attacking && typeof b.toGuest === "number" && b.toGuest < 10);
await park.advanceUntil(() => near() !== undefined, 900, "a gull at a guest's head");
let gull = must(near(), "a gull at a guest's head");
// By day at noon from here on, so the birds and fish are seen in full light; held still while the light comes.
await ui.click("bar/Top_Pause");
park.setDayMode("day");
park.setTime(0.5);
await frames(150);
await ui.click("bar/Top_Pause");
const same = (b: { col: number; row: number }) => Math.hypot(b.col - gull.col, b.row - gull.row) < 1;
// The camera follows the gull while it goes for the guest, then stays where it struck.
let aim = gull;
let after = 0;
let shot = 0;
for (let i = 0; i < 300 && after < 4; ++i) {
    const close = after > 0 || (typeof gull.toGuest === "number" && gull.toGuest < 4);
    if (close) {
        await look_at(aim, 5, aim.height + 3, 1.6 * (aim.height - ground(aim)));
        await screenshot(`a gull going for a guest ${++shot}`);
    }
    await park.advance(close ? 0.15 : 0.25);
    const next = park.wildBirds().find((b) => b.kind === "gull" && same(b));
    if (next === undefined) break;
    if (next.attacking) aim = next;
    else ++after;
    gull = next;
}
expect(after > 0, "the gull struck");

// Fish: a school in the lake, seen from under the water just behind it.
const school = () => park.wildBirds().find((b) => b.kind === "mackerel");
for (let i = 0; i < 10 && !school(); ++i) debug.use("add_fish");
const fish = must(school(), "a school of fish");
const surface = map.tile(Math.floor(fish.col), Math.floor(fish.row))?.water;
expect(surface !== undefined, "the fish in water");
await park.advance(3);
const swimming = must(school(), "the school still there");
await look_at(swimming, 4, surface! - 1, 2);
await screenshot("fish in the lake");

expect(debug.use("remove_wild_birds") >= 3, "the birds taken out");
expect(park.wildBirds().length === 0, "no birds left");
