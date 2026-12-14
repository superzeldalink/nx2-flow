# Files in a game's folder (this fork)

The game loader reads and writes small files in each game's folder on the card, `/nx2-flow/<title id>/`. To turn
something on, create an empty file with that name; delete it to turn it off. This page lists the files this fork added.
Upstream's files (`told`, `mods`, `refuse`, `debug` and others) aren't repeated here. The automatic changes, and the files
that turn them off (`noauto`, `nofit`, `noheaps`, `patch-off`), are on [Automatic changes](Automatic-changes.md).

These were made for running games over a Switch 1 host title, Civ VII. The tools that prepare a game's folder, and the
list of tested games, are in [nx2-over-civ7](https://github.com/superzeldalink/nx2-over-civ7).

## Switches

| File | What it does |
|---|---|
| `texhalf` | A Switch 2 game's 2D textures of 512 pixels or more on both sides lose their largest level as the game loads them. That saves memory, at lower texture detail. Used for Ocarina of Time; it looked bad in Donkey Kong Bananza. |
| `nowait` | The game's threads never wait for log lines to reach the card. This fixes stutter caused by logging, but the last lines before a crash may be lost. |
| `nohdr` | Skip the loader's automatic HDR request for this game. Place the file at `/nx2-flow/nohdr` to apply it to all games. Delete it and relaunch to restore automatic requests. This leaves the game's own display settings intact. |
| `mic` | The game gets the console's microphone through the Switch 1 audio input service (`audin:u`), which the host title is allowed to use. Without it, a game is told there is no microphone. Tried with Ocarina of Time (humming). |
| `compat` | For a Switch 1 program: the console's own Switch 1 support modules are loaded after the game, as the console does for a Switch 1 game. They must be in `/nx2-flow/compat/` (`compat0.nso.zst`, `compat1.nso.zst`, `compat2.nso.zst`), rebuilt from a dump of your own console's memory; they are Nintendo's code and aren't included. Tried with Metroid Prime 4. |
| `allocs` | Logs large allocations and failed requests in `allocs.txt`. With automatic changes enabled, the loader can [redistribute heap memory](Automatic-changes.md#redistributing-memory-between-heaps) on the next start. |
| `recorder` | Records where each of the game's threads is, 100 times a second, to `recorder.dat`. nx2-over-civ7's `recorder.py` decodes it. Used to find hangs and crashes. |
| `heapsoften` | `heaps.txt` is written at every look for the first five minutes instead of every 10 to 30 seconds, for a game that crashes early. |
| `heapsay` | One heap-name prefix per line (8 at most): heaps whose name starts with one of them are logged as they are made, filled and ended. |
| `opens` | Logs the files the game opens and how much it reads. |
| `micprobe` | A test: at start the loader asks `audin:u` for its microphones, records about a second and logs the sound levels. |
| `patch-trial` | Beside `exefs_patches`: the patches are on trial. If the game ends by itself soon after starting, the loader leaves them out and writes `patch-off`. After 90 seconds they count as working. |
| `lazy` | An experiment: the game's heap gets memory only when it is first touched. The retail kernel ends a program at such a fault, so this doesn't work on a console. Off unless this file exists. |
| `slowread` | For the PC (emulator) only. `<MB per second> <microseconds per read>` makes each read of the game's files as slow as on a console's card. |

The language and volume boost chosen in the menu are stored here too, in `game.cfg`; see [Automatic changes](Automatic-changes.md#language).

## Written by the loader

| File | What it holds |
|---|---|
| `heaps.txt` | The game's own heaps, measured while it runs. nx2-over-civ7 builds memory tables from it. |
| `allocs.txt` | With `allocs`: who took the heaps' memory. |
| `notice.txt` | What the loader changed by itself and why. The menu shows it in the game's options. |
| `report.txt` | The console's crash report of the game's last run, read at the next start: its error code and a list of allowed fields. |
| `fit-state.txt`, `fit-next.txt`, `fit-next.zs`, `fit-applied.txt`, `fit-before.zs`, `fit-died` | The memory table being tried, and the one before it. When `fit-state.txt` says `reverted`, delete it to let a table be tried again. |
| `table-own.txt`, `table-own.byml` | The game's own heap table, as read at a start. |
| `heap-less`, `heap-first` | Figures measured at an earlier start: how much smaller the game's first heap was than what the game was told it had. The first-table rule reads them. |
| `recorder.dat`, `regs.dat` | With `recorder`: the threads' places, and the registers of the threads it watches. |
| `patch-died` | With `patch-trial`: the game ended while the patches were on trial. |
