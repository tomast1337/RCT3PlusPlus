// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tutorial park Tutorial_AOP0_4: the guide leads each step until what it waits for happens, up to step 3, which
// waits on a firework base picked to place, which this walk cannot do yet.
//
//   ./nob script scripts/tests/tutorial_aop0_4.ts -- --no-audio

export {};

await park.open("Tutorials/Tutorial_AOP0_4.dat");
await until(() => tutorial.step()?.limited === true, 300, "the guide to lead");
const reached = await walk_tutorial();
const step = must(tutorial.step(), "the guide");
await screenshot(`step_${reached + 1}`);
expect(reached + 1 >= 3, `step 3 reached, got ${reached + 1}`);
expect(!step.continue, "the step waits on what it asks for, with no Continue");
