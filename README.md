# Statsgate

Super work in progress, only use this if you know what you're doing!

Currently supports freestanding mode where you can collect stats as a player without any map implementation.
In the future it will support hosted mode where a lua or dll mission can implement stats directly.

## How to record stats

Things you need:
- [Extra Utilities 2](https://steamcommunity.com/sharedfiles/filedetails/?id=3515140097) (the workshop item just needs to be installed)
- BZCC version 2.0.205.3, 2.0.206.9, 2.0.206.10, 2.0.207.0, 2.0.208.0 or 2.0.210.2 (latest devtest)
- Stat recorder app (currently just the development version linked below)

[Download the nightly build here](https://nightly.link/VTrider/statsgate/workflows/build/main/statsgate-nightly.zip)

Simply run statslauncher.exe with BZCC open and it will start the stat client. Use the `stats` command
in the console for a list of commands. Games will be automatically recorded until you close BZCC. 
The stat sessions will be saved to the `statsgate` folder in mydocs. 

## After a BZCC beta update

Extra Utilities 2 and statsgate only work with the exact versions listed above. After every beta update
both need a new version first, until then the launcher tells you that the game isn't supported yet.

Once the recorder runs again, compare a new recording with an older one to check that no kind of event went missing:

`python scripts/compare_recordings.py old.binpb.gz new.binpb.gz`

## Website

For the latest data go to https://vtstats.bz

The name is a VSR joke from when players stopped playing out of fear of their winrate
decreasing after F9bomber started publishing stats.

## Development

Currently working on replays, see the replays branch.

To build it yourself you need:
- Latest MSVC build tools
- vcpkg
- CMake
- Ninja

Only tested on Windows 11
