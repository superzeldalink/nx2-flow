# What is where, and how the programs talk

Two homebrew programs for a Switch 2, both in one folder of the card so that the homebrew menu shows one entry:

```
/switch/nx2-flow/nx2-flow.nro      the menu: lists the games, starts one, receives files from a computer
/switch/nx2-flow/nx2-game.nro      the game loader: runs the game of one NUP file. Started by the menu, not by hand
```

## On the card

```
/nx2-flow/menu.cfg                 the menu's settings, lines of key=value
/nx2-flow/games/                   the games (the default; menu.cfg's "games" names another folder): NUP files, NSP files,
                                   and game folders (below)
/nx2-flow/.layered                 while a game is in a title's place through LayeredFS: what was moved, to put it back
/nx2-flow/layered-restore.txt      what putting it back did, the last time
/switch/prod.keys                  the console's keys, to unpack an NSP file (Lockpick_RCM writes them there). Read on the
                                   console only
/nx2-flow/covers/<ID>.jpg|png      a game's front cover;  covers/full/<ID>.jpg|png  the whole wrap
/nx2-flow/covers/ids.txt           lines of <title id>=<GameTDB code>: which code a game's cover is filed under
/nx2-flow/cache/                   the menu's own: what it read of each NUP file (library.txt) and the games' icons
/nx2-flow/transfer.log             the menu's own: the figures of every large file received from a computer
/nx2-flow/<title id>/              one game's folder, named by its title id (16 hex digits, lower case):
    save/                            its saved data: the slot named "default"
    saves/<slot>/                    its saved data, other slots: one folder each, named by the user
    lfs-save/<user>/                 its saved data when it runs through LayeredFS, one folder for each user of the console
    lfs-saves/<slot>/<user>/         the same, other slots (apart from the game loader's: the two are kept separately)
    layered-log.txt                  what the last start through LayeredFS did
    exefs_patches/                   (also copied to sdmc:/kaihen/exefs_patches/nx2-flow/ while it runs through LayeredFS)
    cache/<index>/                   its "cache storage", what a game keeps that it can make again: one folder for each
                                     index (four hex digits), apart from the saved data and the same for every slot
    log.txt  log.prev.txt  crash.txt the loader's log of the last run, of the one before, and a run that ended badly
    mods/                            files laid over the game's own (the default set)
    modsets/<name>/                  other sets of such files, one folder each
      (a set's) Code/                not the game's files: mods' code, <name>.nxh (nx2-relink's hook files, made for one
                                     game and one version of it: checked, then mapped and called before the game starts,
                                     at most 4), and the empty switch files such code looks for
    exefs_patches/                   IPS / IPS32 patches for the game's modules, named by NSO Build ID (<build_id>.ips[32],
                                     directly here or one subfolder deep as <mod>/<build_id>.ips[32])
    game.cfg                         the game's settings, lines of key=value
    debug                            an empty file: the detailed log is on
    nvnnative                        an empty file: the game's calls to the graphics driver are not counted by the loader
                                     (the log then has no line of how fast the game runs). For a game that needs it only
```

`<ID>` is the title id, or the code GameTDB names the game's cover by.

## Starting a game through kaiHEN's LayeredFS

kaiHEN 20261128.1 and later serve a game's code and files from the card in place of a title installed on the console (its
LayeredFS: `sdmc:/kaihen/contents/<title's folder>/`). A game started that way runs with its own code, graphics driver and shaders,
as on its own console. Game folders, NSP and XCI files always start this way, NUP files only when menu.cfg's or game.cfg's
`start` is `layered`; a kaiHEN without LayeredFS (its protocol below 13, or LayeredFS off) starts NUP files with the game loader
all the same, and says so.

The game is to be a **game folder**:

```
<games folder>/<name>/exefs/          its program: main, sdk, subsdk0.. (or exefs.nsp), and <name>.stub for a module it hasn't
<games folder>/<name>/romfs.bin       its files as one RomFS image (or a romfs/ folder of loose files). Of 4 GB or more: an exFAT card
<games folder>/<name>/info.txt        title_id, kind (1 compatibility mode, 2 native, 3 enhanced edition), title, publisher,
                                      version, save, journal: lines of key=value. Optional (then main.npdm says the title id)
<games folder>/<name>/icon.jpg        its icon (optional); control.nacp, its control data (optional)
```

nx2-layered's game folders (with its direct.txt) are taken as they are. The menu makes one:

- of a **NUP file**, when it is first started this way: it asks first, unpacks it (the game and its updates' files laid over it;
  added content isn't kept), and deletes the NUP file once the folder is whole;
- of an **NSP file** (a game in the compatibility mode: it runs this way only), with `/switch/prod.keys`, and with its update's
  NSP when it is beside it (its title id ends in 800). Both are deleted once the folder is whole;
- of a **game card's dump (XCI)**, the same way (its "secure" partition's NCAs; an update on the same card is laid over the
  game). A card of several games asks which one; such a dump is kept, so that its other games can be unpacked too.

nx2-layered's game folders (`/nx2/<name>/`) are listed too, read where they are, with nx2-layered's own slots of saves
(`save-lfs/`, `save-lfs-<N>/`: the slot named N). A NUP, NSP or game card's dump of a game whose folder is on the card already is
listed with the folder, as one game: starting it asks whether to delete that file to keep room (X keeps it, and it isn't asked
again: game.cfg's `keep_file=on`); where LayeredFS isn't to be used (a kaiHEN without it, or the game set to the game loader), its
NUP file is what starts.

A 32-bit game runs only in place of a 32-bit title with the same address space, and a Switch 2 Edition only in place of a
Switch 2 Edition. Each title's main.npdm is read through kaiHEN's fsp-ldr clone (a copy kept in `/nx2/.npdm/<id>.npdm`): its
bits, its system resource size (a title that keeps less than the game's main.npdm asks isn't taken, unless Whole RomFS is on),
and its ACI services (one the game uses that the title doesn't allow is warned of before the start).

Its saves through LayeredFS are one for each user, in slots apart from the game loader's (`lfs-save/`, `lfs-saves/<slot>/`): the
slots screen works on these when the game starts this way, and can copy the game loader's saves of a game (earlier versions of
nx2-flow) into the slot in use, for each user. When the title's save is smaller than the game asks, the menu says so: the game
can be started all the same, or the title's save enlarged first (asked in red: it can't be undone; each save is copied to
`/nx2/.donor-saves/<title>/before-enlarge/` first). When the title is a game card's that isn't in, the menu says what to do, and
"Load settings" opens the game's options for its start through LayeredFS alone (+ starts it again).

Before it starts, a screen shows what the start will do (nx2-layered's): the title it runs in place of, the slot of saves (in
place of itself: the console's own saves, recommended, or a slot), whole RomFS, "Don't show this again" and Start. A warning of
the title's save comes first: smaller than the game's, or the game's size not known (its files have no control data: then it is
taken from its saves on the card, or not known at all); Y enlarges the title's save there (asked in red). B goes back to the
shelf. ZR on the shelf opens the screen, also when it was set not to be shown. What it changes is the game's game.cfg, never
nx2-layered's donor.cfg.

Starting it (lfs/lfs_run.c, after nx2-layered's launcher, whose code it shares):

1. what an earlier start moved is put back (nx2-flow's `.layered`, and nx2-layered's `/nx2/.layered`);
2. the title to run in place of is picked (game.cfg's `donor`): of the game's kind, the title the menu is opened over first;
3. the game folder's exefs/ and romfs.bin are moved (renamed) into `sdmc:/kaihen/contents/<title's folder>/`, a folder of mods
   the title had there set aside; the game's mod set is **copied** there as `romfs/` (loose files, which kaiHEN takes before
   romfs.bin's; a set with a romfs/ folder in it, as Atmosphère's are, gives that folder; Code/ is the game loader's and isn't
   copied), and its exefs_patches/ to `sdmc:/kaihen/exefs_patches/nx2-flow/`. Before that, an empty `romfs.whole` is made beside
   romfs.bin when the game is to have its whole RomFS (game.cfg's `whole`, else menu.cfg's), and deleted when it isn't; it goes
   in with romfs.bin (and `romfs.layer.bin`, when the folder has one). A fork of kaiHEN serves romfs.bin with that mark as the
   game's whole RomFS, in place of the title's, instead of laying its files over the title's one by one: a game of very many
   files fits that way. Stock kaiHEN ignores the mark. A game whose files are a romfs/ folder never gets it. With it, an empty
   `exefs/main.npdm.srs.<8 hex>` gives the game its own system resource size (its main.npdm's word 0x14), which the fork serves
   in the title's main.npdm; and the folder's `ngc-sdk.nso`, when it has one, goes in as `exefs/sdk` (the game's own kept as
   `sdk.nx2`). Put back takes these out again;
4. the title's saves are copied to the card the first time (`sdmc:/nx2/.donor-saves/`, shared with nx2-layered), and each user's
   is given the game's from `lfs-save/<user>/`;
5. the system is asked to start the title, and the menu ends.

The next start of nx2-flow puts it all back: the game folder's files moved home, the copies deleted, the game's saves copied to
its slot and the title's own put back.

## menu.cfg

| key | meaning |
|---|---|
| `games` | the folder the games are in (`/nx2-flow/games` when absent) |
| `start` | `layered`: NUP files start through kaiHEN's LayeredFS when it has it; anything else: with the game loader |
| `defaults` | `2`, written by the menu. When it is absent the menu sets `start` to `loader` and `game_diagnostics` to `off` once, as a card from before these became the defaults holds the old ones |
| `whole` | `off`: a game started through LayeredFS has its `romfs.bin` laid over the title's files one by one, unless its game.cfg says otherwise (below); anything else: served as its whole RomFS |
| `style` | how the games stand on the shelf, by name (`Showroom` when absent) |
| `covers` | `hidden`: every game shows its own icon; anything else: covers are shown |
| `cases` | `off`: covers are flat pictures; anything else: they stand as cases |
| `theme` | `light`, or dark |
| `transfer_kbps` | the most the menu's file receiver takes from the network, in KB a second; 0 or absent: no limit |
| `transfer_block_kb` | the receiver's one write to the card, in KB (64 to 4096; 1024 when absent) |
| `transfer_queue` | how many such blocks may wait for the card before the network is held back (2 to 64; 8 when absent) |
| `transfer_rcvbuf_kb` | the receiving socket's own buffer, in KB (64 to 2048; 256 when absent) |
| `split` | MB: a file the receiver is sent that is larger than this is written in parts of this size (`Name.001`, `Name.002`, ...). Absent: a file is written whole, and in parts of just under 4 GB only where the card can't take it whole |
| `texture_reduction` | `auto` (default) follows game profiles and existing `texhalf` files. `on` enables runtime reduction for supported textures. `off` disables it even for profiles that rely on it. The game loader reads this at launch. |
| `game_diagnostics` | `on` or `off` (default). The setting controls initial visibility on the game loader's watched native NVN path. |

In a supported game hold ZL, ZR and both stick clicks on the same controller for two seconds. Release before toggling again. This leaves the next launch setting alone. The game still receives the buttons.

The strip shows presents per second, free process memory in MiB, the last reported display mode and the last sampled vibration mode (`HD2` for a mounted Switch 2 device in native mode, `NX` for compatibility or a legacy device). Dashes mean there is no reading yet. The vibration indicator describes SDK state and cannot measure motor strength. LayeredFS launches and `nvnnative` bypass this display.

The loader reuses the launch read buffer for cached NVN commands and pixels. It allocates no HUD heap or thread. A visible strip submits one copy and fence per present. Samples refresh about once per second. A zero-timeout fence check skips an update while the GPU is using its pixels.

## game.cfg

Written by the menu, read by the loader. A key that is absent or empty means the default.

| key | meaning | default |
|---|---|---|
| `mods` | `off`: nothing of the mod set is used, neither its files nor its code | on |
| `modset` | the folder under `modsets/` to lay over the game | `mods/` |
| `modson` | through LayeredFS: the folders of `modsets/` checked, a `\|` between their names; they are used together, in place of `modset` | none |
| `standin` | through LayeredFS: `off` leaves a service the title doesn't allow refused, as the console does | on |
| `sdsaves` | through LayeredFS: `off` swaps the slot's saves with the title's while the game runs, as before; on, the game reads and writes them straight on the card | on |
| `hooks` | `off`: the mod set's code (`Code/*.nxh`, below) is not loaded; its files still are | on |
| `save` | the slot of saved data to use: the name of a folder under `saves/` | `save/` (the slot "default") |
| `memory` | MB the game is told of (2048 to 8992). **Advanced** | decided by the loader |
| `language` | the language the game is told to run in, a code as the console's own are (`en-US`, `ja`, `fr`, `de`, `it`, `es`, `ko`, `nl`, `pt`, `ru`, `zh-Hans`, `zh-Hant`, `en-GB`, `fr-CA`, `es-419`, `pt-BR`); `console`: what the console answers (its own language, among those of the title the menu was opened over). Through LayeredFS for 64-bit games only, in a copy of the game's `sdk` made at each start. The menu: a game's options, "Language" | `en-US` |
| `texture_reduction` | **Advanced → Texture reduction** sets `on` or `off` for this game. X clears the override. The game loader checks this before the global setting. | inherit `menu.cfg` |
| `volume` | game loader: a percentage (25 to 800) by which what the game plays is made louder or quieter; above 100 the loudest moments can distort. **Advanced** ("Volume boost") | 100 |
| `room` | MB the loader keeps for itself while it opens the game (128 to 2048); what the game turns out not to need of it is given back to the game. **Advanced** | 1024 |
| `modules` | `whole`: no module is merged with another; `merge`: all that may be are. **Advanced**, by hand: the menu has no row for it | merged only when the game needs the places |
| `dlc` | `off`: the add-on content the NUP file holds is not given to the game. By hand: the menu has no row for it | given |
| `start` | `layered` or `loader`: how a NUP file starts (a game folder and an NSP file start through LayeredFS only) | menu.cfg's |
| `donor` | the title it runs in place of through LayeredFS: `current` (the title the menu is opened over), `random`, or a title id | automatic |
| `self` | `off`: it never runs in place of its own installed copy | it may |
| `whole` | `on` or `off`: whether its `romfs.bin` is served as the whole RomFS (below) | menu.cfg's |
| `selfsave` | the slot it plays with when it runs in place of itself (its installed copy); empty: the console's own saves, untouched | the console's |
| `ngc` | `off`: the folder's `ngc-sdk.nso` (nx2-layered's name filter stand-in) isn't put in as the game's sdk | put in, when there is one |
| `prestart` | `off`: A starts it through LayeredFS at once, without the start settings screen (ZR on the shelf still opens it) | shown |

The advanced ones are shown behind a warning: a wrong value keeps a game from starting. Removing the key puts it right again.
The detailed log is not a key: it is the file `debug` in the game's folder.

A slot's name, as the menu makes them: letters, digits, spaces, `-`, `_` and `.`, at most 32 characters, never `default` (that
is `save/`). A `save` that names a folder that isn't there is the loader's to make.

## What the game loader keeps in a game's folder

Besides `game.cfg`, `log.txt` and `crash.txt`, the game loader reads and writes these in `/nx2-flow/<title id>/`. All are small;
`docs/wiki/Automatic-changes.md` says what the loader does with them.

| File | Written by | What it is |
|---|---|---|
| `notice.txt` | loader | what the loader changed by itself, took back or left out, and why; the menu shows it (a game's options, "Automatic changes") |
| `noauto`, `nofit`, `noheaps` | you (the menu writes `noauto`) | empty files: no change by rule / no table put in place or taken back / no heaps measured |
| `told` | you, or the loader with a fitted table | MB the game is told of, whatever there is |
| `told-last` | loader | `mb=`, `from=`, `given=`: what the last start told the game, why, and the memory the process had for it |
| `heap-less`, `heap-first` | loader | MB the game's first heap was smaller than what it was told of (`heap-less` only when that differs from its table's figure) |
| `table-own.byml`, `table-own.txt` | loader | the game's own table of heaps, unpacked, and its name and sum |
| `heaps.txt`, `heaps.prev.txt` | loader | the game's heaps as measured during a run |
| `fit-next.zs`, `fit-next.txt` | loader (or `nx2-fit`) | a table of heaps for the next start, and the figures it was made from |
| `fit-state.txt`, `fit-before.zs`, `fit-applied.txt`, `fit-died` | loader | a fitted table's trial: its state (`trying`, `held`, `reverted`), the table before it, what was applied |
| `exefs_patches/`, `exefs_patches-fallback/` | you, `nx2-fit`, or the loader by rule | `.ips` files named by the module's build id, in the folder or one level below |
| `patch-trial`, `patch-died`, `patch-off` | loader (`patch-trial` also by `nx2-fit`) | the trial of `exefs_patches`: starts so far; the game ended itself with them; they are left out (with why, and a sum of the folder) |
| `texhalf` | you | reduce eligible textures by one mip level (default minimum side 512). For the OoT hatch test, `512 cucco` keeps the seven item body and fur textures at full resolution. Empty the file to restore the usual reduction. |
| `allocs`, `allocs.txt` | you / loader | with `allocs` there, every large piece a game takes from its heaps is written to `allocs.txt` (one game's heaps only: see the loader's `allocs.c`) |

## Starting a game

The menu asks the homebrew loader to start `nx2-game.nro` next (`envSetNextLoad`) and exits. The arguments:

```
argv[0]   sdmc:/switch/nx2-flow/nx2-game.nro
argv[1]   the NUP file, as a path of the card: sdmc:/nx2-flow/games/Some Game.nup
argv[2..] menu=sdmc:/switch/nx2-flow/nx2-flow.nro      (optional: what to start again when the game is closed)
          room=<MB>                                    (optional: game.cfg's "room", which the loader must know before it can read files)
```

Everything else the loader needs it reads from the NUP file and from the game's folder.

## A NUP file in parts

For a card that takes no file of 4 GB (FAT32) a NUP file may be kept cut in parts, made with any tool that cuts a file in
pieces. `loader/runtime/nupparts.h` is the one place that says which names are one game's parts; the loader and the menu both
use it.

```
Game.nup.001  Game.nup.002           a number as the last ending (from 0 or 1; any number of digits up to four)
Game.nup.part1  Game.nup.part2       "part" and a number
Game.nup.aa  Game.nup.ab             letters, after ".nup" only
Game.nu0  Game.nu1                   the ending's last letter made a number
Game.part1.nup  Game.001.nup         the number before the ending
<folder>/00  <folder>/01             nameless parts: the folder is the game, and may hold other files beside them
```

- One game's parts share the name and the way they are numbered, follow one another from 0 or 1 with none missing, and are at
  least two (a folder of nameless parts may hold one). A name that looks like a part and has no such company is a file of its
  own if it ends `.nup`, and nothing otherwise.
- The parts are the whole file's bytes in order; they may be of any sizes.
- `argv[1]` for a game in parts is its first part (`sdmc:/nx2-flow/games/Game.nup.001`) or, for nameless parts, the folder.
  The loader finds the rest beside it.
- The menu looks into the folders of the games folder: a folder that holds one game's parts and no other game's file is that
  game; any other folder's files are listed as the games they are.
- A folder that the console itself takes for one file (the archive attribute set, as its own tools make them for a file of
  4 GB on such a card) is opened as that file: it needs none of this.

## Receiving files from a computer

The menu has a screen that does what Toronja Transfer does (toronja's `tools/transfer-nx`): it listens on TCP port 28302 and speaks
the same protocol ("TTX1": PING, LIST, PUT, GET, DELETE, HASH, MKDIR), so the same program on the computer sends to either. It
listens while that screen is open, and looks for games again when it is closed.

Nothing is different on the wire. What is different is how a file is received (`menu/source/transfer.h`): the network fills
blocks of one size (`transfer_block_kb`), a second thread writes each to the card with a single write, into a file given its whole
size first, and at most `transfer_queue` blocks wait between the two: when the card falls behind, the menu stops reading the
socket, whose buffer is small (`transfer_rcvbuf_kb`), so the sender is held back by the connection itself. `transfer_kbps` caps the
pace from the first byte. Every file of 8 MB or more leaves three lines in `/nx2-flow/transfer.log`: seconds, MB a second, the
longest time with nothing written, how full the queue got, how long the writes took, and where the time went.
