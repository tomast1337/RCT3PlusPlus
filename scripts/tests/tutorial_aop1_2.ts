// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tutorial park Tutorial_AOP1_2: played as a player would, each step led until what it waits for happens, with
// Continue where a step offers it, to the last step: no step leaves the player with Quit alone.
//
//   ./nob script scripts/tests/tutorial_aop1_2.ts -- --no-audio

export {};

await park.open("Tutorials/Tutorial_AOP1_2.dat");
await until(() => tutorial.step()?.limited === true, 300, "the guide to lead");
const reached = await walk_tutorial({
    at: {
        // An animal's window, as clicking it in the park opens it.
        1: () => animals.open(must(animals.list()[0], "an animal").id),
        // An animal house's window, as clicking it in the park opens it.
        7: () => park.showObject(must(animals.houses()[0], "an animal house").object),
    },
});
await screenshot(`step_${reached + 1}`);
const count = must(tutorial.step(), "the guide").count;
expect(reached + 1 === count, `the last step reached, got ${reached + 1} of ${count}`);
