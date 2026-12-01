// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tutorial park Tutorial5: the guide leads each step until what it waits for happens, up to step 7, which
// waits on a special piece, once there is track to add one to, which this walk cannot do yet.
//
//   ./nob script scripts/tests/tutorial_5.ts -- --no-audio

export {};

await park.open("Tutorials/Tutorial5.dat");
await until(() => tutorial.step()?.limited === true, 300, "the guide to lead");
const reached = await walk_tutorial();
const step = must(tutorial.step(), "the guide");
await screenshot(`step_${reached + 1}`);
expect(reached + 1 >= 7, `step 7 reached, got ${reached + 1}`);
expect(!step.continue, "the step waits on what it asks for, with no Continue");
