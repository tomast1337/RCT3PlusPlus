// SPDX-License-Identifier: GPL-3.0-or-later
//
// The attractions window's tabs: rides, shops, facilities, pools, viewing galleries, animals, and all of them at
// once. A zoo lists its galleries on their own tab, not with the facilities, open or closed (never broken down), and its animals with what each is
// doing; a row opens the animal's window. Given a park with a pool complex, it lists each complex once on the
// pools tab instead, saying how many are in it, and a row opens the window of the complex's first room. Each tab is
// kept as a screenshot.
//
//   ./nob script scripts/tests/attraction_tabs.ts -- --no-intro --no-audio --seed 1 [--park PARK]

export {};

const kWindow = "AttractionListDialog_Title";
const kTabs = [
    "AttractionListDialogIconRides",
    "AttractionListDialogIconShopsStalls",
    "AttractionListDialogIconToiletsKiosks",
    "Obj_Pools",
    "EnclosureMaster_GalleryIcon",
    "Obj_Rides_Animals",
    "AttractionListDialogIconAllAttractions",
];

async function open_list(): Promise<void> {
    if (ui.find("tools/Management/Man_Rides") === undefined)
        await ui.click(`tools/Management/${must(ui.children("tools/Management"), "tools/Management shown")[0]}`);
    await until(() => ui.find("tools/Management/Man_Rides") !== undefined, 120, "the management menu");
    await ui.click("tools/Management/Man_Rides");
    await until(() => ui.find(kWindow) !== undefined, 120, "the attractions window");
}

/** Picks the tab with `icon` and gives the table's rows. */
async function tab(icon: string): Promise<string[][]> {
    await ui.click(must(under(kWindow, icon), `the ${icon} tab`));
    await frames(10);
    return must(ui.find(must(under(kWindow, "table"), "the table")), "the table shown").rows ?? [];
}

// A park given: its changing rooms.
await frames(30);
if (park.loaded()) {
    await until(() => ui.find("tools/Paths/Obj_Paths") !== undefined, 1200, "the park");
    await park.advance(5);
    await open_list();
    const pools = await tab("Obj_Pools");
    await screenshot("pools");
    log("pools", pools.map((r) => r.join(" | ")).join("; "));
    expect(pools.length > 0, "the park's pool complexes on the pools tab");
    // The flag's red light closes every complex.
    await ui.click(must(under(kWindow, "Attraction_General_OpenClose"), "open or close all for pools"));
    await until(() => under(kWindow, "Attraction_Button_Closed") !== undefined, 60, "the flag's lights");
    await ui.click(must(under(kWindow, "Attraction_Button_Closed"), "the red light"));
    await park.advance(2);
    const closed = await tab("Obj_Pools");
    log("closed", closed.map((r) => r[1]).join(", "));
    expect(
        closed.every((r) => r[1] === "Closed"),
        "every pool complex closed",
    );
    await screenshot("pools_closed");
    const area = must(ui.find(must(under(kWindow, "table"), "the table")), "the table shown");
    await pointer.click(area.left + 0.05, area.top + 0.04);
    await pointer.click(area.left + 0.05, area.top + 0.04);
    await until(() => ui.find("info") !== undefined, 120, "the changing room's window");
    await frames(10);
    await screenshot("pool_window");
} else {
    // A zoo: galleries and animals.
    await park.open("Campaigns/Base/Wild/RunDownZoo.dat", { sandbox: false });
    await until(() => ui.find("tools/Paths/Obj_Paths") !== undefined, 1200, "the park");
    await park.advance(5);
    await open_list();
    for (const icon of kTabs) expect(under(kWindow, icon) !== undefined, `the ${icon} tab`);
    // Every heading and status fits its column: the rides' seven figures beside the name.
    await tab("AttractionListDialogIconRides");
    await screenshot("zoo_rides");
    const facilities = await tab("AttractionListDialogIconToiletsKiosks");
    await screenshot("zoo_facilities");
    const galleries = await tab("EnclosureMaster_GalleryIcon");
    expect(under(kWindow, "Attraction_General_OpenClose") !== undefined, "open or close all for galleries");
    await screenshot("zoo_galleries");
    log("galleries", galleries.map((r) => r.join(" | ")).join("; "));
    expect(galleries.length > 0, "the zoo's galleries on their own tab");
    // One of the zoo's galleries is saved as broken down, but a gallery is shown by whether it is open.
    expect(
        galleries.every((r) => r[1] === "Open" || r[1] === "Closed"),
        "every gallery open or closed",
    );
    expect(!facilities.some((r) => galleries.some((g) => g[0] === r[0])), "no gallery among the facilities");
    const animals = await tab("Obj_Rides_Animals");
    await screenshot("zoo_animals");
    log("animals", animals.map((r) => r.join(" | ")).join("; "));
    expect(animals.length > 0, "the zoo's animals listed");
    expect(
        animals.every((r) => r[1] !== ""),
        "each animal says what it is doing",
    );
    expect(under(kWindow, "Attraction_General_OpenClose") === undefined, "no open or close all for animals");
    // A row opens the animal's window.
    const table = must(under(kWindow, "table"), "the table");
    const area = must(ui.find(table), "the table shown");
    // A double click on the first row, under the headings, activates it.
    const first: [number, number] = [area.left + 0.05, area.top + 0.04];
    await pointer.click(...first);
    await pointer.click(...first);
    await until(() => ui.find("info") !== undefined, 120, "the animal's window");
    await frames(10);
    await screenshot("zoo_animal_window");
    await tab("AttractionListDialogIconAllAttractions");
    await screenshot("zoo_all");
}
quit();
