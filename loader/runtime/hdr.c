// A Switch 2 game can ask for HDR status without declaring its capability. When hosted over
// a Switch 1 title, make that declaration once and leave all status answers to the game's SDK.
#ifdef NX2_LOADER
#include <stdbool.h>
#include <stdio.h>

#include "nx2.h"

extern int nx2_compat;
u32 nx2_hdr_mode;
static u32 (*query_status)(u8 *, u32 *, u16 *, const void *);
static const void *(*get_vi2_display)(const void *);
static u32 (*query_mode)(u64 *, u64 *, u64 *, const void *);
static u32 (*query_vi2)(u32 *, u16 *, const void *);
static void (*declare_hdr)(const void *, bool);

// QueryDisplayHdrStatus can still have a cached SDR answer after VI2 has switched to HDR.
static bool vi2_is_sdr(const void *vi2, const char *when) {
    u32 format = 0;
    u16 nits = 0;
    const u32 rc = query_vi2(&format, &nits, vi2);
    nx2_log("[hdr] vi2 %s result=%x format=%u nits=%u\n", when, (u64)rc, (u64)format, (u64)nits);
    if (!rc) __atomic_store_n(&nx2_hdr_mode, format ? 2 : 1, __ATOMIC_RELAXED);
    return !rc && format == 0;
}

static void request_if_supported(const void *display, const void *vi2) {
    u64 refresh = 0, hdr = 0, refresh2 = 0;
    const u32 rc = query_mode(&refresh, &hdr, &refresh2, vi2);
    nx2_log("[hdr] display mode capability: result=%x refresh=%x hdr output formats=%x refresh 2=%x\n", (u64)rc, refresh, hdr, refresh2);
    if (rc || !(hdr & (1ULL << 1)) || !vi2_is_sdr(vi2, "before")) return;

    // The SDK converts true to VI2 format 1, capability 1. The mode can change several frames later.
    nx2_log("[hdr] requesting HDR capability once\n");
    declare_hdr(display, true);
    vi2_is_sdr(vi2, "after");
}

static u32 hdr_status(u8 *on, u32 *format, u16 *nits, const void *display) {
    static unsigned samples, previous;
    const u32 result = query_status(on, format, nits, display);
    if (result || !display || !on || !format || !nits) return result;

    const unsigned sample = __atomic_fetch_add(&samples, 1, __ATOMIC_RELAXED);
    const unsigned last = __atomic_exchange_n(&previous, *on, __ATOMIC_RELAXED);
    // Keep later mode transitions visible without logging every frame.
    if (sample >= 4 && last == *on) return result;
    __atomic_store_n(&nx2_hdr_mode, *on ? 2 : 1, __ATOMIC_RELAXED);
    nx2_log("[hdr] status result=0 on=%u format=%u nits=%u\n", (u64)*on, (u64)*format, (u64)*nits);
    const void *vi2 = get_vi2_display(display);
    if (!vi2) return result;
    if (!sample) {
        if (!*on && !*format) request_if_supported(display, vi2);
    } else {
        vi2_is_sdr(vi2, "follow-up");
    }
    return result;
}

static bool marker(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fclose(f);
    return true;
}

void *nx2_hdr_override(const char *name) {
    if (nx2_compat || marker("sdmc:/nx2-flow/nohdr") || marker(NX2_F("nohdr"))) return NULL;
    query_status = nx2_symbol(name);
    get_vi2_display = nx2_symbol("_ZNK2nn2vi6detail14DefaultDisplay3GetEv");
    declare_hdr = nx2_symbol("_ZN2nn2vi30SetDisplayHdrCapabilityPrivateEPNS0_7DisplayEb");
    query_vi2 = nx2_symbol("_ZN2nn3vi221QueryDisplayHdrStatusEPNS0_15HdrOutputFormatEPtPKNS0_11DisplayTypeE");
    query_mode = nx2_symbol(
        "_ZN2nn3vi226QueryDisplayModeCapabilityEPNS_4util10BitFlagSetILi64ENS0_23SupportedRefreshRateBitEEEPNS2_ILi64ENS0_27SupportedHdrOutputFormatBitEEES5_PKNS0_11DisplayTypeE");
    if (!query_status || !get_vi2_display || !declare_hdr || !query_vi2 || !query_mode) {
        nx2_log("[hdr] SDK exports missing, leaving display status to the game\n");
        return NULL;
    }
    return hdr_status;
}
#endif
