// SPDX-License-Identifier: GPL-3.0-or-later
//
// What rct3++ gives scripts run with `rct3pp --script FILE.js` (app/scene/script_host.hpp). Positions are
// shares of the game's view, 0 to 1 from the top-left corner.
//
// Branded numbers: tsc checks the brand and erases it, so scripts still run on plain numbers.
// - Places in a list (RideIndex, StallIndex, PersonIndex) and placed objects' ids (PlacedObjectId) are strict: take
//   them from the API (each list item's `index`, pathItems()' `object`), or cast a literal (`3 as RideIndex`), which
//   marks it as a magic number.
// - Units (Money in hundredths, Tiles, WorldUnits, Seconds, Frames) are loose: plain numbers and sums pass, but a
//   value the API gave in one unit is refused where another is meant.

/** A ride's place in rides.list(), as its `index`. */
type RideIndex = number & { readonly __brand: "RideIndex" };
/** A stall's place in stalls.list(), as its `index`. */
type StallIndex = number & { readonly __brand: "StallIndex" };
/** A person's place in people.list(), as their `index`. */
type PersonIndex = number & { readonly __brand: "PersonIndex" };
/** A placed object's id, as park.pathItems() gives it. */
type PlacedObjectId = number & { readonly __brand: "PlacedObjectId" };
/** Hundredths of the currency. */
type Money = number & { readonly __unit?: "Money" };
/** Tiles across the map: col 3.5 is the middle of column 3. */
type Tiles = number & { readonly __unit?: "Tiles" };
/** World units, as heights above the ground and the camera's points are given. */
type WorldUnits = number & { readonly __unit?: "WorldUnits" };
/** Seconds of the park's own time. */
type Seconds = number & { readonly __unit?: "Seconds" };
/** Frames drawn. */
type Frames = number & { readonly __unit?: "Frames" };

/** A kind of marketing campaign: coupons for free entry, advertising, or coupons for free rides on one ride. */
type CampaignKind = "parkVouchers" | "advertising" | "attractionVouchers";

/** Waits `count` frames (1 when left out). */
declare function frames(count?: Frames): Promise<void>;
/** Waits frame by frame until `check` returns true; throws, naming `what`, after `limit` frames (300). */
declare function until(check: () => boolean, limit?: Frames, what?: string): Promise<void>;
/** Writes its arguments to the game's log, under "script". */
declare function log(...values: unknown[]): void;
/** Saves a screenshot, named `name` in the script's report; resolves once it is written. */
declare function screenshot(name?: string): Promise<void>;
/** The script's own arguments: those after a second `--`, as in `./nob script FILE -- --no-audio -- --strict`. */
declare function args(): string[];
/** Writes `text` to the file named `file` in the script's report; false when the run has no report. */
declare function report(file: string, text: string): boolean;
/** Leaves the game with `code` (0 when left out). */
declare function quit(code?: number): void;

/** Throws "expected `what`" unless `ok`. */
declare function expect(ok: boolean, what: string): void;
/** `value`, or throws "expected `what`" when it is undefined or null: for a lookup the script relies on. */
declare function must<T>(value: T | undefined | null, what: string): T;
/** The path of the first widget named `name` anywhere below the one at `path`, or undefined. */
declare function under(path: string, name: string): string | undefined;
/** Where the middle of tile (col, row) is on screen; throws when it is not in sight. */
declare function on_view(col: Tiles, row: Tiles): [number, number];
/** Points the camera down at tile (col, row) from the south, `up` (30) above it, and waits for it to draw. */
declare function look_down(col: Tiles, row: Tiles, up?: WorldUnits): Promise<void>;
/** Clicks the first button of the tool bar menu `tool` (such as "Land"), which opens or closes it. */
declare function click_tool(tool: string): Promise<void>;
/** Clicks `item` in the files menu, opening the menu first when it is shut. */
declare function files_menu(item: string): Promise<void>;
/** The tab of the open info window whose name holds `part` (lower case), or undefined. */
declare function info_tab(part: string): string | undefined;
/** Whether a path lies on tile (col, row). */
declare function has_path(col: Tiles, row: Tiles): boolean;
/** `person`, or throws "expected `what`" when it is missing or the simulation does not walk them. */
declare function walked<P extends Person>(
    person: P | undefined | null,
    what: string,
): Exclude<P, { state?: undefined }>;
/** `ride`, or throws "expected `what`" when it is missing or has no track. */
declare function tracked(ride: RideInfo | undefined | null, what: string): RideInfo & { kind: "tracked" };
/** The staff among people.list(). */
declare function staff(): Extract<Person, { staff: true }>[];
/** The people swimming, among people.list(). */
declare function swimmers(): (Person & { state: "swimming" })[];

declare namespace pointer {
    function move(x: number, y: number): void;
    /** Holds the left button down, or the right one with "right". */
    function press(button?: "right"): void;
    function release(button?: "right"): void;
    /** Holds the right or the middle button down, or lets it go. */
    function button(which: "right" | "middle", held: boolean): void;
    /** Holds Shift down with the pointer, or lets it go. */
    function shift(on: boolean): void;
    /** Holds Control down with the pointer, or lets it go. */
    function control(on: boolean): void;
    /** Turns the wheel `notches` for one frame, positive away from the user. */
    function wheel(notches: number): void;
    /** Moves to (x, y), presses and lets go; the right button with "right". */
    function click(x: number, y: number, button?: "right"): Promise<void>;
    /** Presses at `from`, moves to `to` over `count` frames and lets go; the right button with "right". */
    function drag(from: [number, number], to: [number, number], count?: Frames, button?: "right"): Promise<void>;
}

declare namespace keys {
    /** Presses the keys written as "Ctrl+V", "Shift+Left" or "Enter" for a frame, through the user's key bindings. */
    function press(combo: string): void;
    /** Types `text` for a frame. */
    function type(text: string): void;
    /** Holds the keys written as press() takes them down, or with `on` false lets them go, for the keys that act
     *  while held: the camera's moves, and driving the racer. */
    function hold(combo: string, on: boolean): void;
}

declare namespace clipboard {
    /** The system clipboard's text, "" when it holds none. */
    function get(): string;
    function set(text: string): void;
}

declare namespace ui {
    /** The middle of the widget at `path` (such as "tools/Land/Land") and its edges, or undefined when it is not shown;
     * `disabled` for one greyed out, `on` for a toggle button or a tick box, `text` for an edit box, a label, a button with words or a drop-down list's pick, `rows` for a
     * table (each row's cells as shown), `items` for a list (its rows) with the row `selected`, `tooltip` for one with help.
     * These stay optional: they follow the widget's kind, which no field gives. */
    function find(path: string):
        | {
              x: number;
              y: number;
              left: number;
              top: number;
              right: number;
              bottom: number;
              disabled?: true;
              on?: boolean;
              text?: string;
              rows?: string[][];
              items?: string[];
              selected?: number;
              tooltip?: string;
          }
        | undefined;
    /** Moves the pointer to the widget at `path`, presses and lets go. Throws when it is not shown. */
    function click(path: string): Promise<void>;
    /** Clicks the switch at `path` unless it is already `on`. */
    function toggle(path: string, on: boolean): Promise<void>;
    /** The names of the shown widgets in the one at `path` ("" for the top), in order; undefined when it is not shown. */
    function children(path: string): string[] | undefined;
    /** A widget and all it holds, as laid out; `rect` is [left, top, right, bottom] in the units layout files measure in. */
    interface Tree {
        name: string;
        path: string;
        kind: string;
        rect: [number, number, number, number];
        hidden?: true;
        children?: Tree[];
    }
    /** The widget at `path` ("" for the top) with all it holds; undefined when there is none. */
    function tree(path: string): Tree | undefined;
    /**
     * Reads the layout files again now; resolves with the parts whose widgets were built again, and what was wrong
     * when the files were set aside. `files` are written to the user's layout folder first, by name; one with no
     * text is taken away.
     */
    function reloadLayout(files?: Record<string, string>): Promise<{ parts: string[]; problem?: string }>;
    /**
     * What the layout inspector (--layout-inspector) shows in its developer windows: the part built in its frame
     * (the widgets "stage" holds), the widgets under the pointer and picked as told there ("Over: ..." with path,
     * kind and rectangle), what was wrong with the layout files while they are turned away, and every part with
     * whether it builds alone. Undefined without the inspector.
     */
    function layoutInspector():
        | { part: string; hovered: string; picked: string; problem?: string; parts: { name: string; built: boolean }[] }
        | undefined;
    /** The interface's string under `key` in the language shown, as its windows show it; undefined with no front end. */
    function text(key: string): string | undefined;
    /** Leaves the park's whole interface undrawn (bars, windows, the ride camera corner, messages, tooltips), or
     *  draws it again. The widgets still take clicks. */
    function hide(hidden: boolean): void;
    /** Whether the park's interface is hidden. */
    function hidden(): boolean;
}

declare namespace career {
    /**
     * Starts scenario `index` of the first career of `game` (0 the original, the default), made when there is none,
     * as its map's New does. park.ready() waits for the park.
     */
    function start(index: number, game?: number): void;
    /** Whether the career map is shown, with no park open. */
    function map(): boolean;
}

/** What a finished recording wrote. */
interface RecordResult {
    frames: Frames;
    /** Sound frames (one sample per channel) of game time, written or not. */
    samples: number;
    sampleRate: number;
    /** How long the file plays. */
    seconds: number;
    /** The file's name, in the report folder; the frames' folder without ffmpeg. */
    path: string;
    /** Why it stopped early or was not joined. */
    problem?: string;
}

declare namespace record {
    /**
     * Records a video with sound from the next frame. While it runs, each frame moves the game on by 1 / `fps` of
     * a game second. `path` is a plain file name in the report folder (recording.mp4); `playbackFps` (as `fps`,
     * 30) is how fast the file plays, fewer for slow motion; `audio` keeps the sound, slowed in slow motion (by
     * default only at normal speed); `size` sets the window's first; `developerWindows` keeps the developer
     * windows in the video, which leaves them out by default; `hideInterface` leaves the park's whole interface
     * out of the video (as ui.hide does) until the recording ends, drawn again after.
     */
    function start(settings?: {
        path?: string;
        fps?: number;
        playbackFps?: number;
        audio?: boolean;
        size?: { width: number; height: number };
        developerWindows?: boolean;
        hideInterface?: boolean;
    }): void;
    /** Ends the recording; resolves once its file is written. */
    function stop(): Promise<RecordResult>;
    /** Whether a recording runs or is about to start. */
    function active(): boolean;
    /** What the last recording wrote; null before one ends. */
    function result(): RecordResult | null;
}

declare namespace render {
    /** What is alive on the device as the last frame ended. */
    function live(): { buffers: number; pipelines: number; textures: number };
}

/** What a path item is, as park.pathItems() and people.list() name it. */
type PathItemKind =
    "bin" | "bench" | "sign" | "sight" | "photo spot" | "fountain" | "water cannon" | "speaker" | "passport post";

/** The weathers a park has. */
type Weather = "sunny" | "sunny-cloudy" | "cloudy" | "light rain" | "heavy rain" | "thunderstorm" | "snowstorm";

/** What ends a tutorial step: a widget opening, closing or pressed, anything placed, or a widget already shown as it starts. */
interface TutorialWait {
    kind: "unknown" | "opened" | "closed" | "pressed" | "placed" | "shown";
    /** The widget's path; null for one our interface lacks, and for anything placed. */
    key: string | null;
}

declare namespace tutorial {
    /** The step shown, or undefined outside a tutorial. `usable` and `flashing` are widget paths, null for those
     *  our interface lacks; `limited` whether the rest of the interface is shut, `parkView` whether the park takes
     *  presses then; `trackTiles` the tiles, inclusive, that glow for the first piece of track, null for none. */
    function step():
        | {
              index: number;
              count: number;
              continue: boolean;
              waits: TutorialWait[];
              usable: (string | null)[];
              flashing: string | null;
              limited: boolean;
              parkView: boolean;
              trackTiles: { col0: number; row0: number; col1: number; row1: number } | null;
          }
        | undefined;
    /** Takes the guide away, leaving the park open and nothing limited, for scripts that only want a tutorial's park. */
    function close(): void;
}

/** Turns the wheel over the list holding the row `key` (a path through `.../view/content/`) until the row shows. */
declare function scroll_to(key: string): Promise<void>;

/** Moves the pointer across the middle of the view and clicks wherever what is being placed (a ride, its door, a
 *  track piece) may go, until `done`. */
declare function place_in_view(done: () => boolean): Promise<void>;

/** Plays the tutorial shown step by step, as a player following it would, pressing Continue where a step offers
 *  it (logged when the step still waits on something), until step `last` (from 0) shows, it ends, or nothing the
 *  step leaves usable moves it on; resolves with the step reached. `at` gives steps their own action,
 *  for what the park itself must take; a screenshot is taken at each step in `shots`. */
declare function walk_tutorial(settings?: {
    last?: number;
    shots?: number[];
    at?: Record<number, () => Promise<void> | void>;
}): Promise<number>;

declare namespace park {
    /** Opens the park at `path` in the game's folder, such as "Campaigns/Base/BlankLandscape.dat", and waits until it shows.
     *  It is played as a sandbox, which offers everything, unless `sandbox` is false; as the coaster designer, a
     *  sandbox offering coasters only, when `designer` is true. */
    function open(path: string, settings?: { sandbox?: boolean; designer?: boolean }): Promise<void>;
    function loaded(): boolean;
    /** Runs the park on `seconds` of its own time, whatever its speed, without drawing them: a step of its
     *  simulation at a time, as frames would run them; nothing while paused. Resolves a frame later, drawn as it is then. */
    function advance(seconds: Seconds): Promise<void>;
    /** Runs the park on a second of its time a frame until `check` returns true; throws, naming `what`, after
     *  `seconds` park seconds (60). */
    function advanceUntil(check: () => boolean, seconds?: Seconds, what?: string): Promise<void>;
    /** Waits until a park is open. */
    function ready(): Promise<void>;
    /** Hundredths of the currency; undefined in a park without money. */
    function cash(): Money | undefined;
    /** Whether a cheat was ever used in the park, as its park window says; kept in its save. */
    function cheatsUsed(): boolean;
    /** The ticks the park has run and what it has come to by then (the simulation's state as a hash, the calendar
     *  and day's time as bits, money, rating, guests, weather): two runs that went the same way give equal ones. */
    function fingerprint(): {
        tick: number;
        simulation: string;
        time: string;
        day: string;
        cash: number | null;
        rating: number | null;
        guests: number;
        weather: number;
    };
    /** The loan, in hundredths of the currency. */
    function loan(): Money;
    /** Sets the cash, in hundredths of the currency, of a park with money. */
    function setCash(hundredths: Money): void;
    /** Sets what guests pay to come into the park, in hundredths of the currency. */
    function setEntranceFee(hundredths: Money): void;
    /** The building and research lines of the newest month's ledger, in hundredths: spending above zero, refunds below. */
    function ledger(): {
        landPurchase: Money;
        landscaping: Money;
        rideConstruction: Money;
        research: Money;
        marketing: Money;
    };
    /** The marketing campaigns running: each one's kind, the ride attraction vouchers are for (its index in
     *  rides.list()), when it started and ends (calendar time, as park.date()) and the weeks left of it. */
    function campaigns(): {
        kind: CampaignKind;
        ride: RideIndex | null;
        start: number;
        end: number;
        weeksLeft: number;
    }[];
    /** Starts a marketing campaign of `kind` for `weeks`, paying its first week; attraction vouchers name the ride
     *  (its index in rides.list()). False when refused: one of its kind runs, or the park cannot pay all its weeks. */
    function startCampaign(kind: CampaignKind, weeks: number, ride?: RideIndex): boolean;
    /** Guests let in at the gates since the park was opened. */
    function admitted(): number;
    /** Coupons from marketing campaigns: how many guests in the park hold one for free entry and for a free ride,
     *  and how many have been used of each since the park was opened. */
    function coupons(): { held: number; heldForRides: number; usedForEntry: number; usedForRides: number };
    /** Research: the monthly budget and what is counted towards the current item (hundredths), the current item and
     *  those invented since the original park, by symbol, with the calendar time each was invented (as park.date()),
     *  the item research is focused on, the cheapest few of each area that may come next, how many items are left
     *  (null until the build lists are read), and the priority of each research area from 0 to 1, in the research
     *  window's order (areas past the end weigh 1). */
    function research(): {
        budget: Money;
        spent: Money;
        current: string | null;
        invented: (string | null)[];
        inventedAt: number[];
        focus: string | null;
        next: (string | null)[];
        left: number | null;
        priorities: number[];
    };
    /** Focuses research on the item left to research named `symbol`, at once and at a higher cost, or with null ends
     *  the focus. False when no such item is left. */
    function focusResearch(symbol: string | null): boolean;
    /** Sets the monthly research budget, in hundredths of the currency; nought stops research. `priorities` weighs
     *  each research area in the research window's order, as research() gives them. */
    function setResearch(hundredths: Money, priorities?: number[]): void;
    /** The weekly graphs' samples, newest first (money in hundredths), each ledger period's sum newest first, and
     *  the month, counted from the calendar's start, that the newest period is for (null before anything is booked);
     *  `billboards` is each period's billboards line alone (income below nought). */
    function history(): {
        cashLessLoan: Money[];
        companyValue: Money[];
        parkValue: Money[];
        income: Money[];
        expenditure: Money[];
        weeklyProfit: Money[];
        rating: number[];
        guests: number[];
        intake: number[];
        ledger: Money[];
        billboards: Money[];
        ledgerMonth: number | null;
    };
    /** Guests in the park now. */
    function guests(): number;
    /** The path tiles under the park's entrances, where guests come in and go out. */
    function gates(): { col: Tiles; row: Tiles }[];
    /** The path tiles of the park's spawn points, where arriving guests appear and those going home walk off. */
    function spawns(): { col: Tiles; row: Tiles }[];
    /** Brings `parties` parties of guests in at once, each on a path tile of the park picked at random from
     *  `seed` (1 by default), as if they had walked there from the gate. Where each landed and how many it holds. */
    function dropParties(parties: number, seed?: number): { col: Tiles; row: Tiles; guests: number }[];
    /** The things guests use on the paths: benches, bins, signs and sights, by the placed object each stands as; a
     *  photo spot's or a loudspeaker's with what its window sets: its name as kept ("%ME% 1" for the kind's name and
     *  number), and a speaker's tune file ("" for none), volume (1 to 3) and switch. */
    function pathItems(): {
        object: PlacedObjectId;
        kind: PathItemKind;
        broken: boolean;
        setup?: { name: string; music: string; volume: number; playing: boolean };
    }[];
    /** The park's passport gift, which its passport posts' windows set: how many stamps a guest needs for it, the
     *  item given (by symbol, "" for none), and the items it may be (souvenirs). */
    function passport(): { stampsForGift: number; gift: string; gifts: string[] };
    /** Sets how many stamps a passport needs for the gift (1 to 12), and the gift, one of passport().gifts, unless
     *  left out; false, changing nothing, for a number or gift out of these. */
    function setPassport(stampsForGift: number, gift?: string): boolean;
    /** Opens the window of the placed object `object` (as pathItems() gives) on the next frame, as a click on it does. */
    function showObject(object: PlacedObjectId): void;
    /** The litter and sick lying on the paths, each by the middle of the path tile it lies on, in tiles. */
    function litter(): { col: Tiles; row: Tiles; sick: boolean }[];
    /**
     * The wild ducks and gulls, then the fish, rays and sharks in the lakes, each by where it is in tiles and its
     * height in metres; whether it is down on the water or ground, and whether a gull is going for a guest, and
     * then how far it is from their feet, in metres.
     */
    function wildBirds(): {
        kind: "duck" | "gull" | "mackerel" | "ray" | "shark";
        col: Tiles;
        row: Tiles;
        height: number;
        resting: boolean;
        attacking: boolean;
        toGuest: number | null;
    }[];
    /** Breaks every bench, bin and sign at once, as vandals would; how many it broke. */
    function breakPathItems(): number;
    /** The park's everyday sounds since it opened, by kind ("surprise", "bench", "breakdown", "splash", "till",
     *  and "shower", "spa" and "whirlpool" for each time one starts to be heard), heard near or not; empty without
     *  --audio. */
    function sounds(): Record<string, number>;
    /** Sets the energy of every guest to `share` (0 to 1), as a long day would; how many guests. */
    function tireGuests(share: number): number;
    /** Sets the cash of every guest to `hundredths`, as a day of spending would; how many guests. */
    function setGuestCash(hundredths: Money): number;
    /** Sets the hunger and thirst of every guest (0 full to 1 starving), as hours without a stall would; how many
     *  guests. */
    function hungerGuests(hunger: number, thirst: number): number;
    /** Drops `pieces` pieces of litter (1 to 50) on the path nearest tile `col`, `row`; whether there was a path. */
    function dropLitter(col: Tiles, row: Tiles, pieces: number): boolean;
    /** Empties every flower bed of its water; how many there are. */
    function dryFlowerBeds(): number;
    /** Sets a handyman walking from the path on tile `col`, `row`, who is not drawn; whether there was a path. */
    function addHandyman(col: Tiles, row: Tiles): boolean;
    /** Posts a message with the text `key`, about ride `ride` of rides.list() if given, naming tab number `tab`
     *  for its camera to open (as saved messages number them). */
    function postMessage(key: string, ride?: RideIndex, tab?: number): void;
    /** The park's messages, oldest first: each one's text key, the name it was posted about, and for an award or a
     *  fine, its number as the park file keeps them. Text keys come from the game's string tables, an open set, so
     *  `award` cannot be told apart by `key` here and stays optional. */
    function messages(): { key: string; name: string; award?: number }[];
    /** The weather now; "unknown" for a value the park file keeps outside the known ones. */
    function weather(): Weather | "unknown";
    /** Sets the weather now. */
    function setWeather(name: Weather): void;
    /** Sets the park's temperature, in degrees, which the weather then drifts on from. */
    function setTemperature(degrees: number): void;
    /** How the weather shows now (rain and gloom 0 to 1, a lightning flash), the forecast, the climate's number and the temperature. */
    function weatherLook(): {
        rain: number;
        gloom: number;
        flash: number;
        /** "" when the park has none. */
        forecast: Weather | "unknown" | "";
        climate: number;
        temperature: number;
    };
    /** Sets the time of day, as a fraction of a day from midnight (0.5 is noon), shown at once. */
    function setTime(fraction: number): void;
    /** Which part of the day the park keeps: its opening hours, or a window round the middle of the day or of
     *  the night, as the bar's day button sets it. The look gets there as the day transition option says. */
    function setDayMode(mode: "hours" | "day" | "night"): void;
    /** Where the park is in its day and what the sky shows (fractions of a day from midnight), and its mode. */
    function dayClock(): { time: number; shown: number; mode: "hours" | "day" | "night" };
    /** The sounds animated scenery started since the park opened, by name: how many times each (with --audio). */
    function scenerySounds(): Record<string, number>;
    /** The calendar, in units of 90 a week and 360 a month. */
    function date(): number;
    /** Levels of the scenario won since the park opened, each heard as a fanfare. */
    function levelsWon(): number;
    /** Gives the park prize `id` as winning a level would, its box told like one won. */
    function givePrize(id: number): void;
    /** Moves the calendar to `units`; the clock of the day runs on as it was. */
    function setDate(units: number): void;
    /** The scenario's goals as the park file lists them, with how each read at the last daily check: the level
     *  (0 apprentice to 2 tycoon), its objective (0 for the level's own), the file's class, whether the
     *  simulation can judge it, the figure asked for (a coaster goal's per ride, its `rides` how many must reach
     *  it and `figure` which statistic) and whether it is a most, the months it must hold, the park's figure now
     *  (null for goals without one, or before the first check), whether it is met now and for good, the
     *  challenge it belongs to, and the species it names (empty for none). */
    function goals(): {
        level: number;
        objective: number;
        kind: string;
        judged: boolean;
        target: number | null;
        atMost: boolean;
        rides: number;
        figure: number | null;
        months: number;
        now: number | null;
        met: boolean;
        completed: boolean;
        challenge: number | null;
        species: string;
    }[];
    /** The scenario's VIP goals: their level, which celebrity, when they next visit, the months they stay,
     *  whether a visit went well, whether the player was told a month ahead, what the VIP wants and puts up with
     *  (the file's bits) and whether a visit is under way. */
    function vipGoals(): {
        level: number;
        who: number;
        next: number;
        months: number;
        met: boolean;
        toldMonth: boolean;
        wishes: number;
        started: boolean;
    }[];
    /** The VIPs who came in: name, where they are in tiles, patience 0 to 1, whether heading home or gone, their
     *  bodyguards still in the park, how many stops they came to see and which is next, the attraction they walk
     *  to now (empty when none), and their place in people.list() once they are shown. */
    function vips(): {
        name: string;
        col: Tiles;
        row: Tiles;
        patience: number;
        leaving: boolean;
        gone: boolean;
        guards: number;
        stops: number;
        nextStop: number;
        heading: string;
        shown: PersonIndex | null;
    }[];
    /** The park's firework displays: name, what most of its shots are (a fountain show is mostly water jets), how
     *  long it runs, music file, the months they run in (a bit a month, the first lowest), start time in minutes
     *  after midnight, launchers, shots, laser shots and those that draw pictures, and whether one plays now (several may play at
     *  once) or has played today, how far it is, how many of its laser shots
     *  shine now, how many spots drawing lasers have left lit, the middle of its launchers and of those spots, and its
     *  launchers' aimed tubes. */
    function displays(): {
        name: string;
        kind: "fireworks" | "lasers" | "water";
        length: Seconds;
        music: string;
        months: number;
        start: number;
        launchers: number;
        shots: number;
        lasers: number;
        drawings: number;
        /** Launchers the park keeps aimed off the way their tubes stand. */
        aimed: number;
        /** Launchers the display aims over the show by keys, and those of them whose keys differ, so they move. */
        keyed: number;
        moving: number;
        playing: boolean;
        /** Started today, so it does not start again before tomorrow. */
        played: boolean;
        seconds: number;
        shining: number;
        spots: number;
        centre?: MapPoint;
        picture?: MapPoint;
        /** While it plays, each standing launcher's first tube: where it is (height in meters) and the way it points
         *  now as aimed, a unit vector in the world's x, y (up) and z. */
        tubes?: { col: Tiles; row: Tiles; up: number; way: [number, number, number] }[];
    }[];
    /** The show rides' shows: the ride's place in rides.list() and name, the string keys of its tricks in the order
     *  the show puts them on and how long they take, whether a show runs now (it starts as the ride sets off), how
     *  far into it, and the trick going on (null between shows and after the last trick). */
    function shows(): {
        ride: RideIndex;
        name: string;
        tricks: string[];
        seconds: Seconds;
        running: boolean;
        into: Seconds;
        trick: string | null;
    }[];
    /** Starts display `index` at once, beside any others playing (or again from its start if it plays); false when
     *  there is no such display. */
    function startDisplay(index: number): boolean;
    /** Stops every display playing. */
    function stopDisplay(): void;
}

/** A place on the map: tiles (col 3.5 is the middle of column 3) and world units above the ground. */
interface MapPoint {
    col: Tiles;
    row: Tiles;
    up?: WorldUnits;
}

declare namespace debug {
    /** Brings the developer windows' Debug tab to the front, once they are shown (keys.press("F12")). */
    function open(): void;
    /** Uses the Debug tab's tool `tool` with `amount`: money to add in hundredths, how many guests, pieces of
     *  litter or knocks to enclosure fences, game seconds till the females made pregnant give birth (0 for an hour)
     *  or how much older the animals get (0 for a year), how many times slower the guests live (1 for their own
     *  pace), which firework display to start, or 1 on and 0 off for the other switches. Returns how many things it
     *  changed, or 1 for a switch turned or a display started or stopped. */
    function use(
        tool:
            | "add_money"
            | "buy_all_land"
            | "finish_research"
            | "add_guests"
            | "remove_guests"
            | "refresh_guests"
            | "break_rides"
            | "reset_rides"
            | "remove_animals"
            | "refresh_animals"
            | "add_ducks"
            | "add_gulls"
            | "add_fish"
            | "remove_wild_birds"
            | "knock_fences"
            | "breed_animals"
            | "age_animals"
            | "drop_litter"
            | "clear_litter"
            | "rebuild_waterfalls"
            | "reset_jets"
            | "unlock_designs"
            | "unlock_scenarios"
            | "reset_item_names"
            | "slow_guests"
            | "parties_huddle_often"
            | "cycle_motions"
            | "cycle_person_motions"
            | "start_display"
            | "stop_display"
            | "let_balloons_go",
        amount?: number,
    ): number;
}

declare namespace options {
    /** Sets the game option saved as `name` (such as "camera_mode") to `value`, kept in its range. */
    function set(name: string, value: number): void;
}

/** A place in the park for the camera: a map point, or [x, y, z] in world units (as camera.view() gives them). */
type CameraPoint = MapPoint | [WorldUnits, WorldUnits, WorldUnits];
/** How the time from a key to the next is spent: along the curve at the pace its automatic handles give ("bezier",
 *  the default), straight at an even speed ("linear"), held then cut ("constant"), or along the curve starting
 *  slowly, ending slowly, or both. */
type CameraEasing = "bezier" | "linear" | "constant" | "easeIn" | "easeOut" | "easeInOut";
/** One view of a camera flight. */
interface CameraKey {
    /** Seconds from the flight's start; keys come in time order. */
    time: number;
    /** The eye. */
    from: CameraPoint;
    /** The point looked at. */
    at: CameraPoint;
    /** Radians, the view's height (kept as camera.fov() keeps it); left out, the key before's, the first's the camera's. */
    fov?: number;
    /** Radians round the way it looks, more tipping the view's top to the right; left out as `fov`. */
    roll?: number;
    /** For the time to the next key; left out, the flight's. */
    easing?: CameraEasing;
    /** Bezier handles of the eye's and the looked-at point's curves, coming in and going out; automatic when left out. */
    fromIn?: CameraPoint;
    fromOut?: CameraPoint;
    atIn?: CameraPoint;
    atOut?: CameraPoint;
}

declare namespace camera {
    /** The overhead camera: radians it faces (0 along +Z) and looks down, how far back it is, and the point it
     *  looks at and its eye, in world units. */
    function view(): {
        yaw: number;
        pitch: number;
        distance: WorldUnits;
        /** Radians, the view's height. */
        fov: number;
        /** Radians round the way it looks. */
        roll: number;
        target: [WorldUnits, WorldUnits, WorldUnits];
        eye: [WorldUnits, WorldUnits, WorldUnits];
    };
    /** Looks at `at` from `from`; without `from`, keeps the way it faces and how far back it is. Keeps the field of
     *  view and the roll. */
    function look(at: MapPoint, from?: MapPoint): void;
    /** The overhead view's field of view in radians, its height (0.9 at first); given `radians`, sets it first, kept
     *  from 0.17 to 2.1 (about 10 to 120 degrees). Riding along has its own. */
    function fov(radians?: number): number;
    /**
     * Flies the overhead camera through `keys`, as an animation tool keys a camera, and resolves when the last key
     * is reached. The camera passes through every key; between them the eye and the point looked at follow Bezier
     * curves whose handles, unless given, are automatic (along the way from the key before to the one after, so the
     * flight goes on through a key without a jolt), and a handle given on one side only is mirrored to the other.
     * Time is that of the frames drawn: fixed by record.start's `fps` while recording, going on while the park is
     * paused. The flight takes the view over from the player, and from camera.look; riding along, it goes on
     * unseen.
     */
    function fly(keys: CameraKey[], options?: { easing?: CameraEasing }): Promise<void>;
    /** Whether a flight plays. */
    function flying(): boolean;
    /** Ends the flight where it is; fly() then resolves. */
    function stop(): void;
    /** Where the flight `keys` would be `seconds` in, in world units, without flying it. */
    function sample(
        keys: CameraKey[],
        seconds: number,
        options?: { easing?: CameraEasing },
    ): {
        from: [WorldUnits, WorldUnits, WorldUnits];
        at: [WorldUnits, WorldUnits, WorldUnits];
        fov: number;
        roll: number;
    };
    /** The water on the camera's lens: its drops and its sheets of water. */
    function lens(): { drops: number; sheets: number };
    /** Riding along: in a car of a ride with a track (its place in rides.list() and the car's), on a flat ride (the
     *  seat or its fixed camera), going with a person (their place in people.list(); ride is -1), or AnimalCam with
     *  an animal (its id in animals.list(); ride and car are -1), the DartCam circling an escaped one, or with the
     *  racer a name cheat drops in (ride and car are -1). Once it is seen from (a frame or so after it
     *  starts, which no field tells), the rider's eyes in world units and the way they look. Undefined while the
     *  view is overhead. */
    function riding():
        | ({
              turn: [number, number];
              eye?: [WorldUnits, WorldUnits, WorldUnits];
              ahead?: [WorldUnits, WorldUnits, WorldUnits];
          } & (
              | { kind: "nose" | "front" | "rear"; ride: RideIndex; car: number }
              | { kind: "seat" | "fixed"; ride: RideIndex; car: number }
              | { kind: "guest" | "behind"; ride: -1; car: PersonIndex }
              | { kind: "follow" | "static" | "head" | "dartcam"; ride: -1; car: -1; animal: number }
              | {
                    kind: "chase" | "high" | "far" | "driver";
                    ride: -1;
                    car: -1;
                    /** Its hull's middle in world units, how near straight up its up points (1 upright, -1 on its
                     *  roof), and its speed in world units a second. */
                    racer: { at: [WorldUnits, WorldUnits, WorldUnits]; upright: number; speed: number };
                }
          ))
        | undefined;
}

interface Tile {
    /** Heights of the corners: (col, row), (col + 1, row), (col, row + 1), (col + 1, row + 1). */
    corners: [number, number, number, number];
    /** Index of the land surface it is painted with. */
    surface: number;
    /** Index of the cliff face its cliffs are painted with. */
    cliff: number;
    /** Whether the park owns it outright. */
    owned: boolean;
    /** Who has it: the park, nobody, on sale (land or building rights only), or held back and not for sale. */
    ownership: "owned" | "owned (rights)" | "unowned" | "for sale" | "for sale (rights)" | "locked";
    /** The animal enclosure it is in, by number; -1 when in none. */
    enclosure: number;
    /** How worn the enclosure fence on it is; sound for a tile with none. */
    fence: "sound" | "damaged" | "broken";
    /** In an enclosure: whether its animals may walk on it. */
    walkable?: boolean;
    /** The surface height of the water on it, when it holds any. */
    water?: number;
}

/** A path tile: raised ones have a height, queue tiles on a ride's line its id. */
type PathPiece = {
    col: Tiles;
    row: Tiles;
    /** The path style it is laid in, by the name the install gives it (an open set). */
    style: string;
} & (
    | {
          /** Off the ground, on supports. */
          raised: true;
          /** In the game's height steps. */
          height: number;
      }
    | { raised: false }
) &
    (
        | {
              queue: true;
              /** The line's id, while the queue is on a ride's line. */
              line?: number;
              /** The fence item along its sides: its ride's fence once on a ride's line. */
              railing: string;
          }
        | { queue: false }
    );

interface Lake {
    level: number;
    /** Half-tiles it covers. */
    triangles: number;
}

declare namespace map {
    function size(): { width: number; height: number };
    /** Undefined off the map. */
    function tile(col: Tiles, row: Tiles): Tile | undefined;
    /** The middle of a tile on the view (at `height` when given, else on a pool square at its surface), or with
     *  fractions that point of it; undefined when it is not in sight. */
    function screen(col: Tiles, row: Tiles, height?: WorldUnits): { x: number; y: number } | undefined;
    function paths(): PathPiece[];
    /** The tiles the rides and stalls pave: their doors, floors and the ground under stalls, and the path style
     *  each is paved in (empty where a path covers it). */
    function pavings(): { col: Tiles; row: Tiles; height: number; style: string }[];
    /** The tiles with support columns standing on them, and how many pieces each has. */
    function supports(): { col: Tiles; row: Tiles; pieces: number }[];
    /** The placed objects that are shown: scenery, rides' parts, supports, fences and the rest, with the whole-unit
     * height stored for each (null when unset), and the quarter turns of its model; `object` opens its window
     * through park.showObject. */
    function objects(): {
        object: PlacedObjectId;
        symbol: string;
        overlay: string;
        col: Tiles;
        row: Tiles;
        height: number | null;
        turn: number;
    }[];
    /** The enclosures' gates that swing, and where each is in its swing. */
    function gates(): { col: Tiles; row: Tiles; step: "shut" | "opening" | "open" | "shutting" }[];
    /** The pieces the pools' squares place now, their extras and changing rooms, shaped as `objects` gives them: what
     * the pool tool's work should leave shown. */
    function poolPieces(): { symbol: string; overlay: string; col: Tiles; row: Tiles; height: number | null }[];
    /** The pools' squares as laid: kind, surface height, the side a slope's, steps' or staircase's foot or a high
     * board faces, and a staircase's or board's height over the surface; and the ramps among their extras, each by
     * its square, the side it climbs to and how many units; and the tiles of their changing rooms, each with the placed object standing as it
     * (for park.showObject; null when none is placed). Sides count as the pool tool's: 0 next row, 1 next
     * column, 2 row before, 3 column before. */
    function pools(): {
        squares: {
            col: Tiles;
            row: Tiles;
            kind: "water" | "tile" | "spa" | "high dive" | "stairs" | "path" | "slope" | "steps";
            surface: number;
            side: number;
            board: number;
        }[];
        ramps: { col: Tiles; row: Tiles; side: number; step: number }[];
        rooms: { col: Tiles; row: Tiles; object: PlacedObjectId | null }[];
    };
    /** The particle effects shown now, those items keep running and those fired once: the effect's name, lower
     * case, where it is as a map point, and its particles alive. */
    function effects(): { effect: string; col: Tiles; row: Tiles; up: WorldUnits; live: number }[];
    /** The rings spreading on the pools' water where people fell in: their middle as a map point, their water's
     * world height, seconds since they started (below 0 before) and their leading crest's height now. */
    function rings(): { col: Tiles; row: Tiles; up: WorldUnits; age: Seconds; crest: number }[];
    function water(): Lake[];
    /** The waterfalls: the middle of the edge each pours over and where its water lands, in tiles, the levels of
     *  the lakes it joins and how wide it is in world units. */
    function waterfalls(): {
        col: Tiles;
        row: Tiles;
        landCol: Tiles;
        landRow: Tiles;
        top: number;
        bottom: number;
        width: number;
    }[];
}

interface FlatRideItem {
    overlay: string;
    symbol: string;
    /** String key of its name. */
    name: string;
    /** Tiles along its own X and Z. */
    width: number;
    length: number;
    /** Hundredths of the currency. */
    price: Money;
    /** Whether it has an entrance and an exit to place. */
    doors: boolean;
    /** Whether it stands only on water. */
    water: boolean;
    /** The fence it takes when placed, its theme's; empty when none is named. */
    fence: string;
}

interface FacilityItem {
    overlay: string;
    symbol: string;
    /** String key of its name. */
    name: string;
    width: number;
    length: number;
    /** Hundredths of the currency. */
    price: Money;
    /** What it does for guests; "other" for those the park does not run (information). */
    kind: "toilet" | "cash machine" | "first aid" | "other";
}

interface StallItem {
    overlay: string;
    symbol: string;
    /** String key of its name. */
    name: string;
    width: number;
    length: number;
    /** Hundredths of the currency. */
    price: Money;
    /** What a new one sells: each carried item's name and the price it starts at, in hundredths. */
    goods: { item: string; price: Money }[];
}

declare namespace build {
    /** Whether the park lets an item of this symbol be built; undefined while the lists are still being read. */
    function offers(symbol: string): boolean | undefined;
    /** The install's rides placed whole; undefined while the lists are still being read. */
    function flatRides(): FlatRideItem[] | undefined;
    /** The install's stalls; undefined while the lists are still being read. Picked as rides are. */
    function stalls(): StallItem[] | undefined;
    /** The install's facilities (toilets, cash machines, first aid, information); undefined while the lists are
     * still being read. Picked as rides are. */
    function facilities(): FacilityItem[] | undefined;
    /** Starts placing a ride; false when there is no such ride. A ride built piece by piece opens its
     * construction panel on the next frame, for a custom track; with "designs" it also opens the window of its
     * kind's saved designs ("design_browser"), as picking it in its build list does when it has some. An
     * enclosure fence, or the enclosure list's delete tool ("", "EnclosureDelete"), takes out the enclosure tool,
     * and so does an animal, of the age and sex given (the first of its species otherwise). */
    function pick(
        overlay: string,
        symbol: string,
        offer?: "designs" | "adult male" | "adult female" | "young male" | "young female",
    ): boolean;
    /** The construction panel's ride (its place in rides.list()), how many pieces fit where the track goes on,
     * the one picked, whether it can be built there (and its arrows show), what laying it (or the design) where
     * its ghost shows costs as the panel shows it, in hundredths, whether it may not stand there (for a design,
     * any of its pieces or doors) and whether for land the park does not own, for a design in hand the string key of why
     * it may not stand ("" when it may) and the tiles where its ghost meets a pool beside them (each with the height and the side, as
     * the pools' sides count, the pool square must be across), the quarter turns of the first piece, the doors a design's ghost shows, and the files of the saved designs of its kind (the
     * player's own, then the install's), the piece clicked mid-track to build over (its place in the ride's
     * track), null while building at the open end, and on a ride of two tracks side by side the split button's
     * state: 1 joined from the left track, 2 the left alone, 3 joined from the right, 4 the right alone; 0 on
     * other rides. Undefined while the panel is shut. */
    function construction():
        | {
              ride: RideIndex;
              offered: number;
              piece: string | null;
              ghost: boolean;
              arrows: boolean;
              /** The height markers are on. */
              heights: boolean;
              ghostAt: { col: Tiles; row: Tiles; height: number } | null;
              cost: Money;
              clashes: boolean;
              unowned: boolean;
              /** The ghost stands higher over the ground than the ride's kind lets its track stand. */
              tooHigh: boolean;
              refusal:
                  | ""
                  | "PlaceObject_NotOwned"
                  | "PlaceObject_TooHigh"
                  | "PlaceObject_Intersects"
                  | "PlaceObject_IntersectsGround"
                  | "PlaceObject_MustEndOnPoolEdge";
              turn: number;
              poolSides: { col: Tiles; row: Tiles; height: number; side: number }[];
              ghostDoors: number;
              ghostPlatform: string;
              completing: boolean;
              proposed: number;
              complaint:
                  "" | "RideAutoCompleteNotEnoughCash" | "RideAutoCompleteNoSolution" | "RideAutoCompleteOutOfTime";
              testing: boolean;
              testAt: number | null;
              testWrecks: number;
              designs: string[];
              /** How many of the designs its window last listed as locked, waiting for a career scenario. */
              locked: number;
              /** The file of the design whose details the designs window shows, or null. */
              shown: string | null;
              selected: number | null;
              split: 0 | 1 | 2 | 3 | 4;
          }
        | undefined;
    /** What building gave to be heard: how many thumps of something put down were asked for since the park opened
     * (several close together are heard as one), and while a shaping stroke goes the loudness of its rumble, 0..1. */
    function sounds(): { thumps: number; rumble: number | null };
    /** With the pool tool out: the piece its ghost shows (an extra, a changing room or the paths page's next piece)
     * and where, whether the arrow over the next pool path piece shows, and whether the squares the drag or the
     * pointer would lay or take up are drawn see-through; undefined while the tool is away. */
    function pooling():
        | ({ arrow: boolean; work: boolean } & (
              { ghost: string; ghostAt: { col: Tiles; row: Tiles; height: number } } | { ghost: null }
          ))
        | undefined;
    /** The install's saved designs, and the earlier games' (".td4", ".td6") in any folder read, by file, with the symbol and overlay that build.pick() takes for their kind
     * (overlay null when the install has no ride of that kind) and the lap time (seconds) and length (metres) the
     * file was saved with (null when never measured); undefined while the lists are still being read. */
    function designs():
        | { file: string; symbol: string; overlay: string | null; saved: { time: number; length: number } | null }[]
        | undefined;
    /** Puts the placing tool, the enclosure tool or the pool tool away, as Escape does. */
    function stop(): void;
    /** While an enclosure drag is held: what letting go would cost in hundredths (below 0 when it pays back),
     * and how many tiles it would take in or out; undefined otherwise. */
    function enclosing(): { cost: Money; tiles: number } | undefined;
    /** What is being placed, what keeps it from where the pointer is, whether a stall's facing arrow shows, and
     * how the ground under a ride or stall is levelled and what that costs, in hundredths; undefined while nothing
     * is. */
    function placing():
        | {
              step: "ride" | "entrance" | "exit" | "scenery";
              problem:
                  | "none"
                  | "not owned"
                  | "path"
                  | "blocked"
                  | "off water"
                  | "under water"
                  | "off path"
                  | "off enclosure"
                  | "into ground";
              affordable: boolean;
              flatten: "off" | "sharp" | "smooth";
              levelling: Money;
              /** What the item costs, which floats over a scenery item's ghost. */
              price: Money;
              /** Of scenery dragged, how many items of the run it spans fit and show; 0 while not dragging. */
              run: number;
              /** The scatter brush of the placing panel: 0 off, 1 close together, 2 far apart. */
              scatter: 0 | 1 | 2;
              /** The height scenery goes at while Ctrl is held; null until an item is placed or Ctrl goes down over one. */
              held: number | null;
              /** The scenery the placing panel shows, as "overlay/symbol": the one placed, or the one the pointer is on in its list. */
              shown: string;
              ghost: boolean;
              arrow: boolean;
              site?: { col: Tiles; row: Tiles; turns: number; height: number };
          }
        | undefined;
}

/** A place a ride's part stands: its lowest tile, and the quarter turn it faces. */
interface Spot {
    col: Tiles;
    row: Tiles;
    direction: number;
}

/** What rides.list() gives for a ride the simulation runs (`joined`). Which of these it gives depends on what the
 *  simulation runs for the ride, which no field names, so they stay optional: each group is given together, and
 *  a facility has only `customers` and `servedFrom`. A ride not joined has none of them. */
interface RideRun {
    customers?: number;
    /** A facility: the path tile it serves from. */
    servedFrom?: { col: Tiles; row: Tiles };
    /** How many of the simulation's attractions are this ride (1 unless taken on twice). */
    simulated?: number;
    /** On a track: the trains it runs, and how many are under way now. */
    running?: number;
    moving?: number;
    /** On a track: graph samples its first train has taken so far on the lap it is on. */
    lapSamples?: number;
    /** On a track: its first train's last whole lap (seconds), the time it stood waiting on the way left out. */
    lapTime?: number;
    /** On a track with more than one station: the runs of that lap from one station to the next, in order from
     *  its first station, each with its time (seconds), length (metres) and whether the station it ends at has an
     *  exit and an entrance. */
    lapLegs?: { time: number; length: number; exit: boolean; entrance: boolean }[];
    /** On a track: each train's front along the track (metres), its speed along it (m/s), a slide car's
     *  swing up its trough's wall (radians, to its right; null for other trains), each car's swinging part's
     *  angle from rest (radians, front car first; empty where none swings), each car's spinning part's angle
     *  from facing ahead (radians, front car first; empty where none spins) and how fast it spins (rad/s,
     *  the same cars), its length, and the
     *  station it stands at (0 the first, k the k-th stop after it), null while under way; the station it
     *  is held up in behind the train ahead, short of its end, numbered alike, or null; and the riders
     *  still in its seats; its cars' doors and restraints, shut while it runs, opening as it stops at a
     *  station (its riders get off once they are open), open while it loads, closing before it goes. On a
     *  lift's car, how far it has come up the lift and how far its front is along the car's track (metres);
     *  else null. How far each car is turned round from facing the way the track runs (radians, front car
     *  first): pi once turned round by a reverser piece or turntable, part of that while it turns. */
    trainsAt?: {
        front: number;
        speed: number;
        lean: number | null;
        swings: number[];
        spins: number[];
        spinRates: number[];
        length: number;
        station: number | null;
        held: number | null;
        riders: number;
        doors: "shut" | "opening" | "open" | "closing";
        lift: {
            phase: "Boarding" | "Engaging" | "Rising" | "AtTop" | "Releasing" | "Leaving";
            aboard: number;
        } | null;
        turned: number[];
    }[];
    /** In race mode: where its race has got to (its karts in the station to set off, under way, or won and
     *  coming in), the kart that won it (by train, null till one has), the laps it runs, and each kart's place
     *  across the track (0 the middle of its left lane, 1 of its right). */
    race?: { stage: "grid" | "running" | "over"; winner: number | null; laps: number; lanes: number[] };
    /** On a track or a lazy river: the length of its course, metres. */
    trackLength?: number;
    /** A lazy river: its stations, how many of them a pool complex joins, and the middle of the paving,
     *  pool path or stairs square beside each joined one, where swimmers get on and off. */
    riverStations?: number;
    riverJoined?: number;
    riverSquares?: { col: Tiles; row: Tiles; up: WorldUnits }[];
    /** A slide that swimmers climb on foot, as an inflatable ship: its ways up and down, and the foot of
     *  its steps, where swimmers get on. */
    climbWays?: number;
    climbFoot?: { col: Tiles; row: Tiles; up: WorldUnits };
    /** Hundredths of the currency. */
    price?: Money;
    open?: boolean;
    /** Broken down, waiting for a mechanic. */
    broken?: boolean;
    /** Whether its entrance was found on the paths. */
    onPaths?: boolean;
    /** Where the guests walking to it are now. */
    heading?: { col: Tiles; row: Tiles }[];
    capacity?: number;
    cycleSeconds?: Seconds;
    queue?: number;
    queueLine?: number;
    /** Rides with several stations: the stations after the first its trains stop at for riders. */
    stops?: number;
    /** The path tile its first station lets riders out onto; absent while no path joins its exit. */
    exitAt?: { col: Tiles; row: Tiles };
    riders?: number;
    /** Excitement, intensity and nausea, 0..1. */
    ratings?: [number, number, number];
    /** Rides whose trains have crashed: how often, and where the wrecks of the crashed trains are now. */
    crashes?: number;
    wrecks?: (MapPoint & { state: "flying" | "burning" | "gone" })[];
}

/** A ride, as rides.list() gives it: its kind says whether it has a track, and `joined` whether the simulation
 *  runs it. */
type RideInfo = {
    index: RideIndex;
    name: string;
    /** The fence round it, without its tag; empty when it has none. */
    fence: string;
    /** The fence's three colours, each one of the 32. */
    fenceColours: [number, number, number];
    /** The tune it plays, a file of the game's music folder; empty for none. */
    music: string;
    /** The scenery items its first station's entrance and exit are placed as; empty where it has none. */
    entranceItem: string;
    exitItem: string;
    /** With its tag, as "Twist:anr". */
    symbol: string;
    overlay: string;
    /** A flat ride, as `kind` "flat" says too. */
    flat: boolean;
    site: Spot | null;
    /** Its first station's doors; `stations` has every station's. */
    entrance: Spot | null;
    exit: Spot | null;
    stations: { entrance: Spot | null; exit: Spot | null }[];
    /** Whether it was pulled down; it keeps its place in the list. */
    demolished: boolean;
    /** Samples in its graphs: its last lap's, a tenth of a second each. */
    graphSamples: number;
} & (
    | {
          /** A ride built piece by piece, with trains on its track. */
          kind: "tracked";
          /** How many pieces it has. */
          pieces: number;
          /** Whether its kind offers a test; one never tested opens straight away. A kind with no trains offers one
           *  but refuses it (greyed), as the aquarium. */
          tested: boolean;
          /** Whether it is rated from a measured lap; else it is rated once tested or open, and has no graphs. */
          measured: boolean;
          /** How many trains it has, and cars in each. */
          trains: number;
          carsPerTrain: number;
          /** Passenger cars in each train, without the links between them, when the park file says. */
          passengerCars?: number;
          /** The kind of train it runs, by name; empty with none. */
          train: string;
          /** Each piece's name, in track order. */
          track: string[];
          /** Each piece's three colours (palette places), in track order. */
          trackColours: number[][];
          /** The platform pieces of its stations, in track order. */
          platforms: string[];
          /** The three colours of each of `platforms`. */
          platformColours: number[][];
          /** The squares its stations' platforms stand on, the height of their decks and the quarter turn of their
           *  pieces, in track order. */
          platformSquares: { col: Tiles; row: Tiles; height: number; turn: number }[];
          /** Each piece's arm angles in degrees, base first, or null where it holds none. */
          arms: (number[] | null)[];
          /** Where each of its cars stands now, and the way it faces (radians round the vertical, 0 along +row).
           *  A rowing boat out on the water: the oars it rows with, both or those turning it to its left or right.
           *  A lift's car is marked `lift`. `pitch` is how steeply it climbs (radians, up positive); `partTilt`, of a car
           *  with a part that swings, spins or is held level on it, how far that part leans from upright as drawn.
           *  `couplesUp`, of a car of a train, is how high over the ground its links couple on, and of a link how
           *  high its ends are. */
          cars: (MapPoint & {
              facing: number;
              stroke?: "both" | "left" | "right";
              lift?: true;
              pitch: number;
              partTilt?: number;
              couplesUp?: WorldUnits;
          })[];
      }
    | {
          /** A ride placed whole, or a facility (toilets, cash machines, first aid, information). */
          kind: "flat" | "facility";
      }
    | {
          /** A viewing gallery on an animal enclosure's edge. */
          kind: "gallery";
          /** As its enclosure rates with those looking in, out of ten; null before it is rated. */
          excitement: number | null;
          /** Its panels' tiles, from one end to the other. */
          panels: Spot[];
      }
) &
    (({ joined: false } & { [K in keyof RideRun]?: undefined }) | ({ joined: true } & RideRun));

/** Why a ride stays as it was, as rides.setState() gives it: a string key. */
type RideRefusal =
    | "TrackedRideIsDisjoint"
    | "RideHasNoStation"
    | "CannotOpenOrTestInsufficientPieces"
    | "CannotOpenOrTestNotCircuit"
    | "CannotTestTrackedRide"
    | "CannotOpenTrackedRideWhileEditing"
    | "CannotOpenOrTestNoReverseCableLiftHill"
    | `CantOpen${"Ride" | "PoolRide"}${"Missing" | "No"}${"Entrance" | "Exit"}`
    | "CannotOpenExitBeforeEntrance";

declare namespace rides {
    function list(): RideInfo[];
    /** Puts ride `i` of list() in `state`, as its window's open-or-close tab does. Null once changed, else the
     *  string key of why the ride stays as it was (a track without a station, a missing exit...). */
    function setState(i: RideIndex, state: "closed" | "testing" | "open"): RideRefusal | null;
    /** Has every train of ride `i` (its place in list()) run at `speed` m/s all the way round, as a ride set to a
     *  fixed speed does; 0 or less lets them run free again. Throws for a ride the park runs no trains on. */
    function setFixedSpeed(i: RideIndex, speed: number): void;
    /** Opens ride `i`'s window, as clicking the ride does, on the next frame. */
    function show(i: RideIndex): void;
    /** The ride the info panel shows and its tab, by the tab's help key; undefined when it shows no ride. */
    function shown(): { ride: RideIndex; tab?: string } | undefined;
    /** The ride tunes heard, each once however many rides play it, and how loud as last set, 0..1. Empty without
     *  --audio. */
    function music(): { file: string; volume: number }[];
}

type StallInfo = {
    index: StallIndex;
    name: string;
    /** With its tag, as "BurgerStall:sta". */
    symbol: string;
    overlay: string;
    site: Spot | null;
    open: boolean;
    /** What it sells, in its menu's order: each item's symbol with its tag, as "Burger:cid", its price in
     *  hundredths, its name as kept ("%ME%" for the item's own) and which of its extras go on, a bit each. */
    items: { item: string; price: Money; name: string; extras: number }[];
    /** How much of each extra it puts on: 0 none up to 4 loads, 5 as the guest picks. */
    extras: { extra: string; level: number }[];
    /** Whether changes to its menu go to every stall of its kind. */
    sync: boolean;
    /** Of a custom stall, the kind it sells as, with its tag; empty while none is picked and for other stalls. */
    sellsAs: string;
    /** Whether the info panel shows it. */
    shown: boolean;
    /** Whether it was pulled down; it keeps its place in the list. */
    demolished: boolean;
    /** Whether its building moves: stalls whose models have a motion play it round and round, open or not. */
    moving: boolean;
} & (
    | {
          /** The simulation runs it, once a path runs past the tile it faces. */
          joined: true;
          /** The price it sells at, in hundredths, and whether it is open to guests there. */
          price: Money;
          selling: boolean;
          /** How many guests have bought from it. */
          customers: number;
          /** Broken down, shut until a mechanic mends it. */
          broken: boolean;
      }
    | { joined: false }
);

declare namespace stalls {
    function list(): StallInfo[];
    /** Breaks stall `stall` of list() down at once, as wear would; whether it was run by the park and whole. */
    function breakDown(stall: StallIndex): boolean;
    /** Opens stall `i` of list() in the info panel, as a click on it does. */
    function show(i: StallIndex): void;
    /** Puts stall `i` of list() in `state`, as its window's open-or-close tab does. Null once changed, else the
     *  string key of why it stays as it was (nothing on its menu). */
    function setState(i: StallIndex, state: "closed" | "open"): "CantOpenStallNoItems" | null;
    /** Sets the price of item `item` on stall `i`'s menu, in hundredths, as its window's items page does. */
    function setPrice(i: StallIndex, item: number, hundredths: Money): void;
}

/** What a person is at, as people.list() gives it for those the simulation walks. */
type PersonState =
    | "walking"
    | "queueing"
    | "riding"
    | "waiting"
    | "sitting"
    | "lost"
    | "buying"
    | "swimming"
    | "held"
    | "dropped"
    | "thrown"
    | "sliding"
    | "still";

/** A person the simulation walks: where they are (tiles, and world height `up`) and what they are at, `state`, with
 *  what goes with it. The other fields do not follow from the state (a swimmer's fields hold in the water, on a
 *  river and held over the pool alike), so they stay optional. */
type PersonOnPaths = {
    col: Tiles;
    row: Tiles;
    up: WorldUnits;
    /** Their party's number, shared by its members, while they are with it. */
    party?: number;
    /** A child guest. */
    child?: true;
    /** On their way out of the park. */
    leaving?: true;
    /** Walking in from a spawn point, not through the gate yet. */
    arriving?: true;
    /** How they go on foot. */
    gait?: "walk" | "run" | "weary" | "queasy" | "bursting";
    /** Food or drink from a stall still being had, or its empty. */
    carrying?: "food" | "drink" | "empty";
    /** The balloon they hold, by its item's symbol with its tag, as "Balloon:cid". */
    balloon?: string;
    /** A gesture they make now, by the motion it shows. */
    gesture?:
        | "jumpjoy"
        | "laugh"
        | "nodhead"
        | "shakehead"
        | "dizzy"
        | "vomit"
        | "knockdown"
        | "handticket"
        | "applause"
        | "lookwatch"
        | "disapproval"
        | "cry"
        | "horror"
        | "lookmap"
        | "turnlook"
        | "photo"
        | "idlestandard";
    /** Looking at something as they walk on past it. */
    glancing?: true;
    /** Stopped at a path item. */
    lingering?: PathItemKind;
    /** Firing a water cannon: the person they spray, while they have someone in reach. */
    spraying?: PersonIndex;
    /** In a pool complex, or held or falling out of one. */
    swimwear?: true;
    /** A swimmer: in the pool's water, not on the paving and coping round it. */
    in_water?: boolean;
    /** A swimmer crossing the water's edge, how. */
    pool_edge?: "dive in" | "climb out" | "ladder out" | "ladder in";
    /** A swimmer splashing someone in the water, or splashed by someone. */
    splash?: "splashing" | "splashed";
    /** A swimmer on a pool's sun lounger, under its shower or at another of its extras. */
    pool_extra?: "lounger" | "shower" | "other";
    /** Stopped round someone: an entertainer's show, a VIP for an autograph, or walking after the VIP. */
    watching?: "show" | "autograph" | "chasing";
    /** An entertainer in a show, the move they make now. */
    show?:
        | "wave"
        | "idle1"
        | "idle2"
        | "dancelevel1"
        | "dancelevel2"
        | "dancelevel3"
        | "falloverin"
        | "falloverout"
        | "dejection";
} & (
    | {
          /** A swimmer off a diving board, how far, and whether it is a high one. */
          diving: "climb" | "walk" | "jump" | "fall" | "surface";
          high_board: boolean;
      }
    | { diving?: undefined; high_board?: undefined }
) &
    (
        | {
              state: "sitting";
              /** The id of the bench's object, which of its seats, and whether they are getting up. */
              bench: PlacedObjectId;
              seat: number;
              rising: boolean;
          }
        | {
              state: "riding";
              /** The ride's place in rides.list, once found. */
              ride?: RideIndex;
              /** Seated on a ride, how they react to it. */
              reaction?: "waiting" | "calm" | "hands up" | "covering eyes" | "strained";
              /** Round a lazy river, resting in their ring or paddling. */
              floating?: "resting" | "paddling";
              /** On a slide climbed on foot, up its steps or down the slide. */
              climbing?: "climbing" | "sliding";
              /** Playing a crazy golf course: the hole (from 0, in the order played), where they are on it, and their ball while it is out. */
              golf?: {
                  hole: number;
                  phase:
                      | "paying"
                      | "to hole"
                      | "waiting"
                      | "walking on"
                      | "turn"
                      | "swinging"
                      | "rolling"
                      | "to ball"
                      | "walking off"
                      | "leaving";
                  ball: { col: number; row: number } | null;
              };
          }
        | {
              state: "sliding";
              /** Down ground the land tools tipped too steep, the motion they slide in. */
              slide: "frontslide" | "backslide" | "sitslide" | "dangleangry";
          }
        | { state: Exclude<PersonState, "sitting" | "riding" | "sliding"> }
    );

/** A guest's passport, once stamped: each stamp's post (as pathItems()' object), ink (0xAARRGGBB) and place on the
 *  page (0 to 1 across and down), and whether they were given the park's gift. */
interface Passport {
    stamps: { post: PlacedObjectId; colour: number; x: number; y: number }[];
    gift: boolean;
}

/** A person shown in the park, as people.list() gives them: guest or staff, and, when the simulation walks them,
 *  where they are and what they are at (no `state` when it does not). */
type Person = {
    index: PersonIndex;
    name: string;
    /** The point of the map they stand on, in tiles. */
    at: { col: Tiles; row: Tiles } | null;
    /** The numbers of the thoughts their window lists. */
    thoughts: number[];
} & (
    | {
          staff: false;
          /** What their window and the guest list show, 0 to 1. */
          happiness: number;
          passport?: Passport;
      }
    | ({
          staff: true;
          /** A seller: the id of the object of the stall or ride entrance they serve at. */
          post?: PlacedObjectId;
      } & (
          | {
                /** A worker the simulation runs: their job, and what their time at work goes on now. */
                role: "handyman" | "mechanic" | "guard" | "other" | "vendor" | "keeper" | "inspector" | "entertainer";
                job: "none" | "sweep" | "emptybin" | "mend" | "water" | "fix" | "inspect" | "watch" | "rest";
                /** The tiles of their patrol area; 0 when they have the whole park. */
                patrol: number;
            }
          | { role?: undefined; job?: undefined; patrol?: undefined }
      ))
) &
    ({ state?: undefined } | PersonOnPaths);
/** A person the simulation walks, with where they are and their `state`. */
type WalkedPerson = Exclude<Person, { state?: undefined }>;

declare namespace people {
    /** The people shown in the park, guests and staff, in the order the park keeps them. */
    function list(): Person[];
    /** Opens the window of person `i` of list() on the next frame, as a click on them does. */
    function show(i: PersonIndex): void;
    /** Renames person `i` of list() on the next frame, as typing in their window's name box does. */
    function rename(i: PersonIndex, name: string): void;
    /** The balloons let go of, floating off: where the middle of each is, its tile and world height. */
    function balloons(): { col: Tiles; row: Tiles; up: WorldUnits }[];
}

/** A level of a guest's feelings and needs, as the developer windows' editor names them. */
type GuestLevel =
    | "happiness"
    | "energy"
    | "nausea"
    | "wet"
    | "heat"
    | "hunger"
    | "thirst"
    | "bladder"
    | "swim"
    | "tolerance"
    | "sunburn";

declare namespace editor {
    /** Whether the developer windows' editor (F12) was drawn on the last frame. */
    function shown(): boolean;
    /** Picks person `i` of people.list(), a guest the simulation walks, as a click on their row in the editor's
     *  guest list does. */
    function pick(i: PersonIndex): void;
    /** The picked guest as the simulation has them: their levels, 0 to 1, and those held. */
    function guest(): { name: string; levels: Partial<Record<GuestLevel, number>>; held: GuestLevel[] } | undefined;
    /** Sets the picked guest's `level`, as its slider does; false when they have none. */
    function set(level: GuestLevel, value: number): boolean;
    /** Holds the picked guest's `level` where it is, or lets it go, as its hold switch does. */
    function hold(level: GuestLevel, on: boolean): void;
}

declare namespace structures {
    /** The structure being placed, while the placing tool is out: what its ghost shows and whether it may go there. */
    function placing():
        | {
              name: string;
              items: number;
              problem: "none" | "not owned" | "blocked" | "path";
              affordable: boolean;
              cost: Money;
              turns: number;
              height: number;
              ghost: boolean;
              at?: { col: Tiles; row: Tiles };
          }
        | undefined;
    /** How many tiles the picking out tool has marked. */
    function marked(): number;
}

declare namespace animals {
    /** The park's animals, each with a number of its own, its species, its name, the enclosure they live in (-1 for
     *  none), whether grown, male and bought rescued, whether they are in a crate, still lowered by the helicopter,
     *  held on the pointer, or out of every enclosure, their health and hunger from 0 to 1, the animal a predator is running after (-1
     *  for none), the point of the map they stand on, in tiles, the height of the ground under them, whether
     *  pregnant and whether due (on the way to a house or giving birth), the mother's id of one born in the park (-1 for none), its generation (2 for a "Jr"),
     *  whether it was born in the park or bought (a rescued or captured one is bought), the id of the animal it
     *  plays with (-1 for none), and what it is doing: a darted one is "tranquilised" while it falls asleep, then
     *  "awaiting_pickup" in its crate. A confiscated one is "lifted" in its crate by the helicopter, and one
     *  "showing_off" stands at a viewing gallery showing off to the guests. */
    function list(): {
        id: number;
        species: string;
        name: string;
        enclosure: number;
        adult: boolean;
        male: boolean;
        rescued: boolean;
        crated: boolean;
        flying: boolean;
        lifted: boolean;
        showing_off: boolean;
        held: boolean;
        escaped: boolean;
        health: number;
        hunger: number;
        hunting: number;
        at: { col: Tiles; row: Tiles };
        height: WorldUnits;
        pregnant: boolean;
        birthing: boolean;
        playing_with: number;
        /** The motion it is drawn in, as its motion set names the slot ("Stand", "EatLoop", ...); "" while crated. */
        motion: string;
        mother: number;
        generation: number;
        origin: "bred" | "bought";
        job:
            | "crated"
            | "idle"
            | "strolling"
            | "feeding"
            | "sleeping"
            | "birthing"
            | "playing"
            | "tranquilised"
            | "awaiting_pickup"
            | "playing_with_toy";
    }[];
    /** The animals' calls since the park opened, by sound: one each time a motion with sounds starts or comes round,
     *  whether or not it was heard (none are with --no-audio). */
    function calls(): Record<string, number>;
    /** A tranquiliser dart hitting the animal `id` (as animals.list() gives it), as one fired from the DartCam does:
     *  an escaped one, awake and out of its crate, falls asleep and a crate comes round it. Returns whether it took. */
    function tranquilise(id: number): boolean;
    /** Opens the window of the animal `id` (as animals.list() gives it), as a click on it does. */
    function open(id: number): void;
    /** Sets the animal `id` (as animals.list() gives it) free in the wild, as the player answering yes to its window's
     *  question does; one not grown or under 95% healthy is refused, the player told why. Returns whether it went. */
    function release(id: number): boolean;
    /** Sells the animal `id` (as animals.list() gives it), as a yes to its window's question does: what it fetched,
     *  in hundredths, or null for one still in its crate. */
    function sell(id: number): Money | null;
    /** Lifts the animal `id` (as animals.list() gives it) into its crate and sets it down on tile `tile`, as its
     *  window's move button and a click there do: in that tile's enclosure, or outside them all, where it escapes
     *  once out. The crate opens after a while. False, and nothing done, off the park's own land, and for one held,
     *  or lowered by the helicopter. An escaped one set down in an enclosure counts on the escaped-animals goals. */
    function move(id: number, tile: { col: Tiles; row: Tiles }): boolean;
    /** The animal or toy whose window is open, and its open tab by its help's string key; undefined when none is. */
    function shown(): { id: number; tab: string } | undefined;
    /** The animals' toys, each with a number of its own, its symbol in the build lists, its condition from whole (1)
     *  to gone (0), what each hit or bite takes of it, the animals it is for (plant-eaters, meat-eaters, strong ones;
     *  none set for any), whether it is food (an ice block for one diet), its enclosure, the id of the animal playing
     *  with it (-1 for none) and where it lies, in tiles. */
    function toys(): {
        id: number;
        symbol: string;
        condition: number;
        wear: number;
        for_plant_eaters: boolean;
        for_meat_eaters: boolean;
        for_strong: boolean;
        food: boolean;
        enclosure: number;
        player: number;
        at: { col: Tiles; row: Tiles };
    }[];
    /** Buys the toy `symbol` (an animal toy of the build lists, such as "enrichball") and drops it on tile `tile` of
     *  an enclosure, as the toy tool and a click there do. Its id, or null when refused: outside every enclosure, or
     *  more than the park can pay. */
    function placeToy(symbol: string, tile: { col: Tiles; row: Tiles }): number | null;
    /** Takes the toy `id` (as toys() gives it) away, as its window's button does; nothing is paid back. */
    function removeToy(id: number): boolean;
    /** What guests made of the animal `id` (as animals.list() gives it): their latest thoughts about it, newest first,
     *  each by its thought number (as a person's `thoughts` numbers them), the guest's name and when, in park seconds; its
     *  adopters, each with the fee they signed up at and whether they are still in the park; and its monthly fee. */
    function looks(id: number): {
        thoughts: { kind: number; guest: string; time: Seconds }[];
        adopters: { name: string; signed_at: Money; here: boolean }[];
        fee: Money;
    };
    /** Sets the monthly fee to adopt the animal `id` to `fee`, as its Adoptions tab's spinner does: from 100 to
     *  1000 hundredths in steps of 25. Returns whether it took. */
    function setAdoptionFee(id: number, fee: Money): boolean;
    /** The animal houses, each with a number of its own, its placed object and its keeper's hut's (0 for none), the
     *  enclosure it stands in (-1 for none), the keepers who look after it, and the point of the map its troughs
     *  stand on, in tiles. Each keeper has a number of their own, the job in hand, what they are at it on (the
     *  number of a house, dung or animal; -1 for nothing) and where they stand. */
    function houses(): {
        id: number;
        object: PlacedObjectId;
        hut: PlacedObjectId;
        enclosure: number;
        keepers: {
            id: number;
            job: "idle" | "strolling" | "filling" | "clearing" | "swapping";
            target: number;
            at: { col: Tiles; row: Tiles };
        }[];
        at: { col: Tiles; row: Tiles };
        /** How often its keepers fill its troughs */
        schedule: "infrequent" | "normal" | "often";
        /** Its kind, the symbol its species name as their house, in any case; empty for a house any animal eats at */
        kind: string;
    }[];
    /** The care of the animal `id` (as animals.list() gives it): the kind of house it eats at (empty for any), the
     *  tiles of enclosure it wants, its appetite (1 to 20) and sociability (0 to 20), its habitat and the health it
     *  mends to (0 to 1), whether a crowd of other animals annoys it, whether the park was warned it will be
     *  confiscated, and the tiles of water it counts as room (0 to 20); undefined for no such animal. */
    function care(id: number):
        | {
              house: string;
              space: number;
              appetite: number;
              sociability: number;
              habitat: number;
              mostHealth: number;
              annoyed: boolean;
              warned: boolean;
              waterUse: number;
          }
        | undefined;
    /** The animal house whose window is open, by its number in houses(), and its open page; undefined when none is. */
    function shownHouse(): { id: number; tab: "details" | "feeding" | "keepers" | "thoughts" | "" } | undefined;
    /** The dung lying about, each piece with the enclosure it lies in (-1 for none), its size from 0 to 2, and the
     *  point of the map it lies on, in tiles. */
    function dung(): { enclosure: number; size: number; col: Tiles; row: Tiles }[];
    /** The bodies of animals predators killed, each with its species, how far it has sunk into the ground and the
     *  point of the map it lies on, in tiles. */
    function carcasses(): { species: string; sunk: WorldUnits; col: Tiles; row: Tiles }[];
}
