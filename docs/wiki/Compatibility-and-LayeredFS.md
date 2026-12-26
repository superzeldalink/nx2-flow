# Compatibility and LayeredFS

> [!WARNING]
> **Experimental. Use it at your own risk.** There is no warranty, and the authors take no responsibility for any damage or
> loss (console, card, saved data, account). Use it only with dumps of games you own, made by you on your own console.

nx2-flow can start a game in two ways. This page explains both, how the menu chooses between them, what each one needs, what
can go wrong, and how to recover.

| | The game loader | kaiHEN's LayeredFS |
|---|---|---|
| Program | `nx2-game.nro`, started by the menu | the console itself starts an installed title; kaiHEN serves the game's files in its place |
| Reads | a NUP file (whole, or cut in parts) | a **game folder** (`exefs/` and `romfs.bin` or `romfs/`) |
| Games | Switch 2 games in NUP form | Switch 2 games, Switch 2 Editions, Switch games (64-bit and 32-bit) |
| The game runs as | the title the homebrew menu was opened over (the "host") | an installed title (the "donor") |
| Saves | in `/nx2-flow/<title id>/save/` or `saves/<slot>/` | swapped into the donor's saves while it runs; kept in `lfs-save/` and `lfs-saves/<slot>/` |
| Needs | the game loader on the card | kaiHEN 20261128.1 or later, with LayeredFS working |
| Default | for NUP files | for game folders, NSP and XCI files (for NUP files when set) |

## 1. The game loader

The loader (`/switch/nx2-flow/nx2-game.nro`) runs a Switch 2 game straight from its NUP file. Nothing is unpacked to the card:
it reads the NUP file's table of contents, takes the game and its updates (the newer over the older), gives the game its added
content as the console would, unpacks the program's modules into memory and asks the console's loader service to map them.
The game's files stay in the NUP file and are read from there.

The game runs **as the host**: the title you held R on to open the homebrew menu. It gets that title's memory, its memory for
graphics, its system resource and the services it may open.

### Its limits

- **Seven modules.** The console's loader service maps seven images besides the program's own. A game with more modules, or
  one that loads modules of its own as it runs, has the ones that allow it merged into one image. A game that still doesn't
  fit can't run this way. `modules=whole` in `game.cfg` turns merging off (a merged module is less surely right).
- **The host decides memory and services.** A Switch 2 game needs a Switch 2 title as its host: a Switch title's host has too
  little memory. The top of the menu shows the host and what it has (memory, GPU memory, system resource) and warns of an
  applet host, a Switch title host, or a host with little memory (a Switch 2 title gives about 9100 MB).
- **Services.** The loader stands in for services a game can run without (network, online data and the like) and says so in
  the game's `log.txt`. It can't stand in for the rest: if the host may not open a service the game needs, the game ends.
- **Compressed files.** A Zstandard file inside the NUP file is unpacked whole into memory the first time it is read. The menu's
  file check warns of any over 256 MB: such a file can run out of memory. Repack it uncompressed, or raise **Room** in the
  game's Advanced options.
- **Advanced options** (`memory`, 2048 to 8992 MB; `room`, 128 to 2048 MB) can help a game that runs out of memory, and can just
  as easily keep it from starting. Removing the key puts it back to automatic.
- **Only NUP files.** Switch games (NSP, XCI) and game folders don't start with the loader.

### Lazy memory (experimental, untested on a console)

A game's options (Y) > Advanced > **Lazy memory**, or `lazy=on` in `game.cfg` (or an empty file `/nx2-flow/<title id>/lazy`).
Off by default.

A Switch 2 game asks for its heap in one piece, sized by the memory it is told of, and a heap is real memory from that moment.
With lazy memory the game is told of `memory` from `game.cfg`, or 8992 MB, and gets a heap of that size at once, but real memory is
used only for the pages it touches: each 64 KB chunk is mapped the first time the game reads or writes it. It is meant for a host
with less memory than the game was made for, such as a Switch title, which has about a third of a Switch 2 title's. A game that
touches more than the host has still runs out.

- **It needs a host with a system resource.** Mapping memory as the game runs (MapPhysicalMemory) is refused without one. The log
  says how much the host has.
- **A self-test runs before the game starts.** It maps a chunk, makes a fault on purpose and checks that the thread is resumed with
  every register as it was. If the log ends at "a fault is made on purpose", this console can't resume a fault, and the start
  fails. The loader leaves `/nx2-flow/<title id>/lazy-test`, and lazy memory stays off after that (the menu shows "self-test
  failed"). **X** on the row clears it.
- Memory the kernel or the graphics driver is handed (a system call's arguments, the buffers of a service request, an NVN memory
  pool) is mapped first, since the kernel answers unmapped memory there with an error instead of a fault. A pointer *inside* a
  request's data (some graphics and audio requests) is not followed. If a service fails only with lazy memory on, that is the
  likely cause.
- `lazy_chunk_kib` in `game.cfg` changes the chunk size (4 to 2048 KB, a power of two). Larger chunks mean fewer faults but more
  memory used for each touch.
- The log has a `[lazy]` line about every 30 seconds and one at the end: memory mapped, faults, and maps refused.

Ported from Ounce2NX's lazy memory (MIT), without its reclaim of all-zero pages.

### The file check

A game's options (Y), then X, checks a NUP file: that it is a NUP container, that it is all there (every part, nothing cut
short), that it has a program, and what it holds. A file that looks broken is also said before the game starts, with
**Launch anyway** and **Back**. Warnings that are not errors (a large compressed file, parts of unequal size) are shown only on
the check screen.

![The file check warning of a large compressed file](images/47-health-zstd-warning.png)

## 2. kaiHEN's LayeredFS

kaiHEN 20261128.1 and later can serve a game's code and files from the card **in place of a title installed on the console**.
The console starts that title (the **donor**), and kaiHEN gives it the game's program and files instead of its own. The game
then runs with its own code, its own graphics driver and shaders, as on its own console: nothing is relinked or translated.

When the menu opens it asks kaiHEN whether LayeredFS can be used. If kaiHEN is older, or LayeredFS is turned off or failed to
set up (`sdmc:/kaihen/layeredfs/status.txt` says more), the menu says why and NUP files start with the game loader instead.
Game folders, NSP files and XCI files can't start at all then.

### The game folder

```
<games folder>/<name>/exefs/        the program: main, sdk, subsdk0... (or exefs.nsp), and an empty <name>.stub
                                     for each module the game hasn't
<games folder>/<name>/romfs.bin     the game's files as one RomFS image (or a romfs/ folder of loose files)
<games folder>/<name>/info.txt      title_id, kind, title, publisher, version, save, journal (optional)
<games folder>/<name>/icon.jpg      its icon (optional); control.nacp, its control data (optional)
```

`kind` in `info.txt` is 1 for a Switch game (run in the compatibility mode), 2 for a native Switch 2 game, 3 for a Switch 2
Edition. Without `info.txt`, the title id is taken from `main.npdm`. Folders made by nx2-layered (`/nx2/<name>/`) are listed too
and read where they are.

A `romfs.bin` of 4 GB or more can't be one file on a **FAT32** card. There it is written as a folder of parts,
`romfs.bin/00`, `romfs.bin/01`... (two digits from 00, each 4,294,901,760 bytes but the last, at most 64), which kaiHEN
20261201 and later reads as one image. Settings > **Extraction** can write it in parts on any card. Proven on the console
with parts on an exFAT card; **not tried on a FAT32 card yet**.

### What happens when it starts

1. Anything an earlier start moved is put back first.
2. A donor is picked (below).
3. The folder's `exefs/` and `romfs.bin` are **moved** (renamed, not copied) into `sdmc:/kaihen/contents/<donor's folder>/`. Mods
   the donor already had there are set aside. The game's mod set is **copied** in as `romfs/`, and its `exefs_patches/` copied
   to `sdmc:/kaihen/exefs_patches/nx2-flow/`.
4. The donor's saves are copied to the card (the first time ever: `/nx2/.donor-saves/<title>/`; each start: `current/`), and
   each user's save is given the game's own from the card.
5. The menu asks the system to start the donor, and closes.

The **next time nx2-flow opens**, it puts everything back before anything else: the game's files go home, the copies are deleted,
the game's saves are copied to its slot, and the donor's own saves are restored. What a start did is in
`/nx2-flow/<title id>/layered-log.txt`; what putting it back did, in `/nx2-flow/layered-restore.txt`. If something couldn't be
put back, the menu says so and won't start another game through LayeredFS until it can.

### The donor

The console knows the running game as the donor. So:

- **It must be of the game's kind.**

  | game | donor it can use |
  |---|---|
  | native Switch 2 game | a native Switch 2 title |
  | Switch 2 Edition | a Switch 2 Edition |
  | Switch game, 64-bit | a Switch title (no Switch 2 Edition), 64-bit |
  | Switch game, 32-bit | a 32-bit Switch title with the same address space |

- **The game gets the donor's permissions and memory** (from the donor's `main.npdm`): its services, its system resource size.
  The menu reads each title's `main.npdm` through kaiHEN (a copy goes to `/nx2/.npdm/`). A title that keeps less system
  resource than the game asks for is not taken (unless Whole RomFS is on, below). A title that doesn't allow a service the game
  uses is warned of before the start.
- **32-bit games.** The console often can't tell whether an installed title is 32-bit. A 32-bit game then runs in place of its
  own installed copy, a title known to be 32-bit, or a title you choose by hand after two warnings. In place of a 64-bit title,
  the console closes the game with an error as it starts.
- **Which one.** A game's options (Y) > **In place of**:
  - *Automatic*: the title the homebrew menu was opened over when it fits, else another that can start now, the game's own
    installed copy last. A title whose save is large enough is preferred.
  - *The title the menu is opened over*: only that one.
  - *At random*: any that fits and can start now.
  - *One title*: chosen from the list of titles that fit.
- **May replace its own copy** (on by default): the game may run in place of its own installed copy. It then gets that copy's
  installed update, added content and saves, which may not match the version on the card.
- **A donor on a game card that isn't in** is set up all the same, and the menu says what to do: close this title (HOME, then X;
  don't take a card out before it is closed), insert the card, and start the donor from HOME. Opening nx2-flow again undoes it
  instead.

If no installed title fits, the menu says so: insert or install a game of that kind (a game card must have been started once
from HOME for the console to know it).

### Switch 1 games over Civ VII

Upstream never uses Civ VII as a donor. This fork does: it is a Switch title, so a 64-bit Switch game (NSP, XCI) can run in
its place. One game, Nidhogg 2, has been tried this way on a console so far.

Use the [kaiHEN fork's release](https://github.com/superzeldalink/kaihen/releases) of 2026-12-26 or later. With the one before,
pressing R in the game, also for the controller screen's L + R, could lock the whole console the next time that screen opened.

1. Put your console's own `prod.keys` in `/switch/`, and the game's NSP or XCI (with its update NSP beside it) in the games folder.
2. To keep the file, set **Settings > Extraction > Once a file is unpacked** to *Keep the file*. Otherwise it is deleted.
3. Start the game in nx2-flow. It is unpacked once, then Civ VII is started with the game's files.
4. **Afterwards**, open nx2-flow once and close it: this gives back Civ VII's folder in `kaihen/contents/`. Then open the
   homebrew menu again, holding R until it appears, before starting a Switch 2 game. Don't copy other files into
   `kaihen/contents/` before that. While the Switch game's files are in place, the
   `.stub` files and `sysres` are set aside, so a Switch 2 game would have less memory.

A 64-bit game's saves are read and written on the card, and Civ VII's saves aren't touched. This needs
`/nx2-flow/standin.nso`: without it, for a 32-bit game, or with *Saves on the card* off, the saves are swapped (see
[Saves](#saves)), so keep a backup of your Civ VII saves. The start screen says which, but doesn't check that `standin.nso` is
there; the game's `layered-log.txt` says what was done. A 32-bit Switch game may not start.

A 64-bit game is told to run in English unless you choose another [language](Automatic-changes.md#language) for it.

## How the menu picks the way

- **Settings (−) > Start games**: *With the game loader* (the default) or *Through LayeredFS*. Stored as `start` in
  `/nx2-flow/menu.cfg`.
- **A game's options (Y) > Start**: *As the menu says*, *Through LayeredFS*, or *With the game loader*. Stored as `start` in the
  game's `game.cfg`. Only a NUP file has this choice.

| on the card | how it starts |
|---|---|
| a NUP file | as its own option says, else as Settings say; with the game loader if LayeredFS can't be used |
| a game folder | through LayeredFS only |
| an NSP file, a game card dump (`.xci`) | through LayeredFS only, after unpacking into a game folder |
| a game folder whose NUP file is still beside it | the folder through LayeredFS, or the NUP file with the game loader when the game is set to the loader or LayeredFS can't be used |

The shelf shows each game's way ("Starts through LayeredFS" or "Starts with the game loader").

## The start settings screen

Before a start through LayeredFS, a screen shows what the start will do:

- **In place of**: the donor (Left/Right to change).
- **Saved data**: the slot of saves on the card the game plays with. In place of its own copy, it reads *Saves (in place of
  itself)*, and the default is the console's own saves, untouched (recommended).
- **Whole RomFS**: below.
- **Don't show this again**: then A on the shelf starts the game at once. **ZR** on the shelf opens this screen at any time.
- **Start**.

Warnings come first, at the top: the donor's save is smaller than the game asks, the game's save size isn't known, a 32-bit
game over a title whose kind can't be read. **Y** enlarges the donor's save from here (asked first, in red). **B** goes back to the
shelf with nothing started. The screen changes only nx2-flow's `game.cfg` of the game, never nx2-layered's settings.

![The start settings screen with a small-save warning](images/01b-start-settings.png)

## Whole RomFS

Settings > **Whole RomFS** (on by default), or per game in its options and on the start settings screen.

When on, the menu writes an empty marker file, `romfs.whole`, next to `romfs.bin` before the start, and an empty
`exefs/main.npdm.srs.<8 hex digits>` carrying the game's own system resource size. **These do something only with a modified
kaiHEN (a fork) that supports them**: it serves `romfs.bin` as the game's whole RomFS instead of laying its files over the
donor's one by one, which lets a game with very many files start, and it gives the game its own system resource size. Stock
kaiHEN ignores both files, and the game starts as with Whole RomFS off.

- A game whose files are a `romfs/` folder never gets it.
- With Whole RomFS on, the menu does not filter out donors that keep less system resource than the game asks for (it expects
  the fork to give the game its own). **With stock kaiHEN, turn it off** if a game closes as soon as it starts: the menu then
  skips such donors.

## Unpacking NUP, NSP and XCI into game folders

LayeredFS reads game folders only. The first time a game in another form is started this way, the menu asks first, shows the
size and the free room, and unpacks it:

| on the card | what the menu does |
|---|---|
| NUP file | unpacks the game and its updates into a folder; **added content is not kept**; then deletes the NUP file |
| NSP file (a Switch game) | unpacks it with its update's NSP when that is beside it (title id ending in 800); then deletes both |
| game card dump (`.xci`) | the same (an update on the card is laid over the game); a card with several games asks which one, and is kept |
| game folder | nothing: it is read where it is |

- **NSP and XCI files need your console's own keys**, as `/switch/prod.keys`. The menu reads them on the console, and they never
  leave it. Without them the menu says so and does nothing. (The [companion program](Companion-app.md) can also unpack on the
  PC with your own copy of the keys there; it sends them only to your own card or console, when you press **Send**.)
- The folder is built under a hidden name and renamed only when it is whole. The original file is deleted only after that, so
  the room for both is needed. B stops unpacking: what was made is deleted and the file stays.
- On a FAT32 card, a game whose files make 4 GB or more is unpacked with `romfs.bin` in parts (the question before unpacking
  says so). Not tried on a FAT32 card yet.
- A game on the card twice (its folder and its file) is shown once. Starting it asks whether to delete the file (X keeps it and
  doesn't ask again). Settings > **Check for duplicates** lists them all. Without its NUP file, a game can't start with the game
  loader any more.
- The menu can also back up a game card in the slot, as an XCI file or straight to a game folder (with the keys).
- An NSP or XCI in parts (`Game.nsp.001`, `Game.nsp.002`...) is read as the one file. Settings > **Extraction** lists every
  file, unpacks one, cuts one in parts or joins its parts, and can keep the file once it is unpacked (see
  [Settings](Settings.md#extraction)).

![The question before a NUP file is unpacked](images/48-launch-warning.png)

## Saves

A 64-bit Switch game reads and writes its saves **straight on the card**, through `/nx2-flow/standin.nso`, and the donor's saves
are left alone. This is the default (*Service stand-in* and *Saves on the card* on).

Otherwise (a 32-bit game, either of them off, or no `standin.nso`) the game saves **into the donor's saves**, because the console
knows it as the donor, and nx2-flow swaps them around each run. The swap below is about that case.

- **Slots.** Each slot holds one save per user of the console: `lfs-save/<user>/` (the default slot) and
  `lfs-saves/<slot>/<user>/`. These are separate from the game loader's saves (`save/`, `saves/<slot>/`). The slots screen can
  copy the game loader's saves of a game into the slot in use, for each user. An empty slot starts the game anew.
- **The swap.** Before the start, every user's donor save is copied to the card (`/nx2/.donor-saves/<title>/current/`). Only if
  every copy is whole is each donor save emptied and given the game's. If writing the game's in fails, the donor's own are put
  back at once. After the run (next time nx2-flow opens), the game's saves are copied to its slot and the donor's restored.
- **First-use copy.** The first time a title is used as a donor, its saves are also copied once to `/nx2/.donor-saves/<title>/`
  (shared with nx2-layered), and never written over.
- **Self saves.** In place of its own installed copy, the game uses the console's saves as they are, with nothing swapped,
  unless a slot is chosen for that on the start settings screen (`selfsave`). Then the console's saves are copied aside and put
  back next time.
- **The game's save size.** It comes from the game's control data, or else from the installed copy's. If neither is there, it
  is estimated from the game's saves on the card (the largest user's of any slot: twice that, journal one and a half times). If
  there are none, it isn't known.
- **Small-save warnings.** A game can't make the donor's save larger. If the donor's save is smaller than the game asks, or the
  game's size isn't known, the menu warns before the start: the game may fail to save or close when it saves. You can start it
  anyway, choose another donor, or enlarge the donor's save.
- **Enlarging the donor's save** makes every user's save of that title as large as the game asks (or 32 MB with a 16 MB
  journal when the size isn't known). Each save is copied to `/nx2/.donor-saves/<title>/before-enlarge/` first. **It can't be
  undone**: a save can't be made smaller again. If it is interrupted (power off, card out, error), that title's save can be
  damaged or lost, and in the worst case the console's save storage. It has been tried on few saves.

## Services

A game run through LayeredFS has the donor's permissions. If the game's `main.npdm` uses a service the donor's doesn't allow,
the menu lists them before the start: the game will be refused them and may close when it uses one. **Start it all the same**
goes on; **Load settings** (X) opens the start settings to pick another donor. A game folder with nx2-layered's
`ngc-sdk.nso` (a name filter that needs no service) gets it as its `sdk` while it runs, unless `ngc=off` in `game.cfg`.

With the game loader, the host's services are the ones that count (see its limits above).

## Switch 1 and Switch 2 titles, 32 and 64 bits

- **Switch 2 games** (title ids beginning `04`): the loader (from NUP, with a Switch 2 host) or LayeredFS (over a native Switch 2
  donor).
- **Switch 2 Editions**: LayeredFS over another Switch 2 Edition.
- **Switch games** (`01`, from NSP or XCI): LayeredFS only, over a Switch title. 64-bit games need a 64-bit donor, 32-bit games a
  32-bit donor with the same address space. The game loader doesn't run Switch games.
- The homebrew menu itself opens over a Switch 2 game or a Switch 2 Edition, not over a Switch game with no Switch 2 Edition.

## Memory and size limits

- **LayeredFS**: the game has the donor's memory and system resource. A game that needs more system resource than the donor
  keeps closes as it starts (the menu skips such donors when Whole RomFS is off, or a fork serves the game's own size).
- **The game loader**: the host's memory, GPU memory and system resource. Large compressed files are unpacked into memory.
- **Card**: exFAT is best. On FAT32 a NUP of 4 GB or more is kept in parts, and a `romfs.bin` that large is written in parts (kaiHEN 20261201 or later; not tried on a FAT32 card yet). Unpacking needs room for the folder besides the
  original file.

## What can't work

- A game that needs a service its donor (or host) doesn't allow, when it actually uses it.
- A game whose system resource need is larger than every donor's, with stock kaiHEN.
- A 32-bit game in place of a 64-bit title, or a 64-bit game in place of a 32-bit one.
- A game of one kind in place of a title of another kind (a Switch game over a Switch 2 title, and so on).
- With the game loader: Switch games, a game with more modules than can be fitted in seven images, a Switch 2 game over a
  Switch host.
- Added content of a NUP file unpacked for LayeredFS (it isn't kept).
- Starting through LayeredFS with a kaiHEN older than 20261128.1, or with LayeredFS off.
- With a game file unpacked on FAT32: a game whose files make one file of 4 GB or more.

## Compatibility checklist

| symptom | likely cause | what to try |
|---|---|---|
| "This kaiHEN can't start it" / NUP files start with the loader | kaiHEN older than 20261128.1, or LayeredFS off or failed | update kaiHEN; check `sdmc:/kaihen/layeredfs/status.txt`; remove `sdmc:/kaihen/layeredfs/disabled` if you made it |
| "No title on this console fits this game" | no installed title of the game's kind | install or insert a game of that kind; start a game card once from HOME |
| Game closes as soon as it starts (LayeredFS) | donor keeps less system resource than the game, or a 32/64-bit mismatch | turn Whole RomFS off (stock kaiHEN) so such donors are skipped; choose another donor |
| Screen stays black after the start | the donor can't run the game (kind, bits, memory) | close it and recover (below); choose another donor |
| Game closes when it saves | donor's save smaller than the game's | another donor with a large enough save, or enlarge (read the risks first) |
| Game closes when entering a name, or at an online feature | donor doesn't allow a service the game uses | choose a donor that allows it (the warning names the services) |
| "Start it from HOME" | the donor's game card isn't in | follow the steps shown, or open nx2-flow again to undo |
| "Not everything could be put back" | a file was in use or the card is full | read `/nx2-flow/layered-restore.txt`; free room; open nx2-flow again |
| "The console's keys are needed" | no `/switch/prod.keys` | put your console's own keys there |
| Game starts with the wrong version or saves | it replaced its own installed copy | turn off **May replace its own copy**, or pick another donor |
| Mods not applied (LayeredFS) | the game's files are a `romfs/` folder, or mods turned off | use a `romfs.bin` folder; check the mod set in options; the mod set's `exefs/` and `Code/` are never used |
| Loader: "This NUP file looks incomplete" | file cut short or a part missing | copy it again; check every part |
| Loader: game ends on a service | the host may not open it | open the homebrew menu over another host, ideally the game itself |
| Loader: crash, out of memory | low-memory host, or a large compressed file | a Switch 2 host; repack uncompressed; raise Room or Memory |
| Loader: "no module defines..." | too many modules or a missing function | not fixable from the menu: it needs a port |

Logs: `/nx2-flow/<title id>/layered-log.txt` (LayeredFS start), `log.txt` and `crash.txt` (game loader),
`/nx2-flow/layered-restore.txt` (putting back). A game's options (Y) show the last log and crash report on the console.

## Precautions and risks

- **Back up your saves first.** Copy the saves of any title you will use as a donor, and of the games you will run, to a
  computer before you start. The menu's copies on the card are a safety net, not a backup.
- **Don't play the donor as itself** before opening nx2-flow again: while a game is in its place, the donor's files and saves
  are the game's.
- **Don't turn the console off, put it to sleep, or take the card out** while the menu is copying saves, putting things back,
  unpacking, or enlarging a save. Enlarging can't be undone.
- **Keys stay yours.** The menu reads `/switch/prod.keys` on the console; the companion program reads your own copy on the
  PC. The companion sends it only to your own card or console (into `/switch/prod.keys`), and only when you press **Send**;
  neither sends it anywhere else. Never share it, and never put it in a report,
  an issue or a pull request.
- **Only for games you own.** Use dumps you made yourself, of games you own. No game, key or console file is part of this
  project.
- **No warranty, no liability.** The software is provided as is. The authors aren't responsible for any damage or loss of
  console, card, saves or account.

### If a game crashes or the screen stays black

Nothing is damaged by a game that closes with an error, but the donor's place stays taken and its saves stay swapped until
nx2-flow is opened again. To recover:

1. Close the error message (or the stuck title: HOME, then X).
2. **Start the donor title normally once before using it again**: press A on it (don't hold R) and wait until it shows something.
   Don't play or save.
3. Close it: HOME, then X.
4. Start it again **holding R** to open the homebrew menu, and open nx2-flow. It puts everything back (files, mods, saves) before
   anything else, and says if something couldn't be.
5. Read `/nx2-flow/<title id>/layered-log.txt` and `/nx2-flow/layered-restore.txt`, then try another donor or turn options off
   one at a time.
