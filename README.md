# nx2-flow

> [!WARNING]
> **Experimental software. Use at your own risk.** Back up your saves before use. No warranty: the authors take no responsibility for any damage or loss (console, SD card, USB drive, saved data, account).

> [!IMPORTANT]
> **Only use dumps of games you legally own and dumped.** No games, keys, or console files are included or provided.

**nx2-flow** is a visual game launcher and library manager for Nintendo Switch 2 running **kaiHEN**. Drop your game dumps onto your SD card and swap them out with an installed game.

> [!NOTE]
> **This is a fork** of [Olmectron/nx2-flow](https://github.com/Olmectron/nx2-flow). Its game loader runs Switch 2 games inside a Switch 1 host title, **Civ VII**, started holding R on kaiHEN. Setup, tools and the list of tested games are in **[nx2-over-civ7](https://github.com/superzeldalink/nx2-over-civ7)**. See [This fork](#this-fork-games-over-a-switch-1-host) below. The fork's work is on the branch **`nx2-over-civ7`**; `main` follows upstream. Over Civ VII, start games with the **game loader**, not through LayeredFS (see below).

![nx2-flow default shelf view](docs/shelf.jpg)

| | | |
|:-:|:-:|:-:|
| [![Coverflow](docs/images/thumbs/coverflow.jpg)](docs/images/coverflow.png)<br>Coverflow | [![Channels](docs/images/thumbs/channels.jpg)](docs/images/channels.png)<br>Channels | [![Glass](docs/images/thumbs/glass.jpg)](docs/images/glass.png)<br>Glass |
| [![Boxes](docs/images/thumbs/boxes.jpg)](docs/images/boxes.png)<br>Boxes | [![Cartridges](docs/images/thumbs/cartridges.jpg)](docs/images/cartridges.png)<br>Cartridges | [![Super](docs/images/thumbs/super.jpg)](docs/images/super.png)<br>Super |
| [![Details](docs/images/thumbs/details.jpg)](docs/images/details.png)<br>Details | [![Pastel](docs/images/thumbs/pastel.jpg)](docs/images/pastel.png)<br>Pastel | [![Cards](docs/images/thumbs/cards.jpg)](docs/images/cards.png)<br>Cards |
| [![Open folder](docs/images/thumbs/folder-open.jpg)](docs/images/folder-open.png)<br>Folders | [![Styles menu](docs/images/thumbs/styles-screen.jpg)](docs/images/styles-screen.png)<br>Styles | [![Joy-Con 2 pointer](docs/images/thumbs/pointer.jpg)](docs/images/pointer.png)<br>Joy-Con 2 Pointer |

---

## Quick Start

1. **Install kaiHEN (`20261201` or newer).** For Whole RomFS or loading games from a USB drive / PC, also extract the matching `kaihen-nx2-fork` zip attached to the [nx2-flow releases](https://github.com/Olmectron/nx2-flow/releases) (`/kaihen/bin/hen/main` and `/kaihen/bin/ro/main`).
2. **Install nx2-flow:** Unzip `nx2-flow-<version>.zip` to the root of your SD card (**exFAT** recommended for games over 4 GB).
3. **Add games:** Place `.nup`, `.nsp`, `.xci`, or unpacked game folders in `/nx2-flow/games/` (or send them over Wi-Fi via **Settings → Receive files from a computer**).
   - Unpacking `.nsp` or `.xci` files on the console requires your console's keys at `/switch/prod.keys`.
4. **Launch:** Hold **R** while opening an installed game to enter `hbmenu`, open **nx2-flow**, and press **A** on any game.

```text
/switch/nx2-flow/nx2-flow.nro    Menu app
/switch/nx2-flow/nx2-game.nro    Direct NUP loader
/nx2-flow/standin.nso            Service & SD-save module
/nx2-flow/games/                 Game files (.nup, .nsp, .xci, or folders)
/nx2-flow/covers/                Custom cover art (<title-id>.jpg)
/nx2-flow/styles/                Custom themes (style.json + layout.js)
/nx2-flow/<title-id>/            Per-game saves, mods, exefs_patches, and logs
```

---

## How Launching Works

By default, **nx2-flow** starts NUP files with its own **game loader**. Game folders, NSP and XCI files start through **kaiHEN LayeredFS**, which swaps an installed game's code and files with any game on your SD card.

- **Choosing a donor title:** Switch 1 games run in place of an installed Switch 1 game, native Switch 2 games run in place of an installed native Switch 2 game, and Switch 2 Editions can use either (64-bit Switch 1 or Switch 2 Edition). Press **Y** on a game to pick a specific title or leave it on *Automatic*.
  - *Tip:* *Automatic* prefers the game you held **R** on when compatible, so pick a separate donor title in **Y** to keep its folder unlocked when returning to the menu.
- **One-time unpack:** On first launch, `.nup`, `.nsp` (plus any matching update `.nsp` next to it), and `.xci` dumps are unpacked once into a LayeredFS folder, and the source archive is deleted afterward (multi-game `.xci` files are kept). `.nup` files can be run directly without unpacking via the game loader (**Y → Start**), which also preserves `.nup` DLC.
- **SD card saves:** By default, 64-bit games read and write saves directly in `/nx2-flow/<title-id>/` on your SD card via **Service stand-in**, leaving the donor game's saves untouched (if a game closes with an error on launch, set **Service stand-in** to *Off*). For 32-bit games, or when **Saves on the card** is set to *Off*, `nx2-flow` swaps saves with the donor and restores everything next time `nx2-flow` opens. Do not launch that donor game normally before reopening `nx2-flow`. Saves on the card have no journal as the console's have: a game closed in the middle of a save can leave it half written.
- **Mods & patches:** Place layered files in `/nx2-flow/<title-id>/mods/`, toggleable mod packs in `/nx2-flow/<title-id>/modsets/<name>/`, and `<build-id>.ips` / `.ips32` patches in `/nx2-flow/<title-id>/exefs_patches/`.
- **FAT32 cards:** Archives over 4 GB (`.nup`, `.nsp`, `.xci`) can be split into `<4 GB` numbered parts (`Game.nup.001`, `Game.nup.002`, etc., or sent via **Settings → Receive files from a computer** / the Companion App to split automatically). On FAT32, an unpacked `romfs.bin` of 4 GB or more is written as a folder of parts (requires kaiHEN `20261201+`; experimental).

---

## Features

- **25 built-in styles + custom themes:** Cycle layouts with **L / R** (coverflows, grids, 3D cartridges, console-style menus). Open **Settings → Style** and press **X** to export any built-in style to `/nx2-flow/styles/<id>-copy/`, edit `style.json` + `layout.js`, and press **Y** to reload, or install community styles from [`nx2-flow-styles`](https://github.com/Olmectron/nx2-flow-styles).
- **Gamepad, touch & Joy-Con 2 mouse:** Navigate with standard controls, touch gestures, or slide a Joy-Con 2 as a pointer.
- **Game card backup:** Dump your own physical game cards to `.xci` or directly to an unpacked LayeredFS folder.
- **USB drive & PC streaming (`0.7+`, highly experimental):** Play unpacked game folders directly from a [USB drive](docs/wiki/Games-from-a-USB-drive.md) or over LAN from a [PC](docs/wiki/Games-from-a-PC.md) via **Settings → Games from** (requires the release's `kaihen-nx2-fork` files; Ethernet recommended for PC, best suited to Switch 1 games). **Try it at your own risk:** it was tried on one console, with few games.
- **[Desktop Companion App](https://github.com/Olmectron/nx2-flow-companion/releases/latest):** Optional Windows/macOS/Linux app to batch-download SteamGridDB covers/icons, unpack games for LayeredFS, serve unpacked games over LAN (`0.6.0+`), repack `.nup` files with LZ4B compression, install shared styles, and send files over SD card, FTP, or Wi-Fi.

---

## This fork: games over a Switch 1 host

The game loader of this fork (`loader/`) runs a Switch 2 game's NUP inside a Switch 1 host title, Civ VII. The host is started holding R, on [this fork of kaiHEN](https://github.com/superzeldalink/kaihen/tree/nx2-over-civ7). A game there has about 6 GB instead of the roughly 9 GB a Switch 2 game expects, and only the services the host title may use. What the loader adds:

- **Start Switch 2 games with the game loader, not through LayeredFS.** Over Civ VII a Switch 2 game plays only when it starts with the game loader (`nx2-game.nro`, straight from its NUP file). This is the default for NUP files; if you changed it, set **Settings > Start games** back to *With the game loader* (or, for one game, **Y > Start**). If the menu asks **Unpack it for LayeredFS?**, press **B**: that start unpacks the NUP into a folder, deletes the NUP file afterwards, and the game won't play over Civ VII.
- **Switch 1 games (NSP, XCI) start through LayeredFS, in Civ VII's place.** Upstream never uses Civ VII as a donor; this fork does. One 64-bit game, Nidhogg 2, has been tried on a console. A 64-bit game's saves stay on the card and it is told to run in English unless you choose another language. Use the [kaiHEN fork's release](https://github.com/superzeldalink/kaihen/releases) of 2026-12-26 or later: with the one before, the console could lock when controllers were detached. See [Switch 1 games over Civ VII](docs/wiki/Compatibility-and-LayeredFS.md#switch-1-games-over-civ-vii).
- **Memory:** the game's code goes in the host's spare code pages (freed by kaiHEN's `.stub` files). The game is told how much memory it really has, and a game whose heaps don't fit gets a memory table. The tables are built from the game's own heap list and measurements on the console, with [nx2-over-civ7](https://github.com/superzeldalink/nx2-over-civ7)'s tools. The loader tries each table and takes it back by itself if the game stops starting.
- **Services the host lacks:** the loader stands in for the Switch 2 services Civ VII may not use, or passes them on to the Switch 1 ones it may: the microphone through `audin:u`, sound through `audout:u`/`audren:u`.
- **Switch 1 programs** (`compat`): the console's own Switch 1 support modules are loaded after the game, with workarounds for two GPU memory requests the console refuses there.
- **Heap balancing** can redistribute memory between eligible heaps after repeated allocation failures with `allocs` enabled. Bananza 3.2.0 can also try a measured 2060 MiB voxel heap on its second launch. See [Automatic changes](docs/wiki/Automatic-changes.md#redistributing-memory-between-heaps) for requirements and rollback.
- **In-game diagnostics** start hidden. Use Settings → In-game diagnostics to show them from the start of every game. Hold ZL and ZR and press both sticks on one controller for two seconds to toggle the display during play. The controller indicator shows the SDK vibration mode. It cannot measure motor strength.
- **Audio:** Switch 2 games control device tuning and applet balance by default, with loader gain at 100%. If you previously enabled [Volume boost](docs/wiki/Automatic-changes.md#volume-boost), choose **Advanced → Volume boost → Off** to return to 100%.
- **Settings → Texture reduction** controls the game loader at the next launch. **Auto** keeps existing game profiles and `texhalf` files. **On** reduces detail in eligible textures to save memory. **Off** disables reduction, including for OoT. In a game's **Advanced** options, choose **On** or **Off** to override the global setting. Press **X** there to inherit it again. This leaves the NUP untouched.
- **Ocarina of Time 1.1.1**: [update the 6962 MiB profile](docs/wiki/Automatic-changes.md#ocarina-of-time) for the Hyrule Market conversation fix. Keep the original NUP and leave **Texture reduction** on **Auto**.
- **Splatoon Raiders** needs a prepared game folder: a memory table for 8632 MiB, `texhalf` with `512 release two=512`, `lend` and `nofit`. [nx2-over-civ7](https://github.com/superzeldalink/nx2-over-civ7) makes them from your own dump. Without them the game is too short of memory to make its ink maps and draws the ground wrong. Keep the original NUP, and leave Texture reduction on **Auto** or **On** for this game.
- **Mario Kart World 1.8.0 and Nintendo Switch Sports Resort 1.1.0** need game folders prepared with [nx2-over-civ7](https://github.com/superzeldalink/nx2-over-civ7/releases/tag/2026-12-26). Leave **Texture reduction** on **Auto** or **On**. Grand Prix and Sports gameplay with HDR were tested on console. The Sports folder also allows multiplayer in table mode.
- **Movie audio:** if the host refuses `audsmx:u` with `1015`, the loader routes supported output streams through SDK AudioOut. The Sports profile selects this path explicitly.
- **Metroid Prime 4: Beyond – Nintendo Switch 2 Edition 1.1.0** starts a new game with the homebrew menu opened over a Switch game such as Civilization VII. The loader does this by itself. See [Automatic changes](docs/wiki/Automatic-changes.md#metroid-prime-4-beyond).
- **Mewgenics** needs a file `told` with `7900` in `/nx2-flow/04009b802881a000/`. Without it the game leaves about 2.4 GB unused and crashed with error 2168-0002.
- **Automatic HDR** applies to Switch 2 games that query HDR status through a compatible SDK. The loader requests HDR once when the display advertises support and both status checks report SDR. The game still receives the SDK's actual answer. To skip this request, create an empty `/nx2-flow/nohdr` file for all games or `/nx2-flow/<title id>/nohdr` for one game, then relaunch. Switch 1 compatibility mode is unaffected.
- **Per-game switches** in `/nx2-flow/<title id>/`, such as `texhalf` (smaller textures), `nowait` (logging never makes the game wait) and `mic` (the console's microphone). They're all listed in [Files in a game's folder](docs/wiki/Game-folder-files.md).
- **Diagnostics:** the game's heaps (`heaps.txt`), a thread recorder, the console's crash report of the last run (`report.txt`), and logs of service messages.

`loader/runtime/lazy.c` is an experiment that gives the game's heap memory only when it is first touched. The retail kernel ends a program at such a fault, so it is off unless a `lazy` file is in the game's folder.

**Console results.** Welcome Tour reported HDR active on a Switch 2 with system 23.0.1, kaiHEN 20261202.1 with this fork's changes and Civ VII as host. The tester also confirmed a visible HDR difference in Ocarina of Time and Tears of the Kingdom. The tester observed 120 Hz with HDR enabled. The loader requests HDR only. Games can request 120 Hz separately.

**GameShare** is unavailable with this host. The console denies the streaming service (`stpl:u`), and selecting local GameShare in Bananza can close the game.

---

## Documentation

Full guides and format references are in [`docs/wiki/`](docs/wiki/Home.md):

| Guide | Topics |
|---|---|
| [Installation](docs/wiki/Installation.md) | SD card setup, kaiHEN requirements, file layout |
| [Using the Menu](docs/wiki/Using-the-menu.md) | Controls, game options, save slots, Wi-Fi file transfer |
| [Compatibility & LayeredFS](docs/wiki/Compatibility-and-LayeredFS.md) | Donor selection, `standin.nso`, SD saves, troubleshooting logs |
| [Views & Folders](docs/wiki/Views-and-folders.md) & [Settings](docs/wiki/Settings.md) | Library filters, folders, renderer and audio options |
| [USB Drive](docs/wiki/Games-from-a-USB-drive.md) & [PC Streaming](docs/wiki/Games-from-a-PC.md) | Playing unpacked game folders directly from USB or over LAN (experimental) |
| [Game Card Backup](docs/wiki/Game-card-backup.md) & [Companion App](docs/wiki/Companion-app.md) | Dumping cartridges and using the desktop manager |
| [Styles](docs/wiki/Styles.md) · [layout.js](docs/wiki/Style-layout-js.md) · [Assets](docs/wiki/Style-files-guide.md) · [3D Models](docs/wiki/Style-models.md) | Creating custom themes, scripts, audio, and 3D models |
| [FAQ](docs/wiki/FAQ.md) & [Internal Layout](docs/layout.md) | Common questions, `.nup` [LZ4B compression](docs/nup-lz4b.md), and on-card internals |
| [Automatic changes](docs/wiki/Automatic-changes.md) & [Files in a game's folder](docs/wiki/Game-folder-files.md) | This fork: what the loader changes by itself, and the per-game switch files |

---

## Repository Structure & Licenses

| Path | Binary | Description | License |
|---|---|---|---|
| `menu/` | `nx2-flow.nro` | Main launcher UI, theme engine, unpacker, and Wi-Fi receiver (adapted from [toronja](https://github.com/Olmectron/toronja)) | GPL-2.0-or-later (QuickJS MIT) |
| `loader/` | `nx2-game.nro` | Direct `.nup` runtime loader (shared with [nx2-relink](https://github.com/Olmectron/nx2-relink)) | MIT (Zstd BSD) |
| `menu/standin.nso` | `standin.nso` | Service & SD-save stand-in module ([source](https://github.com/Olmectron/kaihen/tree/nx2-20261201/standin)) | GPL-2.0-only |

### Building

Requires `devkitPro` (`devkitA64`), `ounce-devkit` (`libounce`), and Python 3.10+. See [`menu/README.md`](menu/README.md) and [`loader/README.md`](loader/README.md) for component build steps.

### Contributing

Pull requests and bug reports are welcome. See [`docs/help-with-an-ai.md`](docs/help-with-an-ai.md) for a step-by-step reporting and PR guide:

- Include the game's title ID, donor/host used, docked vs. handheld mode, and relevant lines from `/nx2-flow/<title-id>/layered-log.txt`, `log.txt`, `crash.txt`, or `/nx2-flow/layered-restore.txt`.
- Keep PRs focused on a single change and note any impact on other games.
- **Never** include or link to copyrighted game files, keys, or console dumps.
