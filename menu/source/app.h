// SPDX-License-Identifier: GPL-2.0-or-later

// The menu itself: the shelf of games, a game's options and its slots of saved data, the menu's
// settings, and the screen that brings files to the card from a computer. It draws on a plain canvas and is told what was pressed, so the same
// code runs on the console and renders the previews on a PC.

#pragma once

#include <functional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "diagnostics.h"
#include "extract.h"
#include "library.h"
#include "nup_health.h"
#include "parts.h"
#include "platform.h"
#include "style.h"

namespace Flow {

inline constexpr const char* kVersion = "0.7.3";

/// What was pressed since the last frame (a direction held repeats: the caller sees to it).
struct Input {
    bool a{}, b{}, x{}, y{};
    bool l{}, r{}, zl{}, zr{};
    bool plus{}, minus{};
    bool hold_a{}; // A is held down (not only pressed this frame)
    bool lstick{}; // the left stick pressed in: the next view
    // (a Joy-Con 2 slid on a table as a mouse: where it points, its clicks and its wheel, this frame)
    bool pointer{};          // in use now
    int px{}, py{};
    bool click{}, right_click{};
    int wheel{};             // up positive
    // (the touch screen: a finger on it, where)
    bool touch{};
    int tx{}, ty{};
    bool up{}, down{}, left{}, right{};
};

/// What the menu asks of its caller after a frame.
struct Request {
    enum class Kind { None, Exit, Launch, Homebrew } kind{Kind::None};  // (Homebrew: nup is the NRO to start)
    std::string nup;  // Launch: the container, as a path of the card (Game::path: of one in parts, the first part or their folder).
    std::string room; // Launch: game.cfg's "room" (MB), which the loader is told as an argument; empty when unset.
};

class App {
public:
    /// The settings and the font, before the renderer is chosen (it is one of them); Start does the rest.
    void PreStart();
    void Start();
    /// A screen of what a long piece of work is doing: its title, the last line it said, how many files so far.
    void DrawProgress(SwitchFrontend::Ui::Canvas& c, const std::string& title, const std::string& line, int files, float seconds);
    /// Settings > Progress screens (on by default).
    bool ProgressScreens() const { return progress_screens; }
    Request Update(const Input& in, float dt);
    Request UpdateInner(const Input& in, float dt);
    void Draw(SwitchFrontend::Ui::Canvas& c);
    /// The settings as they stand, written if they changed (the caller is about to leave).
    void Finish();
    /// Seconds the caller should rest after showing a frame. Not zero while a file is moving:
    /// drawing takes the processor from the threads that move it.
    float FramePause() const;
    /// menu.cfg's "renderer": "auto" (the GPU, unless it failed before), "gpu" or "software".
    std::string RendererSetting() const { return renderer; }
    /// What draws the menu now: the GPU, or software (`why_not`: why the GPU isn't used, when it isn't by choice).
    void SetRenderer(bool on_gpu, const std::string& why_not);
    void SetFrameRate(float fps) { frame_rate = fps; }
    /// A button's work, as if it were chosen on the shelf (the PC's previews).
    Request Act(const std::string& action) { return DoAction(action); }
    /// The styles' layout.js even where the menu's own drawing of a built-in one would do (software): for the PC's previews.
    void ForceScriptLayouts(bool on) { force_scripts = on; }
    /// A style by its id, at once (the PC's previews).
    void UseStyleNamed(const std::string& id) {
        for (std::size_t k = 0; k < styles.size(); ++k) {
            if (styles[k].id == id) {
                UseStyle(static_cast<int>(k));
            }
        }
    }
    /// Focuses the first row matching `label` (exact or prefix) in the active list screen (the PC's previews).
    bool SelectRow(std::string_view label);

private:
    enum class Mode { Shelf, Sheet, Advanced, Saves, Settings, Picker, Transfer, LogViewer, Health, Unpack, PickGame, Dups, Styles, Views,
                      Place, PickFolder, Files, Cutting };
    /// A question put to the user over whatever is on screen, and what a yes does (and X, when it has a third answer).
    enum class Ask { None, OpenAdvanced, DeleteSlot, MakeSlot, LeaveTransfer, LaunchWarning, Unpack, SmallSave, StopUnpack, Told, CardOut,
                     Enlarge, UseLoaderSaves, DeleteDups, DeleteMarked, DeleteMarkedSure, Bits, BitsSure, Services, Dump, Exit, ProgressOff, LeftGame,
                     DeleteFile, DeleteFileSure, Cut, Join, UsbSpeed };

    struct Row {
        std::string label;
        std::string value;
        std::string help;
        bool arrows{}; // Left and right change it.
        bool check{};  // Marked as the one in use.
        bool primary{}; // The action of its screen: a button in the accent colour, its label in the middle.
        int id{-1};    // Which row it is (a game's options: SheetRow), where some are left out.
    };

    void LoadSettings();
    void SaveSettings();
    void Rescan();
    void Notice(std::string text, bool error = false);
    Game* Selected();

    Request UpdateShelf(const Input& in);
    void UpdateSheet(const Input& in);
    void UpdateAdvanced(const Input& in);
    void UpdateSaves(const Input& in);
    void UpdateSettings(const Input& in);
    void UpdatePicker(const Input& in);
    void UpdateTransfer(const Input& in, float dt);
    void UpdateLogViewer(const Input& in);
    void UpdateHealth(const Input& in);
    Request UpdateAsk(const Input& in);

    Request BuildLaunchRequest(const Game& game) const;
    void BeginHealthCheck();
    void FinishHealthCheck();

    // Starting a game through kaiHEN's LayeredFS, and unpacking one for it.
    /// Whether the game is to start through LayeredFS (its settings, else the menu's; a game folder and an NSP always are).
    bool StartsLayered(const Game& game) const;
    /// A press of A on the shelf: the game started, or what it needs first asked.
    Request StartGame(Game& game);
    Platform::LayeredStart LayeredFor(const Game& game) const;
    void DoLayeredStart();
    void AskUnpack(const Game& game);
    void BeginUnpack();
    void UpdateUnpack(const Input& in);
    void FinishUnpack(const Extract::Progress& p);
    void BeginDump(bool layered);
    struct AskHit {
        int x0, y0, x1, y1;
        char key; // 'a', 'x' or 'b'
    };
    mutable std::vector<AskHit> ask_hits; // (a question's buttons, where they were drawn)
    bool AnswerAt(int x, int y, Input& as);
    int style_slow{}; // (frames in a row whose layout() ran out of time)
    // (what was just pressed, by touch, the pointer or A on a button: a ring that fades, and an effect)
    float press_x0{}, press_y0{}, press_x1{}, press_y1{}, press_at{-10.0f};
    bool press_sounded{};
    bool touch_carry{};   // (a game picked up by a finger held on it, in an arranged style)
    float touch_edge{};   // (how long the finger carrying it has been at a side of the screen)
    void Pressed(float x0, float y0, float x1, float y1);
    void DrawPressed(SwitchFrontend::Ui::Canvas& c);
    // Sounds: the menu's levels (0 off, 1 low, 2 medium, 3 high), and what the screen was at the start of an Update, to tell
    // which effect its change calls for
    int sound_level{2}, music_level{2};
    std::string music_for;  // (the game whose own music plays, in a style that has each game's)
    float music_wait{};
    std::string sound_why;
    int update_depth{};
    struct SoundState {
        int mode{}, ask{}, style{}, view{}, carry{}, selected{}, slot{}, page{};
        std::string group, focus;
        bool focus_on{};
        long cursors{};
    };
    SoundState SoundNow() const;
    void SoundsFor(const SoundState& before, const Input& in);
    void ApplySound();
    bool dumping{};      // What Mode::Unpack shows is the game card's backup.
    bool dump_xci{};     // ...into an XCI file (else a game folder).
    void DrawUnpack(SwitchFrontend::Ui::Canvas& c);
    void LookAtDonors();
    void UpdatePickGame(const Input& in);
    // A game an earlier start left in a title's place with no record: asked about, put back into its folder or a chosen one.
    void AskLeftGame(const std::string& said);
    void OpenPickFolder();
    void UpdatePickFolder(const Input& in);
    void DrawPickFolder(SwitchFrontend::Ui::Canvas& c);
    void PutLeftBackTo(const std::string& card_path);
    void DrawPickGame(SwitchFrontend::Ui::Canvas& c);
    /// A game's slots of saved data as its start has them: the game loader's (save/, saves/<slot>/), or LayeredFS's
    /// (lfs-save/, lfs-saves/<slot>/, a folder for each user in each).
    std::string SlotDir(const Game& game, const std::string& slot) const;
    std::vector<std::string> SlotNames(const Game& game) const;
    void UseLoaderSaves();
    // The duplicates screen (the settings): the files of games that are unpacked already, to mark and delete.
    void OpenDups();
    void UpdateDups(const Input& in);
    void DrawDups(SwitchFrontend::Ui::Canvas& c);
    void DeleteMarked();
    // The extraction screen (the settings, or a button's "extraction"): the NUP, NSP and game card files on the card, each
    // unpacked, cut in parts or joined, or deleted; and a work of cutting or joining (Mode::Cutting).
    struct FileRow {
        Game game;
        std::string folder; // (the game folder it was unpacked into already; empty when it isn't)
    };
    std::vector<FileRow> files_list;
    int files_cursor{};
    bool files_return{};  // (an unpacking begun there goes back there)
    bool unpack_keep{};   // (menu.cfg's "unpack_keep": a file is kept once it is unpacked)
    bool romfs_parts{};   // (menu.cfg's "romfs_parts=always": a game folder's romfs.bin always in parts, not only on FAT32)
    int card_kind{-1};    // (Parts::CardKind, asked when the screen is first opened)
    Game cutting;         // (the file being cut or joined)
    Mode files_back{Mode::Settings}; // (where B goes from the screen)
    float cut_since{};
    void OpenFiles();
    void UpdateFiles(const Input& in);
    void DrawFiles(SwitchFrontend::Ui::Canvas& c);
    void BeginCut(bool join);
    void ResumeCut();
    /// The card's kind and size, as far as it is known, written to /nx2-flow/cache/card.txt (for the companion, by FTP) and told
    /// by the receiver's PING. `ask`: found out (a file of 4 GB tried) if card.txt doesn't say it of a card of this size.
    void NoteCard(bool ask);
    void UpdateCutting(const Input& in);
    void FinishCutting(const Parts::Progress& p);
    void DrawCutting(SwitchFrontend::Ui::Canvas& c);

    void OpenSheet();
    void OpenLogViewer(bool crash);
    void OpenNoticeViewer();
    void OpenPicker();
    void PickerLook();
    void OpenTransfer();
    void LeaveTransfer();
    void PutQuestion(Ask what, std::string title, std::string text, std::string yes, std::string no, bool warning = false);

    std::vector<Row> SheetRows();
    std::vector<Row> AdvancedRows();
    std::vector<Row> SaveRows();
    std::vector<Row> SettingsRows();
    void ChangeSheet(int row, int dir, bool press);
    void ChangeAdvanced(int row, int dir);
    void ChangeSetting(int row, int dir, bool press);
    bool WriteGameCfg();

    // Slots of saved data.
    void LookAtSlots();
    std::string SlotInUse() const;
    std::string NextSlotName() const;
    void BeginNewSlot(bool copy);
    void MakeSlot(const std::string& name, bool copy);
    void FinishCopy();

    void DrawShelfScreen(SwitchFrontend::Ui::Canvas& c);
    void DrawBackdrop(SwitchFrontend::Ui::Canvas& c);
    void DrawGameHead(SwitchFrontend::Ui::Canvas& c, int x, int y, int w, const Game& game, const char* section);
    void DrawSheet(SwitchFrontend::Ui::Canvas& c);
    void DrawAdvanced(SwitchFrontend::Ui::Canvas& c);
    void DrawSaves(SwitchFrontend::Ui::Canvas& c);
    void DrawSettings(SwitchFrontend::Ui::Canvas& c);
    void DrawPicker(SwitchFrontend::Ui::Canvas& c);
    void DrawTransfer(SwitchFrontend::Ui::Canvas& c);
    void DrawLogViewer(SwitchFrontend::Ui::Canvas& c);
    void DrawHealth(SwitchFrontend::Ui::Canvas& c);
    void DrawAsk(SwitchFrontend::Ui::Canvas& c);
    void DrawBusy(SwitchFrontend::Ui::Canvas& c);
    /// `visible`: how many rows fit; more than that scroll, the focused one kept in sight.
    void DrawRows(SwitchFrontend::Ui::Canvas& c, int x, int y, int w, const std::vector<Row>& rows, int cursor, int visible = 0);
    void DrawHelp(SwitchFrontend::Ui::Canvas& c, int x, int y, int w, const std::string& text);
    /// `primary`: which of them is the action to use, drawn in the accent colour (-1: none).
    void DrawHints(SwitchFrontend::Ui::Canvas& c, const std::vector<std::pair<const char*, const char*>>& hints, int primary = -1);
    void DrawNotice(SwitchFrontend::Ui::Canvas& c);
    const SwitchFrontend::Ui::Image* MadeCover(Game& game);

    SwitchFrontend::Ui::Font font;
    Mode mode{Mode::Shelf};
    std::vector<Game> games;
    // A front made here for a game that has no cover (or when covers are hidden): its icon and
    // its name on a case's shape, by the container's path.
    std::unordered_map<std::string, SwitchFrontend::Ui::Image> made;
    float time{};

    // The settings (menu.cfg).
    std::string renderer{"auto"};
    bool gpu_now{};
    std::string gpu_why_not;
    bool show_fps{};
    bool show_labels{true}; // (Settings: the pad's buttons named on the menu's)
    bool progress_screens{true}; // (Settings: what a put back or a start is doing, on screen while it works)
    bool game_diagnostics{false};
    std::string texture_reduction{"auto"};
    bool pre_started{};
    std::string KeyFor(const std::string& action);
    bool Labels();
    bool force_scripts{};
    bool endless{true}; // menu.cfg's "endless": the shelf goes round
    int lap{};          // (an endless shelf: how many times it went round, either way; position is then past the games' own places)
    bool ShelfLoops() const;
    float frame_rate{};
    std::string games_folder{kDefaultGames};
    // menu.cfg's "source": the games listed are the card's (games_folder) or a USB drive's, never both (as WiiFlow's). The
    // drive's are game folders (exefs/ and romfs.bin), each with a small folder on the card (kUsbGames); usb_why: why the
    // drive couldn't be read, the last time it was looked at.
    bool source_usb{};
    // (or a PC's, on the local network: listed and started as a USB drive's are. pc_host: menu.cfg's "pc_host", the PC's
    // address, empty to have it found; pc_found: the PC whose games are listed, "address:port"; pc_wifi: the console reaches
    // it by Wi-Fi, with pc_bars of signal)
    bool source_pc{};
    std::string pc_host, pc_found;
    bool pc_wifi{};
    unsigned pc_bars{};
    int Source() const { return source_pc ? 2 : source_usb ? 1 : 0; }
    bool AskPcSpeed(const Game& game);
    std::string usb_why;
    float usb_watch{}; // (seconds to the next look for a drive put in or taken out)
    // The drive is read on a thread of its own (app.cpp, ScanUsbDrive), so the menu keeps drawing: usb_found is what it found
    // the last time and usb_speed what it measured; usb_scanning while it runs (the menu's own thread then leaves the drive
    // alone), usb_stale when it is to be read once more as it ends.
    std::vector<UsbFound> usb_found;
    Platform::UsbSpeed usb_speed;
    bool usb_scanning{}, usb_stale{};
    std::vector<Game> UsbGames() const;
    void StartUsbScan();
    void StopUsbScan();
    void PollUsbScan();
    // What a slow drive is asked before a start from it (Ask::UsbSpeed), and the start held meanwhile.
    bool usb_speed_passed{}, usb_ask_prestart{};
    std::string usb_ask_path;
    bool AskUsbSpeed(const Game& game);
    void UsbSpeedAccepted();
    /// (0 the SD card, 1 a USB drive, 2 a PC. One the kaiHEN on the card can't read games from is passed over, `step`
    /// on: the SD card is what is left.)
    void SetSource(int which, int step = 1);
    /// Whether games can be run from there with the kaiHEN on the card (the nx2 fork's, for a USB drive or a PC).
    bool SourceAllowed(int which) const;
    int style{};                 // (its index in styles)
    std::string style_wanted;    // (menu.cfg's, until the styles are read)
    std::set<std::string> styles_off; // (the ids L and R don't go through)
    std::vector<Style> styles;
    StyleScript script;
    int style_good{-1};          // (the last style whose layout ran: gone back to when one fails)
    std::vector<LayoutItem> layout_items;
    int styles_cursor{};
    // Views (/nx2-flow/views.txt): which of the library's games and programs the shelf shows, and the folders of each.
    struct ViewDef {
        std::string name;
        std::string source{"games"}; // games, switch2, switch1, homebrew, all, picks
        std::vector<std::string> picks; // (picks: the paths it shows)
        struct Folder {
            std::string name;
            std::vector<std::string> members;
            std::string color; // (a name of kFolderColors, or #RRGGBB; empty: the first)
        };
        std::vector<Folder> folders;
        std::string style; // (its own style's id; empty: the menu's)
    };
    std::vector<Game> library; // (every game and homebrew program found)
    std::vector<ViewDef> views;
    int view{};
    std::string open_group;   // (the folder open; empty: the view's top)
    int views_cursor{}, place_cursor{};
    // The pointer (a Joy-Con 2 as a mouse): what was drawn where on the last frame, to be pointed at.
    struct Hit {
        float x0, y0, x1, y1;
        int place{-1};      // a game's place on the shelf (-1: not a game)
        int slot{-1};       // an arranged style's place
        std::string action; // a button's work (play, flip, options, start_settings, shelf, settings, transfer, exit, views)
    };
    std::vector<Hit> hits;
    bool pointer_on{};
    int pointer_x{}, pointer_y{};
    float pointer_idle{};
    void AddButtonHit(float x0, float y0, float x1, float y1, const std::string& hint);
    // The focus on the shelf: a game (the selected one), or one of the buttons drawn, moved to with the pad
    bool focus_buttons{};
    std::string focus_action;
    float focus_cx{}, focus_cy{};
    bool Focused(float cx, float cy) const;
    /// The focus to the nearest button that way (dx, dy) from the selected game; false when there is none.
    bool FocusTowards(int dx, int dy);
    Request UpdateButtonFocus(const Input& in);
    /// What is drawn there, on the last frame: a game selected, a button focused.
    void SelectHit(const Hit& h);
    // The touch screen
    bool touch_was{};
    int touch_x0{}, touch_y0{}, touch_x{}, touch_y{};
    float touch_time{};
    Request UpdateTouch(const Input& in);
    /// A jump through the games: `n` places, or to the next first letter (`letter` +1 or -1).
    void Jump(int n, int letter = 0);
    // Backing up the game card that is in (dump.h)
    void OpenDump();
    /// A button's work done as if its button were pressed.
    Request DoAction(const std::string& action);
    Request UpdatePointer(const Input& in);
    void DrawCursor(SwitchFrontend::Ui::Canvas& c);
    void LoadViews();
    void SaveViews();
    /// games made again from the library for the view (and folder) shown; `keep`: the path to stay selected.
    void BuildView(const std::string& keep = {});
    void StepView(int dir);
    std::string ViewKey() const;
    void OpenViews();
    void UpdateViews(const Input& in);
    void DrawViews(SwitchFrontend::Ui::Canvas& c);
    void OpenPlace();
    void UpdatePlace(const Input& in);
    void DrawPlace(SwitchFrontend::Ui::Canvas& c);
    // An arranged style (style.json's "arrange"): the games in places of pages of a grid, some places empty, moved by hand.
    std::vector<int> slots;   // (each place's game, -1 empty)
    std::string slots_for;    // (the style and the games they were made for)
    int slot_sel{};           // (the place selected)
    float page_pos{};         // (the page shown, eased)
    int carry{-1};            // (the place a game is being moved from, -1 none)
    float a_hold{};           // (how long A has been held, while it may still pick a game up)
    bool a_armed{};
    float last_dt{};
    bool Arranged() const;
    void MakeSlots();
    void SaveArrangement();
    /// Up, down, left, right and A on an arranged style. A started game is returned.
    Request UpdateArranged(const Input& in);
    void LoadAllStyles();
    Style& CurStyle() { return styles[style]; }
    void UseStyle(int index);
    void StepStyle(int dir);
    /// The theme and the style's colours and drawing options, applied.
    void ApplyLook();
    /// The menu's own drawing of the style in use (a built-in's "native"); Count when it has none.
    SwitchFrontend::Ui::ShelfStyle NativeStyle() const;
    void OpenStyles();
    void UpdateStyles(const Input& in);
    void DrawStyles(SwitchFrontend::Ui::Canvas& c);
    /// The games on the shelf as the style's layout.js places them. False when it failed (then another style is used).
    void StyleFailed(const std::string& error);
    /// A fact of a game a style's label shows: title, publisher, version, size, kind, id, slot, start, line, note, error.
    std::string GameFact(const Game& game, const std::string& field) const;
    /// A style's text with {time}, {date}, {battery}, {count}, {index}, {style} and the selected game's facts filled in.
    std::string StyleWords(const std::string& text) const;
    bool DrawStyleShelf(SwitchFrontend::Ui::Canvas& c, const SwitchFrontend::Ui::ShelfView& shelf,
                        const std::function<SwitchFrontend::Ui::ShelfItem(int)>& get);
    bool covers_shown{true};
    bool cases{true};
    bool light{};
    int transfer_kbps{};
    int transfer_block_kb{1024};
    int transfer_queue{8};
    int transfer_rcvbuf_kb{256};
    int transfer_split_mb{}; // menu.cfg's "split": files over this many MB are received in parts; 0: only when the card needs it.
    bool settings_changed{};

    // The shelf.
    int selected{};
    float position{};
    bool flipped{};
    float flip{};

    // A game's options, its advanced ones, and its slots of saved data.
    int sheet_cursor{};
    int advanced_cursor{};
    Settings game_cfg;
    std::vector<std::string> mod_sets;
    std::vector<std::string> save_slots; // "default" first.
    int saves_cursor{};
    // A copy of saved data that is about to be made: done on the frame after the one that
    // says so, since it can take a while and nothing is drawn meanwhile.
    std::string copy_from, copy_to, copy_name;
    std::string busy;

    // The question on screen, if any.
    Ask ask{Ask::None};
    std::string ask_title, ask_text, ask_yes, ask_no;
    std::string ask_x; // A third answer, X: empty when there is none.
    bool ask_warning{};
    std::string ask_name; // The slot it is about.
    bool ask_copy{};
    Request pending_launch;

    // Pre-launch NUP container health check.
    bool health_pending{};
    Nup::HealthReport health_report;

    // The settings page and its folder picker.
    int settings_cursor{};
    std::string picker_path;
    std::vector<std::string> picker_folders;
    int picker_nups{}; // The games in the folder shown.
    int picker_cursor{};

    // Files from a computer.
    Mode transfer_back{Mode::Shelf};
    std::string address;
    float address_age{};
    std::uint32_t transfer_files_before{};
    std::uint64_t transfer_bytes_before{};
    std::uint64_t transfer_seen{};
    float transfer_speed{}; // Bytes a second, smoothed.
    float transfer_since{};

    std::string notice;
    bool notice_error{};
    float notice_left{};

    // Active host diagnostics (queried once at startup).
    HostInfo host;

    // kaiHEN's LayeredFS (asked once at startup), and menu.cfg's "start": games start through it, or with the game loader.
    Platform::LayeredSupport lfs;
    bool start_layered{false};
    // menu.cfg's "whole": a game started through LayeredFS gets romfs.whole (its romfs.bin served as the whole RomFS, by a kaiHEN
    // fork) unless its game.cfg says otherwise. On unless it says "off" (nx2-layered's default too).
    bool whole_romfs{true};
    // The screen before a start through LayeredFS (sheet_layered): what the start would do, asked again when a setting changes;
    // and whether it was passed (its Start pressed), so that the start goes on without it.
    Platform::LayeredPreview preview;
    bool prestart_passed{};
    void OpenPrestart();
    void RefreshPreview();
    void PrestartStart();
    /// A game folder's start through LayeredFS: its screen first, unless the game's options say not to show it.
    void Launch(Game& game);
    /// The game's saves on the card, the largest user's of any slot (and the game loader's): what its save size is taken from
    /// when nothing else tells it.
    std::uint64_t CardSave(const Game& game) const;
    // The titles the game whose options are open can run in place of (asked when they are opened).
    std::vector<std::pair<std::uint64_t, std::string>> donors;
    bool donors_asked{};
    // A start through LayeredFS about to be made: on the frame after the one that says so.
    bool layered_pending{};
    bool source_pending{}; // (the games to be listed again from the source chosen, once "Reading ..." has been shown)
    void FinishSource();
    bool enlarge_pending{}; // The title's save is to be enlarged first (asked, in red).
    Platform::LayeredStart layered_start;
    // A game being unpacked: a copy of it as it was listed, and the folder made of it.
    Game unpacking;
    std::string unpack_into;
    float unpack_since{};
    // A game card's dump of several games: which one is unpacked (0: not chosen yet), how many it has, and the list to choose from.
    std::uint64_t unpack_want{};
    int unpack_games{1};
    std::vector<Extract::Title> pick_games;
    std::string left_home;                  // The folder the left game was told to be of ("" not told).
    std::vector<std::string> left_folders;  // Mode::PickFolder: the game folders of the card (the first row is a new one).
    std::vector<bool> left_fits;            // Which of them can take the game: empty, or without the parts it has.
    int left_cursor{};
    int pick_cursor{};
    // The game's options shown for its start through LayeredFS only (from the game card message).
    bool sheet_layered{};
    // The duplicates screen: each file, the game folder it repeats, whether it is marked.
    struct Dup {
        Game file;
        std::string folder;
        bool marked{};
    };
    std::vector<Dup> dup_list;
    int dup_cursor{};

    // In-app crash.txt / log.txt tail viewer.
    std::string log_card_path;
    bool log_is_crash{};
    bool log_is_notice{}; // (<folder>/notice.txt: what the game loader changed by itself, or left out)
    bool log_can_switch{};
    LogPreview log_preview;
    std::vector<std::string> log_wrapped;
    int log_scroll{};
};

} // namespace Flow
