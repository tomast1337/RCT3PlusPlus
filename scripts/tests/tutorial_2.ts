// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tutorial park Tutorial2: the guide leads each step until what it waits for happens, up to step 5, which
// waits on the construction panel, after Build this in the designs window, which this walk cannot do yet.
//
//   ./nob script scripts/tests/tutorial_2.ts -- --no-audio

export {};

await park.open("Tutorials/Tutorial2.dat");
await until(() => tutorial.step()?.limited === true, 300, "the guide to lead");
const reached = await walk_tutorial({
    at: {
        3: () =>
            expect(
                build.pick("tracks/coasters/WoodenRC/WoodenRC", "WoodenRC", "designs"),
                "the wooden coaster in the build list",
            ),
    },
});
const step = must(tutorial.step(), "the guide");
await screenshot(`step_${reached + 1}`);
expect(reached + 1 >= 5, `step 5 reached, got ${reached + 1}`);
expect(!step.continue, "the step waits on what it asks for, with no Continue");
