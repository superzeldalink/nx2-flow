// The language a game started through LayeredFS runs in. A game asks the console (nn::oe::GetDesiredLanguage, in its own sdk), and
// the console answers for the title the game runs in place of: on a console set to Japanese, Japanese. So at a start the game's sdk
// is set aside as sdk.lang.nx2 and a copy goes in whose function answers the language chosen; Put back removes the copy and gives
// the game its own back. 64-bit games only.
// Included by lfs_core.h (say, exists, lz4_block; libnx's sha256CalculateHash).
#pragma once
#define LANG_ASIDE "sdk.lang.nx2"
#define LANG_FUNCTION "_ZN2nn2oe18GetDesiredLanguageEv"

// The copy an earlier start put in, taken out (nothing when there is none).
static void language_out(const char *exefs) {
    char sdk[400], aside[400];
    snprintf(sdk, sizeof sdk, "%s/sdk", exefs), snprintf(aside, sizeof aside, "%s/" LANG_ASIDE, exefs);
    if (!exists(aside)) return;
    if (exists(sdk) && remove(sdk)) say("  %s not removed\n", sdk);
    if (rename(aside, sdk)) say("  %s not put back as %s\n", aside, sdk);
}

// The code to tell a game: the one chosen, or its other form (en-US, en-GB) when only that is among the languages of its control
// data; NULL when it has neither. The one chosen when its control data isn't there.
static const char *language_fit(const char *home, const char *code) {
    // (in the order of the control data's bits, at 0x302C)
    static const char *const codes[16] = {"en-US", "en-GB", "ja", "fr", "de", "es-419", "es", "it",
                                          "nl", "fr-CA", "pt", "ru", "ko", "zh-Hant", "zh-Hans", "pt-BR"};
    static const signed char other[16] = {1, 0, -1, 9, -1, 6, 5, -1, -1, 3, 15, -1, -1, -1, -1, 10};
    u32 has = 0;
    for (int k = 0; k < 2 && !has; k++) {
        char at[400];
        snprintf(at, sizeof at, "%s/%s", home, k ? "control/control.nacp" : "control.nacp");
        FILE *f = fopen(at, "rb");
        if (!f) continue;
        if (fseek(f, 0x302C, SEEK_SET) || fread(&has, 1, 4, f) != 4) has = 0;
        fclose(f);
    }
    for (int k = 0; k < 16; k++) {
        if (strcmp(codes[k], code)) continue;
        if (!has || has >> k & 1) return codes[k];
        return other[k] >= 0 && has >> other[k] & 1 ? codes[(int)other[k]] : NULL;
    }
    return NULL;
}

// The copy of an sdk that answers `code`, made of its file d (an NSO); its size in *made. NULL and why when it can't be. Its code
// is written uncompressed, everything after it as it was.
static unsigned char *language_copy(const unsigned char *d, size_t size, const char *code, size_t *made, const char **why) {
    u32 flags, at[3], mem[3], plain[3], kept[3], name_at, name_size, str[2], sym[2];
    unsigned char *seg[2] = {NULL, NULL}, *out = NULL;
    *why = "it isn't an NSO";
    if (size < 0x100 || memcmp(d, "NSO0", 4)) return NULL;
    memcpy(&flags, d + 0x0C, 4), memcpy(&name_at, d + 0x1C, 4), memcpy(&name_size, d + 0x2C, 4);
    memcpy(str, d + 0x90, 8), memcpy(sym, d + 0x98, 8);
    for (int k = 0; k < 3; k++) {
        memcpy(&at[k], d + 0x10 + 0x10 * k, 4), memcpy(&mem[k], d + 0x14 + 0x10 * k, 4);
        memcpy(&plain[k], d + 0x18 + 0x10 * k, 4), memcpy(&kept[k], d + 0x60 + 4 * k, 4);
        if (!(flags >> k & 1)) kept[k] = plain[k];
        if (at[k] > size || kept[k] > size - at[k] || plain[k] > (64u << 20)) return NULL;
    }
    if (name_at > size || name_size > size - name_at) return NULL;
    *why = "its code couldn't be unpacked";
    for (int k = 0; k < 2; k++) {
        seg[k] = malloc(plain[k] ? plain[k] : 1);
        if (!seg[k]) goto done;
        if (!(flags >> k & 1)) memcpy(seg[k], d + at[k], plain[k]);
        else if (lz4_block(d + at[k], kept[k], seg[k], plain[k]) != plain[k]) goto done;
    }
    *why = "the function isn't in it";
    if (str[0] > plain[1] || str[1] > plain[1] - str[0] || sym[0] > plain[1] || sym[1] > plain[1] - sym[0]) goto done;
    size_t fn = 0;
    int found = 0;
    for (u32 k = 0; k + 24 <= sym[1] && !found; k += 24) {  // (Elf64_Sym)
        const unsigned char *s = seg[1] + sym[0] + k;
        u32 name;
        u16 where;
        u64 value, length;
        memcpy(&name, s, 4), memcpy(&where, s + 6, 2), memcpy(&value, s + 8, 8), memcpy(&length, s + 16, 8);
        if (!where || name >= str[1] || str[1] - name < sizeof LANG_FUNCTION ||
            memcmp(seg[1] + str[0] + name, LANG_FUNCTION, sizeof LANG_FUNCTION))
            continue;
        if (value < mem[0] || (value & 3) || length < 20 || value - mem[0] > plain[0] || length > plain[0] - (value - mem[0])) break;
        fn = (size_t)(value - mem[0]), found = 1;
    }
    if (!found) goto done;
    // (a LanguageCode is 8 characters, returned in x0: movz, three movk, ret)
    u64 answer = 0;
    memcpy(&answer, code, strlen(code) < 8 ? strlen(code) : 7);
    for (u32 k = 0; k < 4; k++) {
        const u32 word = (k ? 0xF2800000u : 0xD2800000u) | k << 21 | (u32)(answer >> 16 * k & 0xFFFF) << 5;
        memcpy(seg[0] + fn + 4 * k, &word, 4);
    }
    const u32 ret = 0xD65F03C0u;
    memcpy(seg[0] + fn + 16, &ret, 4);
    *why = "no memory for it";
    const u32 to[4] = {0x100, 0x100 + name_size, 0x100 + name_size + plain[0], 0x100 + name_size + plain[0] + kept[1]};
    *made = (size_t)to[3] + kept[2];
    out = malloc(*made);
    if (!out) goto done;
    memcpy(out, d, 0x100);
    memcpy(out + to[0], d + name_at, name_size), memcpy(out + to[1], seg[0], plain[0]);
    memcpy(out + to[2], d + at[1], kept[1]), memcpy(out + to[3], d + at[2], kept[2]);
    flags &= ~1u;
    memcpy(out + 0x0C, &flags, 4), memcpy(out + 0x1C, &to[0], 4), memcpy(out + 0x60, &plain[0], 4);
    for (int k = 0; k < 3; k++) memcpy(out + 0x10 + 0x10 * k, &to[k + 1], 4);
    sha256CalculateHash(out + 0xA0, seg[0], plain[0]);
done:
    free(seg[0]), free(seg[1]);
    return out;
}

// The copy put in the game's code in kaiHEN's folder. Whatever goes wrong, the game keeps its own sdk and the console's answer.
static void language_in(const char *exefs, const char *home, const char *wanted) {
    char sdk[400], aside[400];
    snprintf(sdk, sizeof sdk, "%s/sdk", exefs), snprintf(aside, sizeof aside, "%s/" LANG_ASIDE, exefs);
    const char *code = language_fit(home, wanted);
    if (!code) {
        say("language: the game doesn't have %s: the console's answer\n", wanted);
        return;
    }
    const char *why = "its sdk can't be read";
    size_t size = 0, made = 0;
    unsigned char *d = NULL, *copy = NULL;
    FILE *f = fopen(sdk, "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        const long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (n > 0 && n < (64 << 20) && (d = malloc((size_t)n))) size = fread(d, 1, (size_t)n, f) == (size_t)n ? (size_t)n : 0;
        fclose(f);
    }
    if (size) copy = language_copy(d, size, code, &made, &why);
    free(d);
    if (copy) {
        why = "the copy couldn't be written";
        if (!rename(sdk, aside)) {
            f = fopen(sdk, "wb");
            int ok = f && fwrite(copy, 1, made, f) == made;
            if (f && fclose(f)) ok = 0;
            if (ok) why = NULL;
            else language_out(exefs);
        }
        free(copy);
    }
    if (why) say("language: %s not told to the game (%s): the console's answer\n", code, why);
    else say("language: the game is told %s\n", code);
}
