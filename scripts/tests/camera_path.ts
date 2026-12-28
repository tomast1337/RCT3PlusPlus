// SPDX-License-Identifier: GPL-3.0-or-later
//
// A keyed camera flight over a park, recorded with the interface left out: the camera passes through each key,
// the field of view and roll follow the keys, the flight takes the frames its keys' times ask for at the
// recording's rate, and the interface is drawn again once the recording ends. The screenshots and the video's
// frames show no bars, windows, ride camera corner or messages.
//
//   ./nob script scripts/tests/camera_path.ts

export {};

await park.open("Campaigns/Base/VanillaHills.dat");
await frames(10);
const size = map.size();
const c = size.width / 2;
const r = size.height / 2;
const near = (a: number[], b: number[], what: string) =>
    expect(
        Math.hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]) < 0.05,
        `${what}: ${JSON.stringify(a)} near ${JSON.stringify(b)}`,
    );

// The field of view, kept in its range.
const first = camera.fov();
expect(Math.abs(first - 0.9) < 1e-4, `the field of view starts at 0.9, not ${first}`);
expect(camera.fov(5) < 2.2, "a field of view kept from going too wide");
expect(camera.fov(0.01) > 0.1, "a field of view kept from going too narrow");
camera.fov(first);

// A low pass round the middle, climbing out, narrowing the view on the last stretch, with a roll in a turn.
const keys: CameraKey[] = [
    { time: 0, from: { col: c - 20, row: r - 20, up: 40 }, at: { col: c, row: r } },
    { time: 1.5, from: { col: c + 5, row: r - 25, up: 15 }, at: { col: c, row: r }, roll: 0.15 },
    { time: 3, from: { col: c + 25, row: r, up: 30 }, at: { col: c, row: r, up: 5 }, fov: 0.9, roll: 0 },
    {
        time: 4,
        from: { col: c + 30, row: r + 15, up: 60 },
        at: { col: c - 5, row: r + 5 },
        fov: 0.45,
        easing: "easeOut",
    },
];
const start = camera.sample(keys, 0);
const end = camera.sample(keys, 4);
const middle = camera.sample(keys, 1.5);
expect(Math.abs(middle.roll - 0.15) < 1e-4, `the roll at the second key, not ${middle.roll}`);
expect(Math.abs(end.fov - 0.45) < 1e-4, `the last key's field of view, not ${end.fov}`);
expect(Math.abs(camera.sample(keys, 0.75).fov - 0.9) < 1e-4, "fov left out carries on from the camera's");

ui.hide(true);
expect(ui.hidden(), "the interface hidden");
await frames(2);
await screenshot("hidden_by_script");
ui.hide(false);
expect(!ui.hidden(), "the interface drawn again");

record.start({ path: "camera_path.mp4", fps: 30, hideInterface: true });
await frames(1);
const flight = camera.fly(keys);
expect(camera.flying(), "the flight playing");
let shot = false;
await Promise.race([
    flight,
    (async () => {
        await frames(45); // Half way: the second key
        await screenshot("in_flight");
        shot = true;
    })(),
]);
await flight;
const landed = camera.view();
near(landed.eye, end.from, "the eye at the last key");
near(landed.target, end.at, "the target at the last key");
expect(Math.abs(landed.fov - 0.45) < 1e-4, `the view as narrow as the last key, not ${landed.fov}`);
await frames(5);
const recorded = await record.stop();
log("recorded", JSON.stringify(recorded));
expect(shot, "a screenshot in flight");
expect(recorded.problem === undefined, `no problem, not ${recorded.problem}`);
// The flight's 4 s at 30 frames a second, plus a frame either side and the frames after it.
expect(Math.abs(recorded.frames - (1 + 4 * 30 + 1 + 5)) <= 2, `about 127 frames, not ${recorded.frames}`);
expect(!ui.hidden(), "the interface not left hidden by the recording");
await screenshot("after");

// Stopping a flight leaves the camera where it was.
const stopped = camera.fly(keys);
await frames(10);
camera.stop();
await stopped;
const held = camera.view();
await frames(5);
near(camera.view().eye, held.eye, "the camera staying put after the flight stopped");
// The view a script set stays: put it back for the screenshots of later tests.
camera.fov(first);
near(start.from, camera.sample(keys, -1).from, "before the first key, the first key's view");
