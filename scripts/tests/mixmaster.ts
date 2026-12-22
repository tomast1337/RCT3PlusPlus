// SPDX-License-Identifier: GPL-3.0-or-later
//
// The MixMaster: the scenery menu's fireworks item opens the Displays window beside the launchers' list. A display
// is added, given music and opened in the sequencer; clicks on its lanes put a firework, a laser and a water jet on
// the timeline from the effect palette, a bar dragged moves its shot, and a shot picked is tied to a launcher by a
// click on one in the park. Play runs the display from the marker, as the park would, and Stop ends it; saved and
// loaded, the display is still there. Give it a park
// with firework launchers placed:
//
//   ./nob script scripts/tests/mixmaster.ts -- --no-intro --no-audio --seed 1 --park PARK

export {};

await until(() => park.loaded(), 1200, "the park");
await frames(10);
park.setDayMode("night");
const before = park.displays().length;

// The fireworks item opens the Displays window.
await ui.click(`tools/Scenery/${must(ui.children("tools/Scenery"), "tools/Scenery shown")[0]}`);
await until(() => ui.find("tools/Scenery/Obj_Scenery_FireworkSources") !== undefined, 120, "the scenery menu");
await ui.click("tools/Scenery/Obj_Scenery_FireworkSources");
await until(() => ui.find("mixmaster_displays") !== undefined, 120, "the Displays window");
await ui.click("mixmaster_displays/content/TT_FireworkDisplaysWindow_AddDisplay");
await frames(2);
expect(park.displays().length === before + 1, "a display added");

// Interface units in shares of the view across and down, from a window's width and height made.
const unit = (path: string, width: number, height: number) => {
    const w = must(ui.find(path), path);
    return { x: (w.right - w.left) / width, y: (w.bottom - w.top) / height };
};
// Picked, given the second tune, and opened in the sequencer.
const row = (path: string, index: number) => {
    const list = must(ui.find(path), path);
    const u = unit("mixmaster_displays", 420, 260);
    return [list.left + 20 * u.x, list.top + (index + 0.5) * 18 * u.y] as [number, number];
};
await pointer.click(...row("mixmaster_displays/content/displays", before));
await pointer.click(...row("mixmaster_displays/content/FireworkMaster_SelectMusic_TT", 1));
await frames(2);
const made = () => park.displays()[before];
await screenshot("mixmaster_displays");
expect(made().music !== "", "the display has music");
await ui.click("mixmaster_displays/content/TT_FireworkDisplaysWindow_EditDisplay");
await until(() => ui.find("mixmaster_sequencer") !== undefined, 120, "the sequencer");
await frames(30);

// A click on a lane asks for an effect: one of each kind, a few seconds apart, on lanes down the timeline.
const timeline = () => must(ui.find("mixmaster_sequencer/content/FireworkMaster_Timeline_TT"), "the timeline");

const tabs = ["Mixmaster_EffectType0", "Mixmaster_EffectType1", "Mixmaster_EffectType2"];
for (let kind = 0; kind < 3; ++kind) {
    const t = timeline();
    const u = unit("mixmaster_sequencer", 760, 300);
    await pointer.click(t.left + (40 + 60 * kind) * u.x, t.top + (16 + 18 * kind + 9) * u.y);
    await until(() => ui.find("mixmaster_palette") !== undefined, 60, "the effect palette");
    await ui.click(`mixmaster_palette/content/kinds/tabs/${tabs[kind]}`);
    const list = `mixmaster_palette/content/kinds/${tabs[kind]}/FireworkMaster_ClickToAdd_TT`;
    const l = must(ui.find(list), list);
    const p = unit("mixmaster_palette", 260, 320);
    await pointer.click(l.left + 20 * p.x, l.top + 9 * p.y);
    if (kind === 0) await screenshot("mixmaster_palette");
    await ui.click("mixmaster_palette/content/ok");
    await until(() => made().shots === kind + 1, 60, `shot ${kind + 1} on the timeline`);
}
log("display", made().name, made().shots, "shots,", made().lasers, "lasers, length", made().length.toFixed(1), "s");
expect(made().lasers === 1, "the laser carries its description");

// The firework's bar dragged later and a lane down moves its shot.
{
    const t = timeline();
    const u = unit("mixmaster_sequencer", 760, 300);
    await pointer.drag([t.left + 42 * u.x, t.top + 25 * u.y], [t.left + 140 * u.x, t.top + 61 * u.y], 10);
    await frames(2);
}

// The picked shot tied to a launcher by a click on it.
const launcher = map
    .objects()
    .find((o) => /firework|mortar|cannon|laser|jet|fountain/i.test(o.symbol) && map.screen(o.col, o.row) !== undefined);
if (launcher) {
    // The windows out of the middle of the view, where the launcher shows: the sequencer down to the bottom.
    const w = must(ui.find("mixmaster_sequencer"), "the sequencer");
    await pointer.drag([w.x, w.top + 0.015], [w.x, 0.62], 10);
    await ui.click("mixmaster_displays/close");
    if (ui.find("build_list/close")) await ui.click("build_list/close");
    await look_down(launcher.col + 0.5, launcher.row + 0.5, 20);
    await screenshot("mixmaster_tie");
    // The model stands off its tile's middle and above the ground: the click tries round it until one lands.
    search: for (const up of [0.5, 1, 1.5])
        for (const dc of [0, 0.25, -0.25, 0.5, -0.5])
            for (const dr of [0, 0.25, -0.25, 0.5, -0.5]) {
                const at = map.screen(launcher.col + dc, launcher.row + dr, up);
                if (!at) continue;
                await pointer.click(at.x, at.y);
                await frames(2);
                if (made().launchers === 2) break search;
            }
    log("tied to", launcher.symbol, "launchers", made().launchers);
    expect(made().launchers === 2, "the shot fires from the launcher clicked");
} else log("no launcher in the park to tie a shot to");
await screenshot("mixmaster_sequencer");

// Played from the marker, it runs as the park runs it, its marker following; Stop ends it.
await ui.click("mixmaster_sequencer/content/TT_GUI2_FireworkDisplayDialog_Play");
await frames(2);
expect(made().playing, "the display plays");
await frames(60 * 3);
expect(made().seconds > 1, "the show runs on");
await screenshot("mixmaster_playing");
await ui.click("mixmaster_sequencer/content/TT_GUI2_FireworkDisplayDialog_Stop");
await frames(2);
expect(!made().playing, "Stop ends it");

// Saved and loaded, the display made is still there, with its music, shots and launchers.
const kept = { name: made().name, music: made().music, shots: made().shots, launchers: made().launchers };
// The sequencer, moved down over the toolbar, closed first.
await ui.click("mixmaster_sequencer/close");
await frames(2);
await files_menu("File_SaveGame");
await until(() => ui.find("park_files") !== undefined, 120, "the save window");
await ui.click("park_files/content/open");
await until(() => ui.find("park_files") === undefined, 120, "the save window to close");
await files_menu("File_LoadGame");
await until(() => ui.find("load_question") !== undefined, 120, "the question before loading");
await ui.click("load_question/content/answer1");
const first = "park_files/content/list/view/content/row0";
await until(() => ui.find(first) !== undefined, 120, "the save in the load window");
await ui.click(first);
await ui.click("park_files/content/open");
await until(() => ui.find("park_files") === undefined && park.loaded(), 1200, "the saved park");
await park.ready();
await frames(10);
const back = park.displays()[before];
log("after loading", JSON.stringify(back));
expect(back !== undefined && back.name === kept.name && back.music === kept.music, "the display kept, with its music");
expect(back.shots === kept.shots && back.launchers === kept.launchers, "its shots and launchers kept");
quit();
