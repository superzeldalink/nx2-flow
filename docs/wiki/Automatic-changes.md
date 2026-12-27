# Automatic changes (game loader)

The game loader changes a few things by itself so that a game can run in less memory than its own console gives it, or
without a service the title it was started over doesn't have. Each change is **tried first** and **taken back by the loader
itself** if the game stops starting with it. Whenever the loader makes a change, takes one back or leaves one out, it writes
what it did and why into `notice.txt` in the game's folder, and the menu shows it.

Nothing here applies to a start through LayeredFS.

## Where you see it

- **A game's options** (Y on the shelf): when there is a note, the first row is **Automatic changes — Read (A)**, with the
  focus on it. A opens the note; X in there clears it (the note only; nothing is undone or redone by that).
- **Advanced options > Automatic changes** shows the state: `On` or `Off`, and `patches left out` / `table taken back` when
  something was switched off.
  - Left/Right: whether the loader makes new changes at all (`Off` puts an empty file `noauto` in the game's folder).
  - X: try again what was left out or taken back, and clear the note.
- The log (`log.txt`) has the same lines, marked `[notice]`, `[fit]` and `[patch]`.

## What the loader does by itself

| What | When | How it is tried | What happens if it fails |
|---|---|---|---|
| **A smaller table of heaps, fitted** (`mods/System/HeapSize/…HeapDef.byml.zs`, and `told`) | a run was refused a mapping (short of memory beside its heap) and the game's heaps were measured | the next start puts it in place; it has held when a run with it has gone on 20 s longer than the measured one (3 minutes at most; 2 minutes for a game whose heaps can't be read) | the game ends itself before that with no mapping refused, or three starts don't get there: the next start puts the table before back (`fit-state.txt` says `reverted`) and fits no more |
| **The first table, by rule** | a game with a table of heaps made for its console's memory was started once here (that start measures: `heap-first`, `told-last`, `table-own.byml`) and has no table or `told` put there by hand | as above | as above: the table is removed again |
| **Changes to a Unity game's code** (`exefs_patches/audio-nx-output/`, `exefs_patches/video-unscaled-clock/`) | at the first start of a game that has the code they are for | `patch-trial` counts the starts; they have held after 90 seconds of a run | the game ends itself in its first 90 s with no mapping refused, or three starts don't reach 90 s: the next start leaves `exefs_patches` out (`patch-off`) and takes `exefs_patches-fallback/` in its place, if it is there |
| **Patch files you put there with `patch-trial` beside them** (as `nx2-fit/prepare.py` does for ones not yet proven on a console) | every start while `patch-trial` is there | the same | the same |

A game that ends itself *after* a mapping was refused is short of memory, which is not a table's or a patch's doing: nothing is
taken back for that.

Patch files that are **changed** after they were left out are not the ones that failed: the loader notices (it keeps a sum of
the folder in `patch-off`) and tries the new ones by itself.

## Redistributing memory between heaps

With `allocs` enabled, the loader can try a different split of the same total memory on the
next launch. It waits for at least 45 heap readings and checks the unresolved request again
at least 10 readings later. A successful retry seen at a later measurement cancels a pending
change. A failed OS mapping takes priority over redistribution.

The general rule needs two or more failures in one allocation class, a uniquely identified
heap and a fixed-size sibling with room to spare. Both must be leaf heaps under the same
parent. The donor keeps at least half of its measured spare space and a margin for growth.
The loader skips ambiguous or incomplete measurements. The change goes through the usual
trial and rollback. See `fit-next.txt` for a proposal and `fit-applied.txt` for the last trial.

Bananza has a different heap layout. For the original 3.2.0 table on a Civ VII host that
returned 6190 or 6192 MiB, a clean first launch records the budget. The second launch can
try a measured 6168 MiB profile with a 2060 MiB voxel heap. This works without `allocs`.
It leaves texture resolution alone and skips existing heap tables and manual memory choices.
An older, measured 1770 MiB layout has a separate recovery rule for a failed 450 MiB
allocation. Normal retries of smaller loads do not trigger it.

### Ocarina of Time

For version 1.1.1, a clean automatic setup can select the 6962 MiB profile after the first
launch records the original heap table and memory budget. The loader checks the build,
original table and host budget before applying the profile. The game gets a 924 MiB
TextureHeap and a 1405 MiB graphics heap. The profile keeps this split on subsequent
launches and retains startup recovery. Older 6826 MiB installations keep their matching
in-memory adjustments.

For Hyrule Market, use loader `civ7-2026-12-17` or later. Existing 6962 MiB users:
extract `oot-6962-profile-update-2026-12-18.zip` from the
[release](https://github.com/superzeldalink/nx2-flow/releases/tag/civ7-2026-12-18)
to the SD root, allowing replacement. The loader ZIP alone leaves profiles unchanged.
For a new setup use the [PC tools](https://github.com/superzeldalink/nx2-over-civ7/releases/tag/2026-12-18).

The build-specific IPS retains the pool adjustments and reserves 256 MiB for concurrent
loads. `lend` requests 208 MiB of spare pages. `texhalf` uses `256 release` to return
unused texture pages. Some textures may look softer. Leave **Texture reduction** on **Auto**.

If you use the PC preparation tool, run it again to update an older table. Its fixed
profile includes `nofit` and `noheaps`. Remove any leftover `allocs` marker from the
game folder when updating by hand. The in-game display works without heap profiling.

### Metroid Prime 4: Beyond

For the Nintendo Switch 2 Edition, version 1.1.0. Over a Switch game such as Civilization VII the game gets a heap of about
6126 MB; it is made for about 8400 MB. It used to end with error 2168-0002 when a new game was started, after the difficulty
was chosen. The loader now does the following without any setting:

- **Less kept in memory.** The game keeps up to 512 MB of each of its large PAK files in memory; now it's 256 MB. This frees
  about 840 MB.
- **Spare memory as a fallback.** When the game's heap has no room for a piece, it comes from about 130 MB of the loader's
  spare pages.
- **Room kept for movies.** Every movie needs one piece of 147 MB. After an hour of play the heap could have no gap that large:
  the movie never began and the game waited for it without end. The pieces of the first two movies are now kept for later ones,
  and go back to the heap when something else finds no room.
- **A bug of the game's is worked around.** A list with room for three entries could get a fourth, written over other data.
- **The console's speaker tuning is on.** The game doesn't ask for the "auto tune" of the output volume, as other Switch 2
  games do, and played more quietly. The loader turns it on for it.

Drawbacks:

- With less of the PAK files in memory, the game reads the card more often. How much this adds to loading isn't measured.
- Up to 295 MB stay reserved for movies while none is playing.
- The code changes are for version 1.1.0 only. Another version runs without them.

The game was played into its opening on a console, at 120 pictures a second, and to the start of play in the emulator with a
console's memory. It was also played on a console for over an hour, until a movie that never began. The change for that has been
run in the emulator only.

An empty file named `blackmenu` in the game's folder makes the main menu's movies black, should memory run short.

`noauto` leaves out the two code changes (the 256 MB and the list). `patch-off` has no
effect on this game: without these changes it doesn't get into a new game.

## Turning things off by hand

All of these are empty files in the game's folder (`/nx2-flow/<title id>/`):

| File | Effect |
|---|---|
| `noauto` | Disables new first tables, heap redistribution and Unity patches. Fitting after an OS mapping refusal stays on. |
| `nofit` | no table of heaps is put in place or taken back |
| `noheaps` | the game's heaps are not measured, so nothing is fitted either |
| `patch-off` | written by the loader: `exefs_patches` is left out. Delete it to have them tried again |
| `fit-state.txt` | written by the loader: delete it when it says `reverted` to let a table be fitted again |

## Language

A game's options > **Language** (game.cfg's `language`). A game asks the console which language to run in, and the console
answers for the title the menu was opened over: on a console set to Japanese every game started in Japanese. The loader
tells the game the language chosen here instead: English unless you change it. "The console's own" leaves the console's answer.

Through LayeredFS the same setting applies to 64-bit games: at each start the menu puts in a copy of the game's `sdk` that
answers the language chosen, and puts the game's own back afterwards. A 32-bit game gets the console's answer. If the game
doesn't have the language chosen, it gets the console's answer too. The game's `layered-log.txt` says what it was told.

## Volume boost

By default the loader passes through the game's final mix and AudioOut samples at 100%.
The game controls automatic device tuning and applet volume balance. No per-game file is needed.

**Advanced options → Volume boost** saves a percentage as `volume` in `game.cfg`.
Choose **Off** (100%) to return to the default. Higher values can distort loud passages.
If a game is quiet, include the `[audio]` and `[audio-check]` lines from `log.txt` when reporting it.
They show the selected gain, output channels, tuning and available system volume readings.
