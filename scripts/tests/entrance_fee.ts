// SPDX-License-Identifier: GPL-3.0-or-later
//
// The entrance fee: the park window and the finances summary give it arrows where the scenario lets the player
// change it, a step of 1.00 a press, and show it as a plain number with a note where the scenario fixes it.
//
//   ./nob script scripts/tests/entrance_fee.ts -- --no-intro --no-audio

export {};

const kPark = "PID_Title";
const kFinances = "FinancialManagement_Title";

async function open_window(item: string, title: string): Promise<void> {
    if (ui.find(`tools/Management/${item}`) === undefined)
        await ui.click(`tools/Management/${must(ui.children("tools/Management"), "tools/Management shown")[0]}`);
    await until(() => ui.find(`tools/Management/${item}`) !== undefined, 120, "the management menu");
    await ui.click(`tools/Management/${item}`);
    await until(() => under(title, "FinancialSummary_EntranceFee_value") !== undefined, 120, `the fee in ${title}`);
    await frames(10);
}

async function close_window(title: string): Promise<void> {
    await ui.click(must(under(title, "close"), `close under ${title}`));
    await until(() => ui.find(title) === undefined, 120, `${title} to close`);
}

const fee = (title: string): string | undefined =>
    ui.find(must(under(title, "FinancialSummary_EntranceFee_value"), `the fee in ${title}`))?.text;

/** Presses the fee's upper arrow in `title` and waits for the page to show the new fee. */
async function raise(title: string): Promise<void> {
    const arrows = must(
        ui.find(must(under(title, "FinancialSummary_EntranceFee"), `the fee's arrows in ${title}`)),
        "the fee's arrows shown",
    );
    await pointer.click(arrows.x, arrows.top + (arrows.bottom - arrows.top) / 4);
    await frames(70);
}

// A scenario that fixes the fee: no arrows, the plain number.
await park.open("Campaigns/Base/Gunslinger.dat");
await until(() => ui.find("tools/Paths/Obj_Paths") !== undefined, 1200, "the park");
await open_window("Man_Park", kPark);
expect(under(kPark, "FinancialSummary_EntranceFee") === undefined, "no arrows where the fee is fixed");
await screenshot("fee_fixed");
await close_window(kPark);

// One that lets the player change it: 5.00 to start with, a step up on each window.
await park.open("Campaigns/Base/NewBlood.dat");
await until(() => ui.find("tools/Paths/Obj_Paths") !== undefined, 1200, "the park");
await open_window("Man_Park", kPark);
log("park window", fee(kPark));
await raise(kPark);
log("raised", fee(kPark));
expect((fee(kPark) ?? "").includes("6.00"), `the fee a step up on the park window, not ${fee(kPark)}`);
await screenshot("fee_park_window");
await close_window(kPark);
await open_window("Man_Finances", kFinances);
await raise(kFinances);
log("finances", fee(kFinances));
expect((fee(kFinances) ?? "").includes("7.00"), `the fee a step up on the finances summary, not ${fee(kFinances)}`);
await screenshot("fee_finances");
quit(0);
