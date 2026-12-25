// SPDX-License-Identifier: GPL-3.0-or-later
//
// A ride whose tune is a file neither the game's music folder nor the player's has: World of the Sea names an mp3
// the game only ships as a wma. Its window says the music is not found and names the file, which the ride keeps.
//
//   ./nob script scripts/tests/missing_music.ts -- --no-audio

export {};

await park.open("Campaigns/Base/Soaked/WorldOfTheSea.dat");
await park.ready();
await ui.click("bar/Top_Pause");

const ride = must(
    rides.list().find((r) => !r.demolished && r.music !== ""),
    "a ride with a tune",
);
log("ride", ride.name, "music", ride.music);
rides.show(ride.index);
await until(() => ui.find("info/body/Rct3pp_MusicMissing_label") !== undefined, 120, "the tune shown as missing");
const shown = must(ui.find("info/body/Rct3pp_MusicMissing_label"), "the missing tune's line");
log("shown", shown.text);
expect(shown.text?.includes(ride.music) === true, `the file named, not ${shown.text}`);
await frames(5);
await screenshot("missing_music");
expect(rides.list()[ride.index].music === ride.music, "the tune kept by its file name");
