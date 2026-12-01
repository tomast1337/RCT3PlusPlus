// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tutorial park Tutorial_AOP0_1: the guide leads each step until what it waits for happens, from the first step to
// the last.
//
//   ./nob script scripts/tests/tutorial_aop0_1.ts -- --no-audio

export {};

await park.open("Tutorials/Tutorial_AOP0_1.dat");
await until(() => tutorial.step()?.limited === true, 300, "the guide to lead");
const reached = await walk_tutorial();
const step = must(tutorial.step(), "the guide");
await screenshot(`step_${reached + 1}`);
expect(reached + 1 === step.count, `the last step, reached ${reached + 1} of ${step.count}`);
