// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tutorial park Tutorial3: the guide leads each step until what it waits for happens, up to step 4, which
// waits on the coaster's window, opened from the park, which this walk cannot do yet.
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
const step = must(tutorial.step(), "the guide");
await screenshot(`step_${reached + 1}`);
expect(reached + 1 >= 4, `step 4 reached, got ${reached + 1}`);
expect(!step.continue, "the step waits on what it asks for, with no Continue");
