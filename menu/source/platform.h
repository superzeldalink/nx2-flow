// SPDX-License-Identifier: GPL-2.0-or-later

// What the menu asks of the machine it runs on: the console (main_switch.cpp) or a PC that
// renders previews (preview/main.cpp).

#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "diagnostics.h"

namespace Platform {

/// What kaiHEN says of its LayeredFS (lfs/lfs_run.h): whether games can be started through it, and why not.
struct LayeredSupport {
    bool answered{}; // kaiHEN answered.
    bool usable{};
    int protocol{};  // Its protocol's version (13 and later have LayeredFS).
    std::string why; // When not usable.
};
LayeredSupport LayeredFs();

/// What an earlier start through LayeredFS moved, put back. False, with `message`, when not all of it could be.
bool PutBackLayered(std::string& message);

/// A game to start through LayeredFS (lfs/lfs_run.h's LfsGame), with the card's paths as the C library takes them.
struct LayeredStart {
    std::string home, data, saves, mods, name;
    std::uint64_t title{};
    int kind{};
    int aspace{-1};         // a 32-bit game's address space; -1 not known
    std::uint64_t save{}, journal{};
    int mode{};             // 0 automatic, 1 the title the menu is opened over, 2 at random, 3 `chosen`
    std::uint64_t chosen{};
    bool self{true};
    bool warned{};
    bool bits_ok{};
    bool whole{};           // romfs.bin served as the whole RomFS (romfs.whole made beside it; deleted when not set)
    std::string self_saves; // in place of itself: a slot's folder to swap in; empty: the console's own saves
    std::uint64_t card_save{}; // the game's saves on the card, the largest user's of any slot (bytes)
    bool ngc{true};         // the name filter's stand-in (the folder's ngc-sdk.nso, nx2-layered's), when there is one
    bool standin{true};     // the service stand-in (sdmc:/nx2-flow/standin.nso), when it is on the card
    bool sdsaves{true};     // its saves read and written straight in its slot on the card (by that module), not swapped
    bool svc_ok{};          // told the title doesn't allow services the game uses, and goes on
    unsigned gpu_mb{};      // graphics memory (main.npdm's word 0x10) forced to this many MB; 0: the game's own
    std::string language;   // the language the game is told to run in; empty: what the console answers
    // (a game on a USB drive: its RomFS image there, "usb:/<path>", named so in the title's nx2.ini; and its exefs/ folder there,
    // copied into `home` before the start when its code isn't in it yet. Empty: a game of the card)
    std::string usb_image, usb_code;
    // (a game on a PC: usb_image and usb_code name its files in the folder the PC serves, and this is the PC, "address:port";
    // the title's nx2.ini then says image = net:/<path> and net_host. Empty: not a game of a PC)
    std::string net_host;
};

// ---- A USB drive (experimental: usb/). Only read, never written. One drive, its first FAT32 or exFAT partition.
struct UsbEntry {
    std::string name;
    bool folder{};
    std::uint64_t size{};
};
/// The drive opened and mounted, when it isn't yet. False, with `why`, when none can be read.
bool UsbOpen(std::string& why);
/// The drive let go: HEN opens it itself to read a game's RomFS.
void UsbClose();
// What was measured of the drive when it was opened: MB/s of 8 MiB read in a row (the fastest read form), MB/s of 64 KiB
// reads at places apart, and the bulk packet size of its link (512: USB 2.0; 1024: USB 3). Zeros with no drive open.
struct UsbSpeed {
    double row{}, apart{};
    unsigned packet{};
};
UsbSpeed UsbMeasured();
// The USB read form measured fastest when the drive was opened (4 KiB x 4 until then): for HEN, in nx2.ini.
void UsbReadForm(unsigned& urb_size, unsigned& urbs);
// True when a USB drive was put in or taken out since the last call (cheap: checked twice a second on the shelf). The
// caller lets go (UsbClose) and lists the drive again.
bool UsbChanged();
/// What a folder of the drive holds ("/" its root); empty when it isn't there.
std::vector<UsbEntry> UsbList(const std::string& path);
/// The size of an image of the drive, one file or a folder of parts 00, 01, ...; 0 when it isn't there.
std::uint64_t UsbImageSize(const std::string& path);
/// A file of the drive copied to the card (a path of the card), through a .tmp file renamed when whole. False, with `why`.
bool UsbCopy(const std::string& from, const std::string& to_card_path, std::string& why);
/// Whether the HEN on the card reads a RomFS image from a USB drive (the USB build of the nx2 fork of kaiHEN).
bool HenReadsUsb();

// ---- A PC that serves game folders on the local network (experimental: pc_switch.cpp). Only read. One connection.
/// The PC found by asking the network who serves games: `host` is then "address:port". False, with `why`, when none answers.
bool PcFind(std::string& host, std::string& why);
/// Connected to the PC at `host` ("address" or "address:port", a private address). False, with `why`.
bool PcOpen(const std::string& host, std::string& why);
void PcClose();
/// What a folder the PC serves holds ("/" its root); empty when it isn't there.
std::vector<UsbEntry> PcList(const std::string& path);
/// The size of an image on the PC, one file or a folder of parts; 0 when it isn't there.
std::uint64_t PcImageSize(const std::string& path);
/// A file of the PC copied to the card (a path of the card), through a .tmp file renamed when whole. False, with `why`.
bool PcCopy(const std::string& from, const std::string& to_card_path, std::string& why);
/// MB/s of 8 MiB of an image read as a game reads it (requests of 256 KiB); 0 when it couldn't be read.
double PcMeasure(const std::string& image);
/// Whether the console is on the network by Wi-Fi (`strength`: its bars, 0 to 3) and not by a cable.
bool PcWifi(unsigned& strength);
/// Whether the HEN on the card reads a RomFS image from a PC (the network build of the nx2 fork of kaiHEN).
bool HenReadsNet();

/// What a start would do, before it (lfs/lfs_run.h's LfsPreview). Nothing is moved.
struct LayeredPreview {
    bool ok{};              // false: no title to run it in place of (`why`)
    std::uint64_t donor{};
    std::string name;
    bool self{}, random{}, card_out{}, bits_unknown{};
    int bits{};             // the title's: 32, 64, or 0 not read
    std::string services;   // the services the game uses that the title doesn't allow; empty: none, or not known
    int small{};            // 1 the title's save is smaller than the game's; 2 the game's size isn't known
    int note{};             // the game's size: 0 from its control data, 1 from its saves on the card, 2 not known
    int standin_old{};  // The stand-in module on the card is an earlier one: 1 it is; 2 and this game isn't started with it.
    std::uint64_t save{}, journal{}, need{}, need_journal{};
    std::string why;
};
/// After it, EnlargeSave enlarges a save it found small.
LayeredPreview PreviewLayered(const LayeredStart& start);
/// 0: the title is starting, the menu is to end at once; 1: set up, it is to be started from HOME (`message`); 2: the title's
/// save is smaller than the game's (`message`; again with `warned` to go on); 3: a 32-bit game over a title whose kind can't be
/// read (`bits_ok`); 4: the title doesn't allow services the game uses (`svc_ok`); 5: the title has another game in its place,
/// left by an earlier start with no record of it (LeftInPlace says what is known of it); -1: not started (`message`).
int StartLayered(const LayeredStart& start, std::string& message);
/// The game the last start found left in the title's place (StartLayered's 5): the title's folder in kaiHEN's, the game's own
/// id when its main.npdm there tells it (else 0), and its folder (a path of the card) when the nx2.ini there names it.
struct LeftGame {
    bool found{};
    std::uint64_t folder{}, title{};
    std::string home;
};
LeftGame LeftInPlace();
/// Whether a folder (a path of the card) can take that game: it holds none of the parts the game has, or isn't there yet.
bool LeftFits(const std::string& card_path);
/// That game moved into the folder (made if need be), and the title's own mods back in their place. `message` says what was
/// done, or why not.
bool PutLeftBack(const std::string& card_path, std::string& message);
/// The save of the title the last start found too small (StartLayered's 2), made as large as the game asks, each copied to
/// the card first. False, with `message`, when not every one could be.
bool EnlargeSave(std::string& message);
/// The console's users: their ids as a save folder names them (32 hex digits), and their names.
std::vector<std::pair<std::string, std::string>> Users();
/// Ends the menu at once, after a start through LayeredFS (the system is starting the title).
[[noreturn]] void EndNow();

/// The titles a game of this kind can run in place of: id and name.
std::vector<std::pair<std::uint64_t, std::string>> DonorTitles(int kind, int aspace, std::uint64_t game, bool self);

/// Snapshot of the active host title (Program ID, memory, remote GPU memory, SysRes, applet mode).
Flow::HostInfo QueryHost();

/// The battery's charge, 0..100; -1 when it isn't known.
int Battery();

/// Whether the machine is on a network at all.
bool HasNetwork();

/// Fetches a URL into a file. False, with `error` in words when there is something to say,
/// when it couldn't (a 404 is no error to tell: the thing isn't there).
bool Download(const std::string& url, const std::string& to_file, std::string& error);

/// Makes the machine's sockets ready (the console's are a service to open). False when there are none.
bool StartNetwork();

/// The machine's address on the network it is on, as text; empty when it is on none.
std::string Address();

/// Keeps the console from going to sleep on its own while something long is under way.
void KeepAwake(bool on);

/// Asks the user for a line of text with the machine's own keyboard. False when nothing was
/// given: the user backed out, or there is no keyboard to show.
bool AskText(const std::string& what_for, const std::string& initial, std::string& out);

} // namespace Platform
