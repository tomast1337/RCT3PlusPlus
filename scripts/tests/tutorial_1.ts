// SPDX-License-Identifier: GPL-3.0-or-later
//
// The first tutorial, looking round with the camera: the first steps wait for Continue, and while they show
// only the guide takes presses, the park and the tool row shut, the camera still free. Then the steps move on
// by themselves as the coaster's window opens, its ride camera starts and stops.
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
        // The view page, where the ride camera's button is marked and the other tabs shut, then the button.
        6: async () => {
            await ui.click("info/Guest_Rides");
            await frames(20);
            expect(ui.find("info/body/RideCamGUI_Enabled") !== undefined, "the ride camera's button on the view page");
            await screenshot("step_7_view");
            await ui.click("info/body/RideCamGUI_Enabled");
        },
    },
});
expect(reached + 1 === first.count, `the last step, reached ${reached + 1} of ${first.count}`);
await screenshot("last_step");
