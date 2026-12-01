// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tutorial park Tutorial3: played as a player would, each step led until what it waits for happens, with
// Continue where a step offers it, to the last step: no step leaves the player with Quit alone.
//
//   ./nob script scripts/tests/tutorial_3.ts -- --no-audio

export {};

await park.open("Tutorials/Tutorial3.dat");
await until(() => tutorial.step()?.limited === true, 300, "the guide to lead");
const reached = await walk_tutorial({
    at: {
        2: () =>
            expect(build.pick("tracks/coasters/WoodenRC/WoodenRC", "WoodenRC"), "the wooden coaster in the build list"),
    },
});
await screenshot(`step_${reached + 1}`);
const count = must(tutorial.step(), "the guide").count;
expect(reached + 1 === count, `the last step reached, got ${reached + 1} of ${count}`);
