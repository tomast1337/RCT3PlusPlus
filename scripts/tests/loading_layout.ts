// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loading screen as the layout file measures it: the frame drawn as a park starts to load, with the logo,
// the heading, the bar and the stages in one column. A file in the layout folder of the data folder's config/ that sets
// measures under "loading" changes that column.
//
//   ./nob script scripts/tests/loading_layout.ts -- --no-intro --no-audio --seed 1
//   RCT3PP_DATA=<a folder holding config/layout/NAME.json> ./nob script scripts/tests/loading_layout.ts -- ...

export {};

await screenshot("startup");
await until(() => ui.find("front") !== undefined, 1200, "the front screen");
await frames(5);
// Asked for in the same frame as the park, so the picture is of the loading screen that frame draws.
const shown = screenshot("park");
await park.open("Campaigns/Base/BlankLandscape.dat");
await shown;
expect(park.loaded(), "the park loaded behind the screen");
