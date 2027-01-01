// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tutorial park Tutorial_AOP1_6: played as a player would, each step led until what it waits for happens, with
// Continue where a step offers it, to the last step: no step leaves the player with Quit alone.
//
//   ./nob script scripts/tests/tutorial_aop1_6.ts -- --no-audio

export {};

await park.open("Tutorials/Tutorial_AOP1_6.dat");
await until(() => tutorial.step()?.limited === true, 300, "the guide to lead");
const reached = await walk_tutorial({
    // The custom image browser opened from the billboards' list, closed with the list as a player tidies up.
    at: {
        4: async () => {
            if (ui.find("picture_browser") !== undefined) await ui.click("picture_browser/close");
            await ui.click("build_list/close");
        },
    },
});
await screenshot(`step_${reached + 1}`);
const count = must(tutorial.step(), "the guide").count;
expect(reached + 1 === count, `the last step reached, got ${reached + 1} of ${count}`);
