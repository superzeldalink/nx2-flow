# Settings

Open Settings with the gear button on the shelf: move the focus onto it with the D-pad and press **A** (or tap it, or click
it with the pointer).

![Settings](images/settings.png)

| Button | What it does |
|---|---|
| Up / Down | Move between rows. Seven show at a time; the rest scroll. |
| Left / Right | Change a row that has arrows. |
| **A** | Open a row that opens a screen, or do what it says. |
| **B** or **-** | Close Settings. The settings are saved. |

The help under the rows says what the focused row does. The bottom shows the host and the game loader's path. The game
loader's line is red, with "NOT THERE", when `/switch/nx2-flow/nx2-game.nro` is missing.

The settings are kept in `/nx2-flow/menu.cfg`.

## The rows

| Row | Choices | What it does |
|---|---|---|
| Games folder | A folder of the card | Where the games are. **A** opens the folder picker (below). Default: `/nx2-flow/games`. |
| Games from | SD card, USB drive, PC (network) | Where the games listed are, never two at once. **USB drive** and **PC (network)** are highly experimental (0.7.0) and need the nx2 fork's kaiHEN files on the card; without them they are passed over and the menu says why. See [Games from a USB drive](Games-from-a-USB-drive.md) and [Games from a PC](Games-from-a-PC.md). Styles can show a button for it (the `source` action; the Channels style has one). |
| USB drive speed, or PC speed | A | What the drive or the PC was measured at when its games were listed, and what games that is enough for. **A** measures again. |
| PC address | Found by itself, or typed | The PC that serves games. Left to itself, the console asks the network which PC is serving. **A** types an address (`auto` leaves it to itself again). |
| Start games | With the game loader, Through LayeredFS | How NUP files start. Default: with the game loader. Game folders, NSP and XCI files always start through LayeredFS. A game's options can say otherwise for one game. The help says whether this kaiHEN has LayeredFS. |
| Whole RomFS | On, Off | On (default): writes a mark that a fork of kaiHEN reads, to serve the game's `romfs.bin` as its whole RomFS. A large game (many thousands of files) can then start. Stock kaiHEN ignores it. A game's options can say otherwise for one game. |
| Style | The styles | Left and right: the next style (L and R on the shelf do the same). **A** opens the list of styles. See [Styles](Styles.md). |
| Covers | Shown, Hidden | Hidden: every game shows its own icon. |
| Cases | On, Off | Covers stand as cases with a side, or as flat pictures. |
| Theme | Dark, Light | The colours of the screens. |
| Download covers | A | Downloads covers from GameTDB for the games that `/nx2-flow/covers/ids.txt` has a code for. Needs internet access. The help shows how far it got. |
| Receive files from a computer | A | Opens the receiver. See [Using the menu](Using-the-menu.md#receiving-files-from-a-computer). |
| Most the receiver takes | No limit, 0.5 MB/s, 1 to 48 MB/s | Caps the receiver's speed. A card that slows down now and then is often quicker at a steady pace. |
| Look for games again | A | Reads the games folder again, from scratch. Use it after you copy games with the card out of the console. |
| Check for duplicates | A | Lists NUP, NSP and XCI files of games that are already unpacked to a game folder. See below. |
| Extraction | A | Every NUP, NSP and XCI file on the card: unpack it, cut it in parts or join its parts, delete it. See below. |
| Renderer | Automatic, GPU, Software | What draws the menu, from the next time it opens. See below. |
| Show frame rate | Off, On | Shows frames a second, and GPU or software, at the top right. |
| Endless shelf | On, Off | On: after the last game the first comes again, and the shelf goes round. Not in styles where that makes no sense (a pile). |
| Views and folders | A | Opens the views screen. See [Views and folders](Views-and-folders.md). |
| Back up a game card | A | Backs up the game card in the slot. See [Game card backup](Game-card-backup.md). |
| Sounds | Off, Low, Medium, High | The menu's sounds as you use it: moving, choosing, going back. A style may bring its own. Default: Medium. |
| Music | Off, Low, Medium, High | The music of the styles that have one (no built-in style has music). Default: Medium. |

On Sounds and Music, left and right change the level (**A** also steps through them). If the console's audio
output can't be used, the menu stays silent and the help of these rows says why. Styles' sounds and music are described
in [Styles](Styles.md#sounds-and-music).

![The lower rows of Settings](images/settings-more.png)

## Games folder picker

![The folder picker](images/picker.png)

1. In Settings, select **Games folder** and press **A**.
2. The picker shows the folders inside the one you are in, and how many games are there (top right).
3. **A** opens the selected folder. **B** goes up a folder (or closes the picker at the top).
4. **X** uses the folder you are in. The games are looked for again.

Folders inside the games folder are looked into too, three levels deep. nx2-layered's game folders in `/nx2/` are always
listed, whatever the games folder is.

## Renderer

| Choice | What it does |
|---|---|
| Automatic | The console's GPU: smoother, and more games on each side. If the GPU stopped the menu the last time (a hang or a crash), the menu draws in software from then on. |
| GPU | Always tries the GPU, even after a failure. Choosing it forgets the earlier failure. |
| Software | Never the GPU, as earlier versions. |

- The change takes effect the next time nx2-flow opens.
- The row says what draws the menu now: "(GPU now)" or "(software now)". The help says why the GPU isn't used, when it isn't.
- If the GPU can't start, the menu draws in software and says why in a note on the shelf.
- **Show frame rate** helps to compare the two.

## Check for duplicates

When a game is on the card twice (its game folder, and its NUP, NSP or XCI file), the shelf shows it once. The file takes room
that LayeredFS doesn't need.

1. Select **Check for duplicates** and press **A**. The row's value says how many files and how much room.
2. The list shows each file, its size, and the folder it is unpacked in.
3. **A** marks or unmarks a file. **Y** marks them all (or none).
4. **X** deletes the marked files. It asks twice. The second answer is **X** only, so two presses of A can't delete.
5. **B** goes back.

The games stay, unpacked, with their saves and settings. Without its NUP file a game can't start with the game loader any
more.

> [!NOTE]
> The list is made from the games of the view in use. To see them all, use a view that shows all games (see
> [Views and folders](Views-and-folders.md)).

## Extraction

Every NUP, NSP and game card (XCI) file on the card, whether it is unpacked for LayeredFS yet, and whether it is in parts. A
style's button can open it too (action `extraction`). The top right says the card's kind (exFAT or FAT32) and its free room.

![The extraction screen](images/23b-extraction.png)

- **The first row** says what happens to a file once its game is unpacked: **Delete the file** (default: it keeps room) or
  **Keep the file** (a NUP can then still start with the game loader). A game card's dump of several games is always kept.
- **The second row** says how a game's files (`romfs.bin`) are written when it is unpacked: **In parts when the card needs it**
  (default: on a FAT32 card, an image of 4 GB or more becomes `romfs.bin/00`, `01`... of 4 GB each) or **Always in parts**. kaiHEN
  20261201 and later reads the parts as one image. Not tried on a FAT32 card yet.
- **A** unpacks the selected file into a game folder, as a start through LayeredFS would ask to (NSP and XCI need your keys).
  The question before a start of a game that isn't unpacked is still there.
- **X** cuts a file of more than 4 GB into parts (`Game.nup.001`, `.002`... of 4 GB at most), or joins a file's parts into one.
  - It's done in place: the card only needs room for one part besides the file.
  - It can't be stopped half way. If the console is turned off during it, nx2-flow finishes it the next time it opens; nothing
    of the game is lost.
  - Joining a file of 4 GB or more needs an exFAT card.
- **Y** deletes the file (it asks twice; the second answer is **X**). Its saves and settings stay.

**Files in parts.** nx2-flow and its game loader read a NUP in parts. nx2-flow also reads an NSP or XCI in parts named
`Game.nsp.001`, `Game.nsp.002`... (or `.part1`, `.part2`...): they are listed as one game and unpacked as one file. The
receiver writes a file of 4 GB or more in such parts on a FAT32 card.

## Download covers

1. Put lines of `<title id>=<GameTDB code>` in `/nx2-flow/covers/ids.txt`, one per game.
2. Connect the console to the internet.
3. Select **Download covers** and press **A**.
4. The help under the row shows the progress, then how many were downloaded and how many weren't found.

The whole wrap is tried first, then the front. They are saved in `/nx2-flow/covers/full/` and `/nx2-flow/covers/`. A game
that already has a cover is skipped. Only the games of the view in use are looked at.

## menu.cfg

Most settings are written for you: for example `sounds=` and `music=` (`off`, `low`, `medium` or `high`). A few can only
be set by hand in `/nx2-flow/menu.cfg`:

| Key | What it does |
|---|---|
| `transfer_block_kb` | The receiver's write to the card, in KB (64 to 4096; 1024 when absent). |
| `transfer_queue` | How many blocks may wait for the card (2 to 64; 8 when absent). |
| `transfer_rcvbuf_kb` | The network buffer, in KB (64 to 2048; 256 when absent). |
| `split` | MB: a received file larger than this is written in parts of this size. |
| `unpack_keep` | `on`: a NUP, NSP or XCI file is kept once its game is unpacked (the extraction screen's first row sets it). |
| `romfs_parts` | `always`: a game folder's `romfs.bin` is always written in parts; `auto` (default): only when the card needs it. |

The menu also writes `/nx2-flow/cache/card.txt` (`fs=exfat` or `fat32`, `size=`, `free=`, `by=`) for the companion program,
and the receiver's PING says ` fs=exfat` or ` fs=fat32` after its version.

`docs/layout.md` in the repository lists every key.

## Games from a USB drive or a PC (highly experimental)

![Settings: Games from](images/games-from-sd.png)

**Games from**, the second row, says where the games listed are: the SD card, a USB drive, or a PC on the same network
that serves them with the companion. Games from a drive or a PC are read from there as they run. Both are new in 0.7.0, a
pre-release, **highly experimental and at your own risk**, and both need the nx2 fork's kaiHEN files on the card
(`/kaihen/bin/hen/main` and `/kaihen/bin/ro/main`, in a zip with the release). Without them only **SD card** can be chosen,
and the menu says why; a choice kept from before falls back to the SD card.

- [Games from a USB drive](Games-from-a-USB-drive.md): the drive, the game folders on it, the speed it needs.
- [Games from a PC](Games-from-a-PC.md): the companion's Serve games page, a cable or Wi-Fi, the speeds measured.
