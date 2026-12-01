// SPDX-License-Identifier: GPL-3.0-or-later
//
// The first tutorial, looking round with the camera: each step waits for Continue, and while it shows only the
// guide takes presses, the park and the tool row shut, the camera still free.
//
//   ./nob script scripts/tests/tutorial_1.ts -- --no-audio

export {};

await park.open("Tutorials/Tutorial1.dat");
await until(() => tutorial.step()?.limited === true, 300, "the guide to lead");
const first = must(tutorial.step(), "the first step");
expect(first.limited && !first.parkView, "the first step to shut the park and the tools");
await screenshot("first_step");
// A press on the park does nothing while the step shuts it.
await pointer.click(0.5, 0.5);
await frames(5);
expect(ui.find("info") === undefined, "no window from a press on the park");
const reached = await walk_tutorial({
    shots: [5, 6, 7],
    // The coaster's window, as clicking its track opens it.
    at: {
        5: () =>
            rides.show(
                must(
                    rides.list().find((r) => r.kind === "tracked"),
                    "the coaster",
                ).index,
            ),
    },
});
expect(reached + 1 === first.count, `the last step, reached ${reached + 1} of ${first.count}`);
await screenshot("last_step");
