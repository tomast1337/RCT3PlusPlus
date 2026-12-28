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

// A gull that has pecked at a few pieces goes for a guest: seen the moment it strikes.
debug.use("drop_litter", 200);
for (let i = 0; i < 4; ++i) debug.use("add_gulls");
// Followed till it strikes, then the park is held still on the guest it struck.
const near = () => park.wildBirds().find((b) => b.attacking && typeof b.toGuest === "number" && b.toGuest < 6);
await park.advanceUntil(() => near() !== undefined, 900, "a gull at a guest's head");
let struck = must(near(), "a gull at a guest's head");
for (
    let i = 0;
    i < 200 && park.wildBirds().some((b) => b.attacking && Math.hypot(b.col - struck.col, b.row - struck.row) < 1);
    ++i
) {
    struck = must(
        park.wildBirds().find((b) => b.attacking && Math.hypot(b.col - struck.col, b.row - struck.row) < 1),
        "the gull",
    );
    await park.advance(0.25);
}
expect(
    !park.wildBirds().some((b) => b.attacking && Math.hypot(b.col - struck.col, b.row - struck.row) < 1),
    "the gull struck",
);
await ui.click("bar/Top_Pause");
await frames(3);
await look_down(struck.col, struck.row, 10);
await screenshot("a guest a gull flew at");
await ui.click("bar/Top_Pause");

// Fish: a school in the lake, under the surface.
const school = () => park.wildBirds().find((b) => b.kind === "mackerel");
for (let i = 0; i < 10 && !school(); ++i) debug.use("add_fish");
const fish = must(school(), "a school of fish");
expect(map.tile(Math.floor(fish.col), Math.floor(fish.row))?.water !== undefined, "the fish in water");
await park.advance(3);
const swimming = must(school(), "the school still there");
await look_down(swimming.col, swimming.row, 16);
await screenshot("fish in the lake");

expect(debug.use("remove_wild_birds") >= 3, "the birds taken out");
expect(park.wildBirds().length === 0, "no birds left");
