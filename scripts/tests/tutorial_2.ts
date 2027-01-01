// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tutorial park Tutorial2: played as a player would, each step led until what it waits for happens, with
// Continue where a step offers it, to the last step: no step leaves the player with Quit alone.
//
//   ./nob script scripts/tests/tutorial_2.ts -- --no-audio

export {};

await park.open("Tutorials/Tutorial2.dat");
await until(() => tutorial.step()?.limited === true, 300, "the guide to lead");
const reached = await walk_tutorial({
    at: {
        // Clicked as a player does, so a window over the row would stop it.
        3: async () => {
            const wooden = "build_list/content/list/view/content/WoodenRC";
            await scroll_to(wooden);
            await ui.click(wooden);
            await frames(5);
            expect(
                ui.find("design_browser") !== undefined,
                "the wooden coaster's designs from a click in the build list",
            );
        },
        // The first saved design, a heading and two rows below the custom track in the window's units (a button
        // is 22 of them high), then Build this.
        4: async () => {
            const list = must(ui.find("design_browser/content/list"), "the designs");
            const button = must(ui.find("design_browser/content/build"), "Build this");
            await pointer.click(list.x, list.top + (18 + 16 * 2) * ((button.bottom - button.top) / 22));
            await frames(5);
            await ui.click("design_browser/content/build");
        },
        // The coaster's window, as clicking it in the park opens it.
        23: () => rides.show(must(rides.list().at(-1), "the coaster").index),
    },
});
await screenshot(`step_${reached + 1}`);
const count = must(tutorial.step(), "the guide").count;
expect(reached + 1 === count, `the last step reached, got ${reached + 1} of ${count}`);
