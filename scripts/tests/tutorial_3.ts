// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tutorial park Tutorial3: played as a player would, each step led until what it waits for happens, with
// Continue where a step offers it, to the last step: no step leaves the player with Quit alone. On the way: a
// press on a control the first step shuts does nothing, the control it names pulses, and the tile the station
// goes on glows.
//
//   ./nob script scripts/tests/tutorial_3.ts -- --no-audio

export {};

await park.open("Tutorials/Tutorial3.dat");
await until(() => tutorial.step()?.limited === true, 300, "the guide to lead");
// The scenery tools are shut while the first step points at the rides.
const first = must(tutorial.step(), "the first step");
expect(first.flashing !== null, "the first step to make a control flash");
await click_tool("Scenery");
await frames(10);
expect(ui.find("tools/Scenery/Obj_Scenery_Adverts") === undefined, "no scenery menu from a shut button");
expect(tutorial.step()?.index === 0, "the first step still shown");
await screenshot("blocked_press");
// Two moments of the pulse, a third of a second apart: whole, then shrunk.
await frames(20);
await screenshot("flashing_a");
await frames(10);
await screenshot("flashing_b");
// Clicked as a player does: the step's window in the middle must not hide the row.
const pick = {
    2: async () => {
        const wooden = "build_list/content/list/view/content/WoodenRC";
        await scroll_to(wooden);
        await ui.click(wooden);
        await frames(5);
        expect(build.construction() !== undefined, "the wooden coaster picked with a click in the build list");
    },
};
let reached = await walk_tutorial({ last: 3, at: pick });
const tiles = must(tutorial.step()?.trackTiles, "a step marking where the station goes");
await look_down(tiles.col0 + 0.5, tiles.row0 + 0.5, 12);
await screenshot("glowing_tile");
reached = await walk_tutorial();
await screenshot(`step_${reached + 1}`);
const count = must(tutorial.step(), "the guide").count;
expect(reached + 1 === count, `the last step reached, got ${reached + 1} of ${count}`);
