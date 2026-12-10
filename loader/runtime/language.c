// SPDX-License-Identifier: GPL-2.0-or-later
// The language a Switch 2 game runs in. A game asks nn::oe::GetDesiredLanguage, and the console answers for the title the
// program was started over: its languages against the console's own. On a console set to Japanese every game came up in
// Japanese (report, 2026-12-10), whatever languages the game itself has. So the game is told a language of the user's:
// game.cfg's "language" (the menu: a game's options, "Language"), a code as the console's own are ("en-US", "ja", "fr", ...).
// Not there: "en-US". "console": what the console answers, as before.
// This runs on the game's threads: no host library in it (the setting is read where the imports are bound, on the port's own).
#if defined(__SWITCH2__) && defined(NX2_LOADER)
#include <switch.h>

#include <string.h>

#include "nx2.h"

void nx2_game_setting(const char *key, char *to, u64 room);  // game.c

static u64 (*r_desired)(void);
static u64 told;  // (the code as the eight bytes the SDK gives it in; 0: the console's own answer)
static int said;

static const char *code_said(u64 code, char *to) {
    for (int k = 0; k < 8; k++) {
        const char ch = (char)(code >> (8 * k));
        to[k] = ch >= 32 && ch < 127 ? ch : ch ? '?' : 0;
    }
    to[8] = 0;
    return to;
}

static u64 w_desired(void) {
    if (!told) return r_desired();
    if (!__atomic_fetch_add(&said, 1, __ATOMIC_RELAXED)) {
        char a[9], b[9];
        const u64 own = r_desired();
        nx2_log("[language] the game asks which language to run in: the console says \"%s\", it is told \"%s\" (game.cfg's language)\n",
                code_said(own, a), code_said(told, b));
    }
    return told;
}

void *nx2_language_override(const char *name) {
    if (strcmp(name, "_ZN2nn2oe18GetDesiredLanguageEv")) return NULL;
    void *real = nx2_symbol(name);
    if (!real) return NULL;
    r_desired = real;
    char want[16];
    nx2_game_setting("language", want, sizeof want);
    if (!want[0]) strcpy(want, "en-US");
    if (!strcmp(want, "console")) {
        told = 0;
        nx2_log("[language] game.cfg's language is \"console\": the game is told what the console answers\n");
        return NULL;
    }
    // (a code is letters, digits and '-', seven at the most: anything else is not passed to a game)
    const u64 len = strlen(want);
    int good = len >= 2 && len <= 7;
    for (u64 k = 0; good && k < len; k++) {
        const char ch = want[k];
        good = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '-';
    }
    if (!good) {
        nx2_log("[language] game.cfg's language \"%s\" is not a language code: \"en-US\" is told\n", want);
        strcpy(want, "en-US");
    }
    told = 0;
    memcpy(&told, want, strlen(want));
    return w_desired;
}
#endif
