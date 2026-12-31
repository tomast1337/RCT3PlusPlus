// SPDX-License-Identifier: GPL-3.0-or-later
//
// The flying camera: a guest renamed with the Lean cheat's name opens the recorder, which lists the park's own camera
// flights; one plays in the main view along its points, pauses and goes on, with screenshots along the way. A new
// flight gets waypoints from the view as it stands, records the view as it moves, is saved to its file and loaded
// back as another flight.
//
//   ./nob script scripts/tests/camera_recorder.ts -- --no-audio

export {};

// A scenario that keeps two camera flights.
await park.open("Campaigns/Base/ChequeredFlag.dat");
await park.ready();
await frames(30);

const name = (key: string): string => must(ui.text(key), `the name under ${key}`);
const guest = must(
    people.list().find((p) => !p.staff),
    "a guest",
).index;
people.rename(guest, name("CheatPeepName_Lean"));
await until(() => ui.find("camera_recorder") !== undefined, 60, "the recorder opened by the cheat");

const content = "camera_recorder/content";
const list = `${content}/flights`;
const button = (key: string) => `${content}/${key}`;
const rows = (): string[] => must(ui.find(list)?.items, "the flights' list");
// A row of the list, 18 units high, the list 230 units high.
const row = (index: number) => {
    const l = must(ui.find(list), list);
    return [l.left + (l.right - l.left) * 0.2, l.top + ((index + 0.5) * 18 * (l.bottom - l.top)) / 230] as [
        number,
        number,
    ];
};
await frames(3);
log("flights", JSON.stringify(rows()));
expect(rows().length === 2, "the park's two flights listed");
expect(ui.find(button("Rct3pp_CameraRecorder_Play"))?.disabled === true, "nothing to play before a flight is picked");

// The park's first flight, played in the main view.
await pointer.click(...row(0));
await frames(2);
expect(ui.find(button("Rct3pp_CameraRecorder_Play"))?.disabled !== true, "a flight picked");
// The park's first flight turns the view where it stands, so the way it looks is what moves.
const looking = () => {
    const v = camera.view();
    return [v.eye[0], v.eye[1], v.eye[2], v.yaw, v.pitch];
};
const apart = (a: number[], b: number[]) => Math.hypot(...a.map((x, i) => x - (b[i] ?? 0)));
const before = looking();
await ui.click(button("Rct3pp_CameraRecorder_Play"));
await frames(2);
expect(camera.flying(), "the flight playing");
await screenshot("flight_start");
await frames(60);
await screenshot("flight_along");
expect(apart(looking(), before) > 0.01, "the view flown away from where it was");

// Paused, the view holds; played again, it goes on.
await ui.click(button("Rct3pp_CameraRecorder_Pause"));
await frames(2);
const held = looking();
await frames(20);
const still = looking();
expect(apart(still, held) < 1e-4, "the view held while paused");
expect(camera.flying(), "a paused flight still there");
await ui.click(button("Rct3pp_CameraRecorder_Play"));
await frames(30);
expect(apart(looking(), still) > 1e-3, "the flight going on after the pause");
await screenshot("flight_on");
await ui.click(button("Rct3pp_CameraRecorder_Stop"));
await frames(2);
expect(!camera.flying(), "the flight stopped");

// A new flight: two waypoints from two views, then a short recording as the view moves.
const count = rows().length;
await ui.click(button("FlyingCameraDialog_NewRoute"));
await frames(2);
const size = map.size();
camera.look({ col: size.width / 2, row: size.height / 2 }, { col: size.width / 2 - 20, row: size.height / 2, up: 30 });
await ui.click(button("Rct3pp_CameraRecorder_Waypoint"));
camera.look({ col: size.width / 2, row: size.height / 2 }, { col: size.width / 2, row: size.height / 2 - 20, up: 20 });
await ui.click(button("Rct3pp_CameraRecorder_Waypoint"));
await ui.click(button("Rct3pp_CameraRecorder_Record"));
await frames(2);
expect(ui.find(button("Rct3pp_CameraRecorder_Record"))?.on === true, "recording");
for (let i = 0; i < 6; ++i) {
    camera.look(
        { col: size.width / 2 + i, row: size.height / 2 },
        { col: size.width / 2 + 20, row: size.height / 2, up: 25 + i },
    );
    await frames(10);
}
await ui.click(button("Rct3pp_CameraRecorder_Record"));
await frames(2);
expect(ui.find(button("Rct3pp_CameraRecorder_Record"))?.on !== true, "recording stopped");
expect(rows().length === count + 1, `a flight added to the ${count}`);
await screenshot("recorder");

// Saved to its file and loaded back as one more.
await ui.click(button("Rct3pp_CameraRecorder_Save"));
await frames(3);
expect(
    park.messages().some((m) => m.key === "Rct3pp_CameraRecorder_Saved"),
    "the player told the flight was saved",
);
await ui.click(button("Rct3pp_CameraRecorder_Load"));
await frames(3);
expect(rows().length === count + 2, "the saved flight loaded back");
await ui.click(button("Rct3pp_CameraRecorder_Play"));
await frames(2);
expect(camera.flying(), "the loaded flight playing");
await until(() => !camera.flying(), 900, "the loaded flight to end");
