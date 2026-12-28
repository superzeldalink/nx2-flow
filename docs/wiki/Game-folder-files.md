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
| `texhalf` | Enables reduction in Auto. The loader removes the highest resolution level from eligible Switch 2 textures at load time. The default minimum is 512 pixels on both sides. A number in this file sets a different threshold. A `dry` file counts candidates without changing them. `release` after the number (`512 release`) also gives the memory a cut texture file no longer uses back to the process, for games that keep each texture file in memory of its own (works on a console, 2026-12-15). `two=<side>` (`512 release two=1024`) takes two levels off textures of that side and more. Baked light maps (`RBake_...`) are never reduced. |
| `lend` | The loader's idle spare pages are lent to the game: where it asks its SDK for an address region of 6 MB or more, the region is placed there while room lasts. A number in the file is the most to lend, in MB; empty lends all but 120 MB. Made for Splatoon Raiders, which gets 177 MB this way and plays with it on a console (2026-12-16). |
| `nowait` | The game's threads never wait for log lines to reach the card. This fixes stutter caused by logging, but the last lines before a crash may be lost. |
| `nohdr` | Skip the loader's automatic HDR request for this game. Place the file at `/nx2-flow/nohdr` to apply it to all games. Delete it and relaunch to restore automatic requests. This leaves the game's own display settings intact. |
| `mic` | The game gets the console's microphone through the Switch 1 audio input service (`audin:u`), which the host title is allowed to use. Without it, a game is told there is no microphone. Tried with Ocarina of Time (humming). |
| `streamout` | Routes supported 48 kHz mono or stereo output streams through SDK AudioOut. Used for movie sound in Nintendo Switch Sports Resort. Without this file the loader selects AudioOut when the host refuses `audsmx:u` with `1015`. |
| `padtrace` | Logs up to 128 controller state changes in `log.txt` to check which buttons reach the game. Remove after testing. |
| `compat` | For a Switch 1 program: the console's own Switch 1 support modules are loaded after the game, as the console does for a Switch 1 game. They must be in `/nx2-flow/compat/` (`compat0.nso.zst`, `compat1.nso.zst`, `compat2.nso.zst`), rebuilt from a dump of your own console's memory; they are Nintendo's code and aren't included. Tried with Metroid Prime 4. |
| `allocs` | Logs large allocations and failed requests in `allocs.txt`. With automatic changes enabled, the loader can [redistribute heap memory](Automatic-changes.md#redistributing-memory-between-heaps) on the next start. |
| `recorder` | Records where each of the game's threads is, 100 times a second, to `recorder.dat`. nx2-over-civ7's `recorder.py` decodes it. Used to find hangs and crashes. |
| `heapsoften` | `heaps.txt` is written at every look for the first five minutes instead of every 10 to 30 seconds, for a game that crashes early. |
| `heapsay` | One heap-name prefix per line (8 at most): heaps whose name starts with one of them are logged as they are made, filled and ended. |
| `opens` | Logs the files the game opens and how much it reads. |
| `micprobe` | A test: at start the loader asks `audin:u` for its microphones, records about a second and logs the sound levels. |
| `patch-trial` | Beside `exefs_patches`: the patches are on trial. If the game ends by itself soon after starting, the loader leaves them out and writes `patch-off`. After 90 seconds they count as working. |
| `lazy` | An experiment: the game's heap gets memory only when it is first touched. The retail kernel ends a program at such a fault, so this doesn't work on a console. Off unless this file exists. |
| `pakheaders` | Metroid Prime 4 1.1.0: the start of each PAK file is read 128 KB at a time and kept, for the many small reads the game makes there as it starts. |
| `bounce` | Reads that go straight into the game's memory go through a buffer of the loader's first. A try against a crash; it wasn't the cause. |
| `blackmenu` | Metroid Prime 4 1.1.0: black in place of the main menu's two movies, which saves about 70 MB of the game's memory for each. An empty file. |
| `mp4mem` | Metroid Prime 4 1.1.0: `watch` only logs how much memory the game's large pieces take and lends nothing. A number is the smallest piece, in KB, that is put in the spare pages first. Without the file, the spare pages are used only when the game's heap is full. |
| `sbmem` | Stellar Blade, build 7DD1A600: `off` leaves the game's memory as it is. `watch` also logs what the game really uses, who takes its large pieces, and every half minute where its threads are; the log grows large. Without the file, the loader's spare pages are lent to the game and its textures wait while less than 450 MB are left. |
| `romtrace` | Logs samples of the reads of the game's files, 25 a second at most, with their results. |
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

## Texture reduction

Choose **Settings → Texture reduction** for all games started with the game loader.
**Auto** keeps the existing profiles and `texhalf` files. **On** tries to save memory
by lowering texture detail. **Off** keeps full detail, which can cause missing textures
in games with limited texture memory, including Ocarina of Time.

To make an exception, open a game's **Advanced → Texture reduction** and use
Left or Right to pick **On** or **Off**. Press **X** to use the global setting again.
Changes apply at the next launch and leave the NUP untouched. The game needs
to use a supported texture format and loading path. Check the game's log for
`[texhalf]` counts to see how many textures actually changed.

For example, if you turn reduction on globally, consider turning it off for
Donkey Kong Bananza, where earlier tests showed a visible loss of detail.
