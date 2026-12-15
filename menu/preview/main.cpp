// SPDX-License-Identifier: GPL-2.0-or-later

// Renders the menu on a PC, to pictures. The menu draws on a plain canvas and is told what was
// pressed (source/app.h), so what comes out here is what the console shows: handy when nobody
// is in front of one. After toronja's tools/ui-preview.
//
//   make preview                       (from menu/: builds this and a pretend card, and runs it)
//   ./preview <card folder> <output folder>
//
// Output: one binary PPM per scene (tools/ppm_to_png.py makes PNGs of them).
//
// The receiver of files from a computer is a stand-in here: it says what the scene needs it to
// say, and opens no port on the PC. The receiver itself runs on a PC too, for trying it against
// a sender: transfer_test.cpp.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "app.h"
#include "platform.h"
#include "transfer.h"

namespace {
std::string g_address = "192.168.0.50";
std::string g_typed; // What the keyboard "gives"; empty: no name given.
Transfer::State g_transfer;
Flow::HostInfo g_host = [] {
    Flow::HostInfo info;
    info.available = true;
    info.program_id = 0x0400F00000001000ull;
    info.total_memory = 9120ull << 20;
    info.remote_gpu_memory = 192ull << 20;
    info.has_remote_gpu = true;
    info.sysres_memory = 64ull << 20;
    info.has_sysres = true;
    return info;
}();
} // namespace

namespace Platform {
Flow::HostInfo QueryHost() {
    return g_host;
}
bool HasNetwork() {
    return false;
}
bool Download(const std::string&, const std::string&, std::string&) {
    return false;
}
bool StartNetwork() {
    return true;
}
std::string Address() {
    return g_address;
}
void KeepAwake(bool) {}
int Battery() {
    return 76;
}
bool AskText(const std::string&, const std::string&, std::string& out) {
    out = g_typed;
    return !g_typed.empty();
}
// (kaiHEN's LayeredFS is the console's: here it says it has it, and starts nothing)
LayeredSupport LayeredFs() {
    LayeredSupport s;
    s.answered = s.usable = true;
    s.protocol = 13;
    return s;
}
bool PutBackLayered(std::string&) {
    return true;
}
int StartLayered(const LayeredStart&, std::string& message) {
    message = "Not on a PC.";
    return -1;
}
LayeredPreview PreviewLayered(const LayeredStart&) {
    LayeredPreview p;
    p.ok = true;
    p.donor = 0x0100000000010000ull;
    p.name = "Sample Donor Title";
    p.small = 1;
    p.save = 512 << 10, p.journal = 512 << 10, p.need = 4 << 20, p.need_journal = 2 << 20;
    return p;
}
LeftGame LeftInPlace() {
    return {};
}
bool LeftFits(const std::string&) {
    return false;
}
bool PutLeftBack(const std::string&, std::string& message) {
    message = "Not on a PC.";
    return false;
}
bool EnlargeSave(std::string& message) {
    message = "Not on a PC.";
    return false;
}
std::vector<std::pair<std::string, std::string>> Users() {
    return {{"0123456789abcdef0123456789abcdef", "Player"}};
}
void EndNow() {
    std::exit(0);
}
// (no USB drive on a PC, and no console's network: pretend ones when the pictures of them are made, with game folders of
// games that don't exist)
bool g_pretend_drive = false, g_pretend_pc = false, g_pretend_wifi = false;
bool g_pretend_stock = false; // (a card whose kaiHEN reads games from the SD card only)
const char* const kPretendGames[] = {"Lantern Harbor", "Paper Comet", "Quiet Tides"};
std::vector<UsbEntry> PretendList(const std::string& path) {
    std::vector<UsbEntry> out;
    if (path == "/") {
        for (const char* name : kPretendGames) {
            out.push_back({name, true, 0});
        }
    } else if (path.find('/', 1) == std::string::npos) {
        out = {{"exefs", true, 0}, {"info.txt", false, 96}, {"romfs.bin", false, 1800ull << 20}};
    }
    return out;
}
/// (of a pretend game's files only its info.txt is made: its name on the shelf)
bool PretendCopy(const std::string& from, const std::string& to_card_path) {
    if (from.size() < 9 || from.compare(from.size() - 9, 9, "/info.txt") != 0) {
        return false;
    }
    const std::string title = from.substr(1, from.size() - 10);
    std::FILE* f = std::fopen(Flow::OnCard(to_card_path).c_str(), "wb");
    if (!f) {
        return false;
    }
    std::fprintf(f, "title_id=0100aabb%08x\nkind=1\ntitle=%s\npublisher=Driftwood Works\nversion=1.0.0\n",
                 static_cast<unsigned>(std::hash<std::string>{}(title) & 0xfffff000u), title.c_str());
    std::fclose(f);
    return true;
}
bool UsbOpen(std::string& why) {
    why = g_pretend_drive ? "" : "no USB drive on a PC";
    return g_pretend_drive;
}
void UsbClose() {}
UsbSpeed UsbMeasured() {
    return g_pretend_drive ? UsbSpeed{38.0, 21.0, 1024} : UsbSpeed{};
}
bool UsbChanged() {
    return false;
}
std::vector<UsbEntry> UsbList(const std::string& path) {
    return g_pretend_drive ? PretendList(path) : std::vector<UsbEntry>{};
}
std::uint64_t UsbImageSize(const std::string&) {
    return g_pretend_drive ? 1800ull << 20 : 0;
}
bool UsbCopy(const std::string& from, const std::string& to, std::string& why) {
    why = "no USB drive on a PC";
    return g_pretend_drive && PretendCopy(from, to);
}
bool HenReadsUsb() {
    return !g_pretend_stock;
}
// (no console's network on a PC)
bool PcFind(std::string& host, std::string& why) {
    why = g_pretend_pc ? "" : "not on a console";
    host = g_pretend_pc ? "192.168.0.67:28380" : "";
    return g_pretend_pc;
}
bool PcOpen(const std::string&, std::string& why) {
    why = g_pretend_pc ? "" : "not on a console";
    return g_pretend_pc;
}
void PcClose() {}
std::vector<UsbEntry> PcList(const std::string& path) {
    return g_pretend_pc ? PretendList(path) : std::vector<UsbEntry>{};
}
std::uint64_t PcImageSize(const std::string&) {
    return g_pretend_pc ? 1800ull << 20 : 0;
}
bool PcCopy(const std::string& from, const std::string& to, std::string& why) {
    why = "not on a console";
    return g_pretend_pc && PretendCopy(from, to);
}
double PcMeasure(const std::string&) {
    return g_pretend_pc ? (g_pretend_wifi ? 14.0 : 58.0) : 0;
}
bool PcWifi(unsigned& strength) {
    strength = 2;
    return g_pretend_wifi;
}
bool HenReadsNet() {
    return !g_pretend_stock;
}
std::vector<std::pair<std::uint64_t, std::string>> DonorTitles(int, int, std::uint64_t, bool) {
    return {{0x0400F00000001000ull, "A native title"}};
}
} // namespace Platform

// (unpacking is the console's too: zstd and its AES)
namespace Extract {
bool StartNup(const std::vector<Nup::Part>&, const std::string&, std::string& error) {
    error = "not on a PC";
    return false;
}
bool StartNsp(const std::string&, const std::string&, const std::string&, const std::string&, std::uint64_t, std::string& error) {
    error = "not on a PC";
    return false;
}
bool Games(const std::string&, const std::string&, std::vector<Title>&, std::string& error) {
    error = "not on a PC";
    return false;
}
Progress Look() {
    return {};
}
bool CardLook(CardFacts&, std::string& error) {
    error = "there is no game card slot on a PC";
    return false;
}
bool StartXci(const std::string&, std::string& error) {
    error = "not on a PC";
    return false;
}
void CardDone() {}
void SetRomfsAlwaysInParts(bool) {}
void Cancel() {}
void Clear() {}
std::uint64_t FreeSpace(const std::string&) {
    return 64ull << 30;
}
bool NupSize(const std::vector<Nup::Part>& parts, std::uint64_t& size, std::string&) {
    size = 0;
    for (const Nup::Part& p : parts) {
        size += p.size;
    }
    return true;
}
} // namespace Extract

namespace Transfer {
void SetCardKind(const std::string&) {}
void Start(const Tuning& tuning) {
    g_transfer.running = g_transfer.listening = true;
    g_transfer.queue_size = tuning.queue;
    g_transfer.lines = {"Listening on port 28302"};
}
void Stop() {
    g_transfer.running = g_transfer.listening = g_transfer.connected = g_transfer.busy = false;
}
State Look() {
    return g_transfer;
}
} // namespace Transfer

namespace {

using namespace SwitchFrontend::Ui;

void Save(Canvas& c, const std::string& dir, const char* name) {
    const std::string path = dir + "/" + name + ".ppm";
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) {
        std::printf("can't write %s\n", path.c_str());
        return;
    }
    std::fprintf(f, "P6\n%d %d\n255\n", c.Width(), c.Height());
    const u32* px = c.Data();
    for (int i = 0; i < c.Width() * c.Height(); ++i) {
        const unsigned char rgb[3] = {static_cast<unsigned char>(px[i] & 0xFF), static_cast<unsigned char>((px[i] >> 8) & 0xFF),
                                      static_cast<unsigned char>((px[i] >> 16) & 0xFF)};
        std::fwrite(rgb, 1, 3, f);
    }
    std::fclose(f);
    std::printf("%s\n", path.c_str());
}

struct Run {
    Flow::App app;
    Canvas canvas;
    std::string out;
    Flow::Request last;

    /// A press, then time for what it set moving to come to rest (and for covers to be decoded).
    void Press(Flow::Input in, int frames = 90) {
        last = app.Update(in, 1.0f / 60);
        app.Draw(canvas);
        for (int k = 1; k < frames; ++k) {
            app.Update({}, 1.0f / 60);
            app.Draw(canvas);
        }
    }

    /// A few of the same press.
    void Press(Flow::Input in, int times, int frames) {
        for (int k = 0; k < times; ++k) {
            Press(in, frames);
        }
    }

    /// Time alone: for a note to go.
    void Wait() {
        Press({}, 400);
    }

    /// A button's work chosen on the shelf (as moving onto it and pressing A).
    void Act(const char* action, int frames = 90) {
        last = app.Act(action);
        Press({}, frames);
    }

    /// Moves the active menu cursor to the row with the given label (or label prefix).
    void ToRow(const char* label, int frames = 15) {
        if (!app.SelectRow(label)) {
            std::fprintf(stderr, "preview: row not found: \"%s\"\n", label);
            std::exit(1);
        }
        Press({}, frames);
    }

    void Shot(const char* name) {
        app.Draw(canvas);
        Save(canvas, out, name);
    }
    /// The screen of a long piece of work, as the console shows it while a start is put in place.
    void ProgressShot(const char* name) {
        app.DrawProgress(canvas, "Starting game...",
                         "Copying save data from sdmc:/nx2-flow/0100aabb00001000/save-lfs (user 1 of 2)", 214, 1.3f);
        Save(canvas, out, name);
    }
};

Flow::Input Key(char which) {
    Flow::Input in;
    switch (which) {
    case 'a': in.a = true; break;
    case 'b': in.b = true; break;
    case 'x': in.x = true; break;
    case 'y': in.y = true; break;
    case 'l': in.l = true; break;
    case 'r': in.r = true; break;
    case 'z': in.zl = true; break;
    case 'Z': in.zr = true; break;
    case 'S': in.lstick = true; break;
    case '+': in.plus = true; break;
    case '-': in.minus = true; break;
    case 'U': in.up = true; break;
    case 'D': in.down = true; break;
    case 'L': in.left = true; break;
    case 'R': in.right = true; break;
    default: break;
    }
    return in;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::printf("preview <card folder> <output folder>\n");
        return 1;
    }
    Flow::SetCardRoot(argv[1]);
    Run run;
    run.out = argv[2];
    run.app.Start();
    run.Press({}, 240);
    run.Press(Key('R'), 2, 90);
    run.Shot("01-shelf");
    // the screen before a start through LayeredFS (ZR), with what it says of the title's save; B back to the shelf
    run.Act("start_settings", 30);
    run.Shot("01b-start-settings");
    run.Press(Key('b'), 30);
    // the endless shelf: left past the first game, the last ones come on that side; then back
    run.Press(Key('L'), 4, 30);
    run.Press({}, 60);
    run.Shot("01c-endless-left");
    run.Press(Key('R'), 4, 30);
    run.Press({}, 60);
    run.Act("flip");
    run.Shot("02-flipped");
    run.Act("flip");
    // every way the games can stand
    for (int k = 1; k < static_cast<int>(ShelfStyle::Count); ++k) {
        run.Press(Key('r'), 400); // (long enough for the note that names it to go)
        char name[64];
        std::snprintf(name, sizeof name, "03-style-%d", k);
        run.Shot(name);
    }
    run.app.UseStyleNamed("coverflow");
    run.Wait();

    // a game's options: the second game of the pretend card has two sets of mods and three slots of saved data
    run.Act("select:0400f00000001000", 90);
    run.Shot("04-shelf-slot-in-use");
    run.Act("options");
    run.Shot("05-options");
    run.ToRow("Mods", 10);
    run.Press(Key('a'));
    run.ToRow("Mod set", 10);
    run.Press(Key('R'));
    run.Shot("06-options-changed");

    // its slots of saved data
    run.ToRow("Saved data", 10);
    run.Shot("07-options-saved-data");
    run.Press(Key('a'));
    run.Shot("08-slots");
    run.ToRow("New empty slot", 20);
    g_typed = "Hard mode / try 2"; // (the slash can't be in a folder's name: it is left out)
    run.Press(Key('a'), 30);
    run.Shot("09-slots-new-named");
    run.Wait();
    run.ToRow("Duplicate", 20);
    g_typed.clear();            // no name comes back from the keyboard
    run.Press(Key('a'), 30);
    run.Shot("10-slots-no-name-given");
    run.Press(Key('a'), 1); // yes: one frame, the one that says it is copying
    run.Shot("11-slots-copying");
    run.Press({}, 30);
    run.Shot("12-slots-copied");
    run.Wait();
    run.Press(Key('x'), 30);
    run.Shot("13-slots-delete-question");
    run.Press(Key('a'), 30);
    run.Shot("14-slots-deleted");
    run.Wait();
    run.ToRow("default", 20);
    run.Press(Key('x'), 30);
    run.Shot("15-slots-default-stays");
    run.Wait();
    run.ToRow("Hard mode try 2", 20);
    run.Press(Key('a'), 30); // another slot is put in use
    run.Shot("16-slots-picked");
    run.Wait();
    run.Press(Key('b'));

    // the advanced options, behind their warning
    run.ToRow("Advanced", 10);
    run.Press(Key('a'), 30);
    run.Shot("17-advanced-warning");
    run.Press(Key('a'));
    run.Shot("18-advanced");
    run.ToRow("Reported RAM", 10);
    run.Press(Key('L'), 6, 10); // memory: from automatic down from the top
    run.ToRow("Loader memory reserve", 10);
    run.Press(Key('R'), 9, 10); // room: from automatic up from the bottom
    run.Shot("19-advanced-set");
    run.Press(Key('b'));
    run.Shot("20-options-advanced-set");
    run.ToRow("Start", 10); // set to Game loader so launch hands over the NUP
    run.Press(Key('R'), 2, 10);
    run.Press(Key('b'));
    // what starting the game would hand over
    run.Press(Key('a'), 1);
    std::printf("launch: kind %d, nup \"%s\", room \"%s\"\n", static_cast<int>(run.last.kind), run.last.nup.c_str(), run.last.room.c_str());
    // and back to automatic, with X
    run.Act("options");
    run.ToRow("Advanced", 10);
    run.Press(Key('a'), 30);
    run.Press(Key('a'));
    run.ToRow("Reported RAM", 10);
    run.Press(Key('x'), 30);
    run.Shot("21-advanced-reset");
    run.ToRow("Loader memory reserve", 10);
    run.Press(Key('x'), 30);
    run.Wait();
    run.Press(Key('b'));
    run.Press(Key('b'));
    run.Press(Key('a'), 1);
    std::printf("launch: kind %d, nup \"%s\", room \"%s\"\n", static_cast<int>(run.last.kind), run.last.nup.c_str(), run.last.room.c_str());

    // the file that isn't a container
    run.Press(Key('R'), 2, 60);
    run.Press(Key('a'), 30);
    run.Shot("22-not-a-container");
    run.Press(Key('R'), 4, 60);
    run.Shot("23-no-cover");
    run.Wait();

    // the extraction screen: the NUP, NSP and game card files; an NSP in parts, its joining asked; back to the shelf
    run.Act("extraction", 30);
    run.Shot("23b-extraction");
    run.Press(Key('D'), 2, 20);
    run.Shot("23c-extraction-file");
    for (int k = 0; k < 2; ++k) { // (down to the NSP in parts)
        run.Press(Key('D'), 10);
    }
    run.Shot("23d-extraction-parts");
    run.Press(Key('x'), 30);
    run.Shot("23e-extraction-join-question");
    run.Press(Key('b'), 30);
    run.Press(Key('b'), 30);

    // the menu's own settings, and the folder picker
    run.Act("settings");
    run.Shot("24-settings");
    run.ToRow("Download covers", 20);
    run.Press(Key('a'), 30);
    run.Shot("25-settings-download");
    run.Wait();
    run.ToRow("Transfer speed limit", 20);
    run.Press(Key('R'), 4, 20);
    run.Shot("26-settings-receiver-pace");
    run.Press(Key('L'), 4, 20);
    run.ToRow("Games folder", 20);
    run.Press(Key('a'));
    run.Shot("27-picker");
    run.Press(Key('b'));
    run.Shot("28-picker-up");
    run.Press(Key('b'));
    run.Shot("29-picker-root");
    run.Press(Key('b'));

    // files from a computer
    run.ToRow("Receive files from a computer", 20);
    run.Press(Key('a'), 30);
    run.Shot("35-transfer-waiting");
    g_transfer.connected = g_transfer.busy = true;
    g_transfer.current = "Receiving /nx2-flow/games/Pretend Game Seven [0400F00000071000].nup";
    g_transfer.total = 6200ull << 20;
    g_transfer.queue_now = 1;
    g_transfer.files = 2;
    g_transfer.bytes = 181ull << 20;
    g_transfer.lines.push_back("192.168.0.20 connected");
    g_transfer.lines.push_back("PUT /nx2-flow/covers/ids.txt: 212 B (0.1 MB/s)");
    g_transfer.lines.push_back("PUT /nx2-flow/games/Another Pretend Game.nup: 180.6 MiB in 6.9 s (26.2 MB/s)");
    for (int k = 1; k <= 40; ++k) { // (some seconds of a steady pace, for the figure to settle)
        g_transfer.done = static_cast<std::uint64_t>(k) * (27ull << 20) / 4 + (2600ull << 20);
        run.Press({}, 15);
    }
    run.Shot("36-transfer-receiving");
    run.Press(Key('b'), 30);
    run.Shot("37-transfer-leave-question");
    run.Press(Key('b'), 30);
    g_transfer.busy = false;
    g_transfer.connected = false;
    g_transfer.files = 3;
    g_transfer.bytes = 6381ull << 20;
    g_transfer.lines.push_back("PUT /nx2-flow/games/Pretend Game Seven [0400F00000071000].nup: 6200.0 MiB in 238.4 s (26.0 MB/s)");
    g_address.clear();
    run.Press({}, 200);
    run.Shot("38-transfer-no-network");
    g_address = "192.168.0.50";
    g_transfer.files = 0;
    run.Press(Key('b'));
    run.Wait();

    // the light theme
    run.app.UseStyleNamed("showroom");
    run.ToRow("Theme", 20);
    run.Press(Key('R'));
    run.Shot("39-settings-light");
    run.Press(Key('b'));
    run.Press(Key('L'), 8, 30);
    run.Press(Key('R'), 90);
    run.Shot("40-shelf-light");
    run.Act("options");
    run.Shot("41-options-light");
    run.ToRow("Saved data", 10);
    run.Press(Key('a'));
    run.Shot("42-slots-light");
    run.Press(Key('b'));
    run.ToRow("Advanced", 10);
    run.Press(Key('a'), 30);
    run.Shot("43-advanced-warning-light");
    run.Press(Key('b'));
    run.Press(Key('b'));
    run.Act("transfer");
    run.Shot("44-transfer-light");
    run.Press(Key('b'));
    // restore dark theme in menu.cfg before subsequent runs
    run.Act("settings");
    run.ToRow("Theme", 10);
    run.Press(Key('L'));
    run.Press(Key('b'));

    // a card with no games
    Flow::SetCardRoot(std::string{argv[1]} + "/empty");
    Run none;
    none.out = argv[2];
    none.app.Start();
    none.Press({}, 30);
    none.Shot("45-no-games");

    // in-app crash report viewer + Switch 1 host warning on the Game Sheet
    Flow::SetCardRoot(argv[1]);
    g_host.program_id = 0x0100AABB00001000ull;
    g_host.total_memory = 6900ull << 20;
    g_host.remote_gpu_memory = 96ull << 20;
    g_host.sysres_memory = 0;
    Run diag;
    diag.out = argv[2];
    diag.app.Start();
    diag.Press({}, 120);
    diag.Act("select:0400f00000001000", 60); // Lantern Harbor (has crash.txt and log.txt)
    diag.Act("options");
    diag.Shot("46-sheet-host-warning");
    diag.ToRow("View crash log", 10);
    diag.Press(Key('a'), 30);
    diag.Shot("47-crash-viewer");
    diag.Press(Key('x'), 30); // switch to log.txt
    diag.Shot("48-log-viewer");
    // restore Switch 2 host for remaining runs
    g_host.program_id = 0x0400F00000001000ull;
    g_host.total_memory = 9120ull << 20;
    g_host.remote_gpu_memory = 192ull << 20;
    g_host.sysres_memory = 64ull << 20;

    // container health check: healthy game (via X on the game sheet)
    Flow::SetCardRoot(argv[1]);
    run.Act("options");
    run.Press(Key('x'), 30);
    run.Shot("46-health-ok");
    run.Press(Key('b'));
    run.Press(Key('b'));

    // container health check: oversized zstd warning + pre-launch confirmation dialog
    const std::string warn_card = std::string{argv[1]} + "/health_warn";
    std::error_code ec;
    std::filesystem::create_directories(warn_card + "/nx2-flow/games", ec);
    std::filesystem::create_directories(warn_card + "/switch/nx2-flow", ec);
    Flow::SetCardRoot(warn_card);
    if (std::FILE* f = std::fopen(Flow::OnCard("/switch/nx2-flow/nx2-game.nro").c_str(), "wb")) {
        std::fputs("preview stub\n", f);
        std::fclose(f);
    }
    if (std::FILE* f = std::fopen(Flow::OnCard("/nx2-flow/menu.cfg").c_str(), "wb")) {
        std::fputs("start\tloader\n", f);
        std::fclose(f);
    }
    // Minimal NUP with a 320 MiB Zstandard entry ("Data/World.pack") to preview the warning UI.
    {
        auto wr32 = [](std::vector<unsigned char>& b, std::size_t o, std::uint32_t v) {
            for (int i = 0; i < 4; ++i) b[o + i] = static_cast<unsigned char>((v >> (8 * i)) & 0xFF);
        };
        auto wr64 = [](std::vector<unsigned char>& b, std::size_t o, std::uint64_t v) {
            for (int i = 0; i < 8; ++i) b[o + i] = static_cast<unsigned char>((v >> (8 * i)) & 0xFF);
        };
        const std::string fname = "Data/World.pack";
        const std::string title = "Big Pack Adventure";
        const std::string pub = "Preview Studio";
        const std::string ver = "1.0.0";
        std::vector<unsigned char> meta;
        auto add_fact = [&](std::uint16_t k, const std::string& v) {
            const std::size_t at = meta.size();
            meta.resize(at + 8 + v.size(), 0);
            meta[at] = static_cast<unsigned char>(k & 0xFF);
            meta[at + 1] = static_cast<unsigned char>(k >> 8);
            wr32(meta, at + 4, static_cast<std::uint32_t>(v.size()));
            std::memcpy(meta.data() + at + 8, v.data(), v.size());
        };
        add_fact(1, std::string{"META"} + std::string(0x7C, '\0'));
        add_fact(4, ver);
        add_fact(5, title);
        add_fact(6, pub);

        const std::uint64_t pool_at = 0x30 + 0x40 + 0x18 + 0x50;
        const std::uint64_t toc_size = pool_at + fname.size();
        const std::uint64_t meta_at = 0x80 + toc_size;
        const std::uint64_t file_at = meta_at + meta.size();
        const std::uint64_t kept = 4096;
        std::vector<unsigned char> nup(static_cast<std::size_t>(file_at + kept), 0);
        std::memcpy(nup.data(), "NUP\x01", 4);
        wr64(nup, 0x08, 0x80);
        wr64(nup, 0x10, toc_size);
        wr64(nup, 0x38, file_at + kept);
        wr32(nup, 0x48, 1);
        std::memcpy(nup.data() + 0x80, "TOC\x01", 4);
        wr32(nup, 0x80 + 0x04, 1);
        wr64(nup, 0x80 + 0x08, 1);
        wr64(nup, 0x80 + 0x10, 1);
        wr64(nup, 0x80 + 0x18, pool_at);
        wr64(nup, 0x80 + 0x20, fname.size());
        const std::size_t pkg = 0x80 + 0x30;
        wr64(nup, pkg + 0x00, 0x0400F00000009000ull);
        wr32(nup, pkg + 0x0C, 0);
        wr64(nup, pkg + 0x20, meta_at);
        wr32(nup, pkg + 0x28, static_cast<std::uint32_t>(meta.size()));
        const std::size_t fe = 0x80 + 0x30 + 0x40 + 0x18;
        wr32(nup, fe + 0x00, 0);
        wr32(nup, fe + 0x04, static_cast<std::uint32_t>(fname.size()));
        wr64(nup, fe + 0x08, 320ull << 20);
        wr64(nup, fe + 0x10, file_at);
        wr64(nup, fe + 0x18, kept);
        nup[fe + 0x40] = 1; // zstd
        std::memcpy(nup.data() + 0x80 + pool_at, fname.data(), fname.size());
        std::memcpy(nup.data() + meta_at, meta.data(), meta.size());
        if (std::FILE* f = std::fopen(Flow::OnCard("/nx2-flow/games/Big Pack Adventure.nup").c_str(), "wb")) {
            std::fwrite(nup.data(), 1, nup.size(), f);
            std::fclose(f);
        }
    }
    Run warn;
    warn.out = argv[2];
    warn.app.Start();
    warn.Press({}, 30);
    warn.Act("options");
    warn.Press(Key('x'), 30);
    warn.Shot("47-health-zstd-warning");
    warn.Press(Key('b'));
    warn.Press(Key('b'));
    warn.Press(Key('a'), 30);
    warn.Shot("48-launch-warning");

    // every style drawn by its layout.js (as on the GPU), and the list of styles
    Run scripts;
    scripts.out = argv[2];
    Flow::SetCardRoot(argv[1]);
    scripts.app.ForceScriptLayouts(true);
    scripts.app.Start();
    scripts.Press({}, 60);
    scripts.Press(Key('R'), 2, 90);
    for (int k = 0; k < 25; ++k) {
        char name[64];
        std::snprintf(name, sizeof name, "50-script-%02d", k);
        scripts.Press({}, 400);
        scripts.Shot(name);
        scripts.Press(Key('r'), 1);
    }
    scripts.Act("settings", 30);
    scripts.ToRow("Style", 20);
    scripts.Press(Key('a'), 30);
    scripts.Shot("51-styles");
    // views: the next one with the left stick (homebrew among them), and the views screen
    scripts.Press(Key('b'), 30);
    scripts.Press(Key('b'), 30);
    for (int k = 0; k < 4; ++k) {
        scripts.Press(Key('S'), 90);
        char name[64];
        std::snprintf(name, sizeof name, "52-view-%d", k);
        scripts.Shot(name);
    }
    scripts.Act("settings", 30);
    scripts.ToRow("Views and folders", 10);
    scripts.Press(Key('a'), 30);
    scripts.Shot("53-views");
    scripts.Press(Key('b'), 30);
    scripts.Press(Key('b'), 30);
    // where the games are read from: the SD card, a (pretend) USB drive, a (pretend) PC on the network
    {
        Run from;
        from.out = argv[2];
        from.app.Start();
        from.Press({}, 240);
        from.Act("settings", 30);
        from.Press(Key('D'), 1, 20);
        from.Shot("70-games-from-sd");
        // with a kaiHEN that reads games from the SD card only: neither can be chosen, and it is said
        Platform::g_pretend_stock = true;
        from.Press(Key('R'), 1, 30);
        from.Shot("69-games-from-refused");
        from.Press(Key('L'), 1, 30);
        from.Press({}, 300);
        Platform::g_pretend_stock = false;
        Platform::g_pretend_drive = true;
        from.Press(Key('R'), 240); // (a USB drive: read on its thread, then listed)
        from.Shot("71-games-from-usb");
        from.Press(Key('D'), 1, 20);
        from.Shot("72-usb-speed");
        from.Press(Key('U'), 1, 20);
        Platform::g_pretend_pc = true;
        from.Press(Key('R'), 240); // (a PC)
        from.Shot("73-games-from-pc");
        from.Press(Key('D'), 1, 20);
        from.Shot("74-pc-speed");
        from.Press(Key('D'), 1, 20);
        from.Shot("75-pc-address");
        from.Press(Key('b'), 60);
        from.Press({}, 400);
        from.Shot("76-shelf-from-pc");
        // over Wi-Fi: measured again, and asked before a start
        Platform::g_pretend_wifi = true;
        from.Act("settings", 30);
        from.Press(Key('D'), 2, 20);
        from.Press(Key('a'), 240);
        from.Shot("77-pc-speed-wifi");
        from.Press(Key('b'), 60);
        from.Press(Key('L'), 3, 30); // (onto one of the PC's games)
        from.Press({}, 400);
        from.Shot("78-shelf-pc-game");
        from.Press(Key('a'), 60);
        from.Shot("79-start-over-wifi");
        from.Press(Key('a'), 60);
        from.Shot("80-start-over-wifi-2");
        Platform::g_pretend_drive = Platform::g_pretend_pc = Platform::g_pretend_wifi = false;
    }
    for (const char* id : {"cartridges", "pixel-list", "super", "pastel", "cards", "details", "boxes", "channels", "glass", "front"}) {
        scripts.app.UseStyleNamed(id);
        scripts.Press({}, 120);
        scripts.Shot((std::string{"54-"} + id).c_str());
    }
    // a folder made on an empty place of Glass, then a game carried onto it (A held, then A on the folder)
    {
        scripts.app.UseStyleNamed("glass");
        scripts.Press({}, 30);
        scripts.Press(Key('D'), 2, 10); // (the third row: an empty place)
        scripts.Press(Key('R'), 2, 10);
        g_typed = "Favourites";
        scripts.Press(Key('a'), 30);
        g_typed.clear();
        scripts.Shot("58-folder-made");
        scripts.Press(Key('U'), 2, 10);
        Flow::Input hold = Key('a');
        hold.hold_a = true;
        scripts.Press(hold, 1);
        Flow::Input held;
        held.hold_a = true;
        scripts.Press(held, 40, 1);
        scripts.Press({}, 10);
        scripts.Press(Key('D'), 2, 10);
        scripts.Shot("59-folder-carry");
        scripts.Press(Key('a'), 40);
        scripts.Shot("60-folder-dropped");
        scripts.Press(Key('a'), 40);
        scripts.Shot("63-folder-open");
        scripts.Press(Key('b'), 30);
    }
    // the pointer (a Joy-Con 2 as a mouse): hovering a tile of Channels (a hand, "P1"), then the arrow on Coverflow
    Flow::Input point;
    point.pointer = true;
    scripts.app.UseStyleNamed("channels");
    scripts.Press({}, 60);
    for (int k = 0; k < 20; ++k) {
        point.px = 300 + k * 20, point.py = 160 + k * 6;
        scripts.Press(point, 1);
    }
    scripts.Shot("55-pointer-hand");
    scripts.app.UseStyleNamed("coverflow");
    point.px = 900, point.py = 260;
    scripts.Press(point, 30);
    point.px = 901;
    scripts.Press(point, 1);
    scripts.Shot("56-pointer-arrow");
    // the focus moved down off the games onto the buttons, then along them
    scripts.Press({}, 30);
    scripts.Press(Key('D'), 30);
    scripts.Press(Key('R'), 30);
    scripts.Shot("57-focus-buttons");
    scripts.ProgressShot("64-progress");
    // right held past the last game: still on the games (the buttons are only up and down); then the way out, asked first
    scripts.Press(Key('b'), 30);
    scripts.Press(Key('R'), 40, 4);
    scripts.Shot("61-right-at-the-end");
    scripts.Act("exit", 30);
    scripts.Shot("62-exit-question");
    scripts.Press(Key('b'), 30);
    // the game loader's own changes: the note it leaves in a game's folder, shown first in the game's options and read on screen;
    // and the two rows of the advanced options for them (the volume, the automatic changes)
    Flow::SetCardRoot(argv[1]);
    {
        const std::string folder = std::string{argv[1]} + "/nx2-flow/0400f00000001000";
        if (std::FILE* f = std::fopen((folder + "/notice.txt").c_str(), "wb")) {
            std::fputs("2026-12-10 05:10 UTC\nThe changes to this game's code (the patch files in exefs_patches) are left out from now on: the game ended "
                       "itself at its start with them while they were on trial. The game starts without them. To have them tried again: nx2-flow menu > "
                       "the game's options > Advanced > Automatic changes > X, or delete patch-off in the game's folder. Other patch files put there are "
                       "tried by themselves.\n\n",
                       f);
            std::fclose(f);
        }
        if (std::FILE* f = std::fopen((folder + "/patch-off").c_str(), "wb")) {
            std::fputs("the game ended itself at its start with them\nsum 1\n", f);
            std::fclose(f);
        }
    }
    Run own;
    own.out = argv[2];
    own.app.Start();
    own.Press({}, 120);
    own.Act("select:0400f00000001000", 60);
    own.Act("options");
    own.Shot("90-options-automatic-note");
    own.ToRow("Language", 10);
    own.Shot("95-options-language");
    own.Press(Key('R'), 2, 10);
    own.Shot("96-options-language-changed");
    own.Press(Key('L'), 2, 10);
    own.ToRow("Automatic changes", 10);
    own.Press(Key('a'), 30);
    own.Shot("91-automatic-note-read");
    own.Press(Key('b'));
    own.ToRow("Advanced", 10);
    own.Press(Key('a'), 30);
    own.Press(Key('a'));
    own.ToRow("Volume boost", 10);
    own.Press(Key('R'), 2, 10);
    own.Shot("92-advanced-volume");
    own.ToRow("Automatic changes", 10);
    own.Shot("93-advanced-automatic");
    own.Press(Key('x'), 30);
    own.Shot("94-advanced-automatic-tried-again");
    own.Wait();
    const std::string game_cfg = "/nx2-flow/0400f00000001000/game.cfg";
    const auto reduction = [](const std::string& path) {
        return Flow::ReadSettings(path)["texture_reduction"];
    };
    own.Press(Key('D'), 10);
    own.Press(Key('R'), 10);
    if (reduction(game_cfg) != "on") return 1;
    own.Press(Key('R'), 10);
    if (reduction(game_cfg) != "off") return 1;
    own.Shot("97-advanced-textures");
    own.Press(Key('x'), 10);
    if (!reduction(game_cfg).empty()) return 1;
    own.Press(Key('b'), 2, 10);
    own.Act("settings", 30);
    own.ToRow("Texture reduction", 10);
    own.Press(Key('R'), 10);
    own.Shot("98-settings-textures");
    own.Press(Key('b'), 10);
    if (reduction("/nx2-flow/menu.cfg") != "on") return 1;
    own.Act("settings", 30);
    own.ToRow("Texture reduction", 10);
    own.Press(Key('a'), 10);
    own.Press(Key('b'), 10);
    if (reduction("/nx2-flow/menu.cfg") != "off") return 1;
    own.Act("settings", 30);
    own.ToRow("Texture reduction", 10);
    own.Press(Key('R'), 10);
    own.Press(Key('b'), 10);
    if (reduction("/nx2-flow/menu.cfg") != "auto") return 1;
    return 0;
}
