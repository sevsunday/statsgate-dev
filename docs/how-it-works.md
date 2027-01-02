# How Statsgate works

A plain-language tour of the recorder. You don't need to know C++ to read it. File names are included so you can find the matching code.

## The short version

Statsgate is like a scorekeeper sitting inside Battlezone: Combat Commander (BZCC). While you play, it writes down what happens: shots, damage, kills, scrap, buildings and where the players are. When the match ends, it asks who won and saves everything to one compressed file. A website can then turn that file into stats.

It is made of two programs:

| File | Job |
|---|---|
| `statslauncher.exe` | Puts the recorder into the running game, then closes |
| `statsgate.dll` | The recorder itself, which runs inside the game |

It also needs **Extra Utilities 2**, a Steam Workshop item also by VTrider. It gives the recorder access to things the game doesn't normally share with mods, such as players' Steam IDs and build events.

## What happens, step by step

### 1. You start the launcher
*Code: `statslauncher/main.cpp`*

With BZCC already open, you run `statslauncher.exe`. It finds the game's window, asks Windows to load `statsgate.dll` into the game, and tells the recorder to start. This is called **DLL injection**. Mod tools use it, but so do cheats and malware, so antivirus software may be suspicious of it.

If something goes wrong, such as the game not being open, you get an error box.

### 2. The recorder wakes up
*Code: `statsrecorder/freestanding_client.cpp`, `dllmain.cpp`, `stat_client.cpp`*

The recorder:

- checks that no other copy is already running
- checks that its version of Extra Utilities 2 matches the one from the Workshop. If they differ, it shows a message and **closes the game**
- creates its folders and reads its settings file
- adds its `stats` commands to the game console

### 3. It waits for a match
*Code: `statsrecorder/mission_hook.cpp`*

About 20 times a second, the recorder asks "are we in a match yet?"

When the answer is yes, it connects itself to the game. BZCC keeps a list of functions to call when things happen, such as "an object was destroyed" or "a bullet hit something". The recorder swaps some of those entries for its own. This is called **hooking**.

Think of it as mail forwarding. Each event reaches the recorder first, the recorder makes a note, and then it passes the event on to the map's own code so the game can carry on as normal.

The game is frozen for a moment during the swap, so it can't use the list while it is being changed.

### 4. It records the match
*Code: `statsrecorder/stat_client.cpp`*

On the first game update, it notes the basics: map, start time, active mod, map size and each team's race.

After that, it records two kinds of information.

**A regular snapshot, on every game update.** The sample recordings in this repository run at 20 updates a second. Each snapshot has:

- every player's position, speed, health, ammo and current vehicle
- whether they have something targeted
- each team's scrap, pools and pool upgrades

**Individual events, as they happen:**

| Event | What is saved |
|---|---|
| Shot fired | Which player fired, and the weapon |
| Shot hit | Player who fired, what was hit, and the distance |
| Damage | Who dealt it, who took it, how much, and with what |
| Unit destroyed | The killer and the victim |
| Snipe | The shooter and the victim |
| Pickup | Who took which pod or crate |
| Building | Items queued, cancelled or finished, and where |
| Pool planted | Which team, and where |

Shots and hits are only recorded when a **player** fired. Damage and kills also include AI units.

All of this stays in the computer's **memory** until the match ends.

### 5. The match ends and the file is saved
*Code: `last_tick()` in `statsrecorder/stat_client.cpp`*

A box asks for the result: Team 1 Win, Team 2 Win, Draw or Game Cancelled. The recorder can't work out the winner itself, so this answer matters.

Once you answer, it adds the player list, compresses everything and saves one file named after the date and time in UTC, such as `2026-05-05-02-23-38.binpb.gz`. Then it clears its memory and waits for the next match.

## Where things are saved

Everything is in a `statsgate` folder inside the game's own documents folder:

| Item | What it is |
|---|---|
| `stats` folder | Your recordings |
| `statsgate.toml` | Settings: turn recording on or off, and choose where recordings go |
| `crash.txt` | Technical details, written if the recorder itself fails |

The settings file also has an output format option with a `json` choice, but the current code always saves the normal compressed format.

## Console commands

| Command | What it does |
|---|---|
| `stats.about` | Shows the version and credits |
| `stats.client.recording` | Says whether it is recording now |
| `stats.config.enabled` | Says whether recording is turned on in the settings |
| `stats.debug.allocations` | Shows how much memory the current recording uses |
| `stats.shutdown` | Saves the current recording, then stops the recorder |

## What is inside a recording

The file uses **Protocol Buffers** (protobuf), a compact format made by Google. It is then zipped with gzip. Think of a form with numbered boxes: both sides need the same blank form to know what each box means. That form is `statsgate.proto`.

Each recording has two parts:

1. **Header:** facts about the whole match, such as the map, players, races and result.
2. **Event stream:** the long list of snapshots and events, in order.

Every entry has a **tick**, which is the game's update counter. At 20 ticks a second, tick 1,200 is one minute in.

The 55 sample recordings in `sessions` range from about 250 KB to 14 MB, and are typically around 3.5 MB. They came from several early versions, so some lack newer information.

To read one yourself, run this from the `scripts` folder, leaving off `.binpb.gz`. It needs Python with the `protobuf` package, and the result can be very large.

```powershell
python tojson.py path\to\2026-05-05-02-23-38
```

**Be careful when changing `statsgate.proto`.** Websites that read these files depend on it.

## Good to know

- **A crash loses the match.** Nothing is saved until the end, so if the game crashes or is force-closed, that recording is gone.
- **The result box needs an answer.** The file isn't saved until you choose.
- **It sees what your copy of the game sees.** It runs on the PC of the person recording, not on a central server.
- **Updates can break it.** It depends on the game and Extra Utilities 2, so a change to either may need a new build.
- **It only works on exact game versions.** Extra Utilities 2 1.6.6 supports 2.0.205.3, 2.0.206.9, 2.0.206.10, 2.0.207.0 and 2.0.208.0. On any other version, starting the recorder **crashes the game**. "2.0.208 or newer" in the README is wrong: 2.0.210.2 needs updated versions of both Extra Utilities 2 and the recorder.

## Other ways to run it

What's described above is **freestanding** mode, where any player can record. The code also has the start of a **hosted** mode, where a map includes the recorder directly. The README describes it as future work, and the Lua version doesn't do anything useful yet.

A **replays** feature is being developed on a separate branch.

## How the code becomes a program

1. **vcpkg** downloads and builds the outside libraries, such as protobuf.
2. **CMake** reads the project and plans the build.
3. **Ninja** runs that plan.
4. **MSVC**, Microsoft's C++ compiler, turns the code into the `.exe` and `.dll`.

The result has to be **32-bit**, because BZCC is a 32-bit game and can only load 32-bit DLLs.

GitHub can do all of this automatically, using `.github/workflows/build.yml`.

## Map of the code

| Where | What it does |
|---|---|
| `statslauncher/main.cpp` | The launcher |
| `statsrecorder/stat_client.cpp` | The heart of the project: records and saves matches |
| `statsrecorder/mission_hook.cpp` | Connects to the game's events |
| `statsrecorder/freestanding_client.cpp` | The loop that waits for matches |
| `statsrecorder/thread_guard.cpp` | Briefly freezes the game during risky changes |
| `statsrecorder/command.cpp` | Console commands |
| `statsrecorder/dllmain.cpp` | Loading, unloading and the crash log |
| `statsrecorder/dll_client.cpp`, `lua_client.cpp` | Hosted mode |
| `statsrecorder/statsgate.pb.*` | Made automatically from `statsgate.proto`, so don't edit by hand |
| `include`, `lib` | Files for talking to BZCC and Extra Utilities 2 |
| `scripts` | Converts recordings to readable text |
| `sessions` | Sample recordings |
