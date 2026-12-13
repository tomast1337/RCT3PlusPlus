// SPDX-License-Identifier: GPL-3.0-or-later
//
// The care of an enclosure's fence, seen from a viewing gallery onto it. In a park of the Wild! expansion, a
// gallery's window has a maintenance tab for the fence of its enclosure: how reliable and how whole the fence is,
// the interval mechanics look it over at, the minutes since they last did and since it last broke, and a button that
// calls a mechanic to it. Called, one of the park's mechanics goes and looks it over.
//
//   ./nob script scripts/tests/fence_care.ts -- --no-intro --no-audio --seed 1

export {};

await park.open("Campaigns/Base/Wild/ScrubGardens.dat", { sandbox: false });
await park.ready();
await frames(10);
type Gallery = Extract<RideInfo, { kind: "gallery" }>;
const galleries = rides.list().filter((r): r is Gallery => r.kind === "gallery" && !r.demolished);
expect(galleries.length > 0, "the park's viewing galleries");
const gallery = galleries[0];
await park.advance(120); // The fence ages a while unlooked at

const at = gallery.panels[gallery.panels.length >> 1];
await look_down(at.col, at.row, 30);
rides.show(gallery.index);
await until(() => ui.find("info/Attraction_Maintenance") !== undefined, 120, "the gallery's maintenance tab");
await ui.click("info/Attraction_Maintenance");
await frames(5);
log("page", JSON.stringify(ui.children("info/body")));
const line = (key: string) => {
    const path = must(under("info", `${key}_value`) ?? under("info", key), `${key} on the page`);
    return must(ui.find(path), `${key} shown`).text ?? "";
};
for (const key of [
    "EnclosureMaintenanceDialogLabel_Stability",
    "EnclosureMaintenanceDialogLabel_Condition",
    "EnclosureMaintenanceDialogLabel_TimeSinceLastInspection",
    "EnclosureMaintenanceDialogLabel_TimeSinceLastBreakdown",
])
    log(key, line(key));
const since = () => Number.parseInt(line("EnclosureMaintenanceDialogLabel_TimeSinceLastInspection"), 10);
expect(since() >= 2, `minutes since the fence was looked over, not ${since()}`);
expect(under("info", "RideMaintenanceDialogLabel_Inspection") !== undefined, "the inspection interval list");
await screenshot("fence_care_window");

const mechanics = () => staff().filter((s) => s.role === "mechanic");
log(`${mechanics().length} mechanics`);
expect(mechanics().length > 0, "mechanics in the park");
await ui.click(must(under("info", "Staff_JobIsMechanicIcon"), "the call-a-mechanic button"));
await park.advanceUntil(() => since() === 0, 900, "the fence looked over by the mechanic called");
await frames(5);
await screenshot("fence_care_inspected");
await ui.click("info/close");
