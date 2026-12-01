// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tutorial park Tutorial_AOP0_2: the guide leads each step until what it waits for happens, up to step 5, which
// waits on a control we lack yet and so offers Continue.
//
//   ./nob script scripts/tests/tutorial_aop0_2.ts -- --no-audio

export {};

await park.open("Tutorials/Tutorial_AOP0_2.dat");
await until(() => tutorial.step()?.limited === true, 300, "the guide to lead");
const reached = await walk_tutorial();
const step = must(tutorial.step(), "the guide");
await screenshot(`step_${reached + 1}`);
expect(reached + 1 === 5, `step 5 reached, got ${reached + 1}`);
expect(step.continue && step.waits.some((w) => w.key === null), "Continue offered for a control we lack");
