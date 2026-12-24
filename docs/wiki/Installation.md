# Installation

## Requirements

- **A Switch 2 that runs kaiHEN.** kaiHEN is not part of nx2-flow. Set it up with kaiHEN's own pages:
  <https://ouncebrew.github.io/kaihensite/>.
- **kaiHEN 20261128.1 or later** to start games through LayeredFS (game folders, NSP and XCI files). With an older kaiHEN, or with its
  LayeredFS turned off, only NUP files start, with the game loader. The menu says so when it opens.
- **An SD card** with room for your games. A game can take several GB.
  - **exFAT** is best. On FAT32, a game folder's `romfs.bin` of 4 GB or more is written as a folder of parts (kaiHEN 20261201 or later; not tried on a FAT32 card yet).
  - On **FAT32**, a NUP file of 4 GB or more can be kept in parts (see below). It then starts with the game loader only.
- **Backups of games you own**, made by yourself.
- **For NSP and XCI files only:** your own console's keys, dumped by yourself (for example with Lockpick_RCM), at
  `/switch/prod.keys`. The menu reads them on the console only; the companion program can also use your own copy on the PC.

## Put it on the card

1. Download the zip of the [latest release](https://github.com/Olmectron/nx2-flow/releases/latest).
2. Unzip it onto the root of the SD card. You then have:

   ```
   /switch/nx2-flow/nx2-flow.nro      the menu (what the homebrew menu shows)
   /switch/nx2-flow/nx2-game.nro      the game loader (started by the menu, not by hand)
   ```

3. Copy your games to `/nx2-flow/games/`. Folders inside it are looked into too (three levels deep).
4. Put the card back in the console.

The folder `/nx2-flow/games/` is made the first time the menu opens, if it isn't there.

## Start it

1. With kaiHEN running, **hold R** while you start a game from the HOME menu. The homebrew menu opens in place of the game.
   (The first time with a game, the game starts as usual. From the second time on, the homebrew menu opens.)
2. Start **nx2-flow**.
3. The top of the screen says which title the menu was opened over (the "host") and what it has: memory, memory for graphics,
   system resource. A host with little memory is shown in yellow.

The host matters for games started with the game loader. For games started through LayeredFS, see
[Compatibility and LayeredFS](Compatibility-and-LayeredFS.md).

## What the menu can read

| On the card | What it is | How it starts |
|---|---|---|
| `Game.nup` | A NUP file (whole, or in parts) | With the game loader. Or, when set, unpacked once into a game folder, then through LayeredFS. |
| `Game.nsp` | An NSP file (a Switch game), with its update's NSP beside it if you have one | Unpacked once with `/switch/prod.keys`, then through LayeredFS. |
| `Game.xci` | A game card's dump | Unpacked once with `/switch/prod.keys`, then through LayeredFS. A card of several games asks which one. |
| `Game/` with `exefs/` and `romfs.bin` | A game folder | Through LayeredFS, as it is. |
| `/nx2/<name>/` | nx2-layered's game folders | Through LayeredFS, read where they are. |
| `/switch/<name>.nro`, `/switch/<folder>/<name>.nro` | Homebrew programs | Started as the homebrew menu starts them (in the views that show homebrew). |

A NUP, NSP or XCI file is deleted once it is unpacked whole (after you agree). A dump of a card with several games is kept.

### A NUP file in parts (FAT32)

A FAT32 card takes no file of 4 GB or more. Cut the NUP file in parts on the computer and copy all the parts to
`/nx2-flow/games/`. The menu shows them as one game.

| Tool | How | Makes |
|---|---|---|
| 7-Zip (Windows) | Select the file, **File > Split file...**, size `4000M` | `Game.nup.001`, `Game.nup.002`, ... |
| `split` (Linux, macOS, Git Bash) | `split -b 4000m Game.nup Game.nup.` | `Game.nup.aa`, `Game.nup.ab`, ... |

The README lists every name that works.

## Covers

A cover is a picture named by the game's title id (16 hex digits):

```
/nx2-flow/covers/<title id>.jpg         the front only
/nx2-flow/covers/full/<title id>.jpg    the whole wrap: back, spine and front, left to right
```

- `.jpg`, `.jpeg` or `.png`. With both, the whole wrap is shown.
- A front is about 0.615 as wide as it is tall (500 x 813, say). A whole wrap is about 1.3 times as wide as it is tall
  (1300 x 1000).
- The title id is the name of the game's folder in `/nx2-flow/`. A game's options show it on the **Folder** line, and the
  back of its case (Flip) shows it too.
- A game with no cover shows a case made of its icon and its name.
- **Settings > Download covers** fetches covers from GameTDB for the games listed in `/nx2-flow/covers/ids.txt` (lines of
  `<title id>=<GameTDB code>`). The console needs internet access.

## What is where on the card

```
/switch/nx2-flow/nx2-flow.nro      the menu
/switch/nx2-flow/nx2-game.nro      the game loader
/switch/prod.keys                  your console's keys (for NSP and XCI files)
/nx2-flow/menu.cfg                 the menu's settings
/nx2-flow/views.txt                the views and their folders
/nx2-flow/games/                   your games (another folder can be picked in Settings)
/nx2-flow/covers/                  covers (covers/full/ for whole wraps, covers/ids.txt for GameTDB codes)
/nx2-flow/styles/                  your own styles
/nx2-flow/style-log.txt            why a style (or one of its sound files) failed
/nx2-flow/folders/                 folders' pictures (<folder name>.png or .jpg, square)
/nx2-flow/backgrounds/             games' own background pictures, for the styles that show them
/nx2-flow/arrange/                 where games were placed by hand in the arranged styles
/nx2-flow/cache/                   the menu's own: what it read of each file, and icons
/nx2-flow/transfer.log             figures of large files received from a computer
/nx2-flow/<title id>/              one folder per game: saved data, logs, mods, settings (game.cfg)
/nx2/.donor-saves/                 the saves of titles games ran in place of, kept the first time (shared with nx2-layered)
```

## Update

1. Download the new release.
2. Unzip it onto the root of the card, and replace the files when asked.

Your games, saves, covers and settings in `/nx2-flow/` stay as they are.

## Remove it

1. Open nx2-flow once more, so that anything a LayeredFS start moved is put back.
2. Delete `/switch/nx2-flow/`.
3. Delete `/nx2-flow/` only if you no longer want what is in it. **Your saves are in `/nx2-flow/<title id>/`**: copy them
   first.
