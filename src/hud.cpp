// CSP HUD Reborn: HLTV spectator HUD for GoldSrc CS 1.6, injected into hl.exe.
// An open-source revival of the CSP Spectator HUD by spddl and j0nes' joneshud.dll (2012), written from scratch.
// Finds the engine tables at runtime (no hardcoded hw.dll/client.dll offsets) and hooks HUD_Redraw/HUD_VidInit.
#include <windows.h>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include "hud.h"
#include "draw.h"

cl_enginefunc_t *gEngfuncs;          // client.dll's copy of the engine API
SCREENINFO gScreen;
static HMODULE gSelf;
static cldll_func_t *gClFuncs;       // engine's table of client entry points (inside hw.dll)
static int (*gOrigRedraw)(float, int);
static int (*gOrigVidInit)(void);
static void (*gOrigFrame)(double);
static void (*gOrigCalcRefdef)(ref_params_s *);
static volatile bool gEngineThreadInitDone;

// ---- logging: csphud.log next to the DLL (works before the engine console is reachable)
void Log(const char *fmt, ...) {
    char path[MAX_PATH];
    GetModuleFileNameA(gSelf, path, MAX_PATH);
    strcpy_s(strrchr(path, '\\') + 1, 32, "csphud.log");
    FILE *f;
    if (fopen_s(&f, path, "a") != 0) return;
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fputc('\n', f);
    fclose(f);
}

// ---- module helpers
struct Range { uintptr_t lo, hi; bool has(uintptr_t p) const { return p >= lo && p < hi; } };

static IMAGE_NT_HEADERS *Nt(HMODULE m) {
    return (IMAGE_NT_HEADERS *)((BYTE *)m + ((IMAGE_DOS_HEADER *)m)->e_lfanew);
}
static Range ModuleRange(HMODULE m) {
    return { (uintptr_t)m, (uintptr_t)m + Nt(m)->OptionalHeader.SizeOfImage };
}
// Calls f(dwords, count) for every writable section of the module.
template <class F> static void ForEachWritableSection(HMODULE m, F f) {
    IMAGE_NT_HEADERS *nt = Nt(m);
    IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, s++)
        if (s->Characteristics & IMAGE_SCN_MEM_WRITE)
            f((uintptr_t *)((BYTE *)m + s->VirtualAddress), s->Misc.VirtualSize / sizeof(uintptr_t));
}

// cldll_func_t lives in hw.dll and holds client.dll's exported entry points in SDK order,
// so search hw.dll's writable data for the first four exports.
// (Do not call client's F(): in this build it takes engine-side pointers and dereferences them.)
static cldll_func_t *FindClFuncs(HMODULE hw, HMODULE client) {
    const char *names[4] = { "Initialize", "HUD_Init", "HUD_VidInit", "HUD_Redraw" };
    void *want[4];
    for (int i = 0; i < 4; i++)
        if (!(want[i] = (void *)GetProcAddress(client, names[i]))) return nullptr;
    cldll_func_t *found = nullptr;
    ForEachWritableSection(hw, [&](uintptr_t *p, size_t n) {
        for (size_t i = 0; !found && i + 4 <= n; i++)
            if (p[i] == (uintptr_t)want[0] && p[i + 1] == (uintptr_t)want[1] &&
                p[i + 2] == (uintptr_t)want[2] && p[i + 3] == (uintptr_t)want[3])
                found = (cldll_func_t *)&p[i];
    });
    return found;
}

// gEngfuncs is client.dll's copy (made in Initialize) of the engine's own table in hw.dll's data.
// In client.dll it sits inside a long run of pointers into hw.dll; its exact start is where the two
// copies stop matching when walked backwards from a shared block. This does not depend on how many
// functions the engine version has (Build 4554: 133, newer Steam-based engines: more).
static int gEngfuncsCandidates, gEngfuncsRun;
static cl_enginefunc_t *FindEngfuncs(HMODULE hw, HMODULE client) {
    const Range r = ModuleRange(hw);
    const size_t kAnchor = 40, kKey = 8;  // compare 8 entries starting 40 into the run
    cl_enginefunc_t *found = nullptr;
    gEngfuncsCandidates = 0;
    ForEachWritableSection(client, [&](uintptr_t *p, size_t n) {
        for (size_t i = 0; i < n;) {
            size_t j = i;
            while (j < n && r.has(p[j])) j++;
            if (j - i >= 100) {
                const size_t a = i + kAnchor;
                ForEachWritableSection(hw, [&](uintptr_t *q, size_t m) {
                    for (size_t k = kAnchor; k + kKey <= m; k++) {
                        if (q[k] != p[a] || memcmp(&q[k], &p[a], kKey * sizeof *p)) continue;
                        size_t back = 0, fwd = 0;
                        while (a - back > i && k - back > 0 && p[a - back - 1] == q[k - back - 1]) back++;
                        while (a + fwd < j && k + fwd < m && p[a + fwd] == q[k + fwd]) fwd++;
                        if (back + fwd < 100) continue;
                        gEngfuncsCandidates++;
                        gEngfuncsRun = (int)(back + fwd);
                        found = (cl_enginefunc_t *)&p[a - back];
                        return;
                    }
                });
            }
            i = j > i ? j : i + 1;
        }
    });
    return gEngfuncsCandidates == 1 ? found : nullptr;  // ambiguous: refuse rather than guess
}

// ---- engine's user-message hook list: a pointer in hw.dll's data to a heap-allocated chain of usermsg_t.
// Candidates are checked with VirtualQuery (cached per region) so arbitrary data is never dereferenced blindly.
static uintptr_t gQueryLo, gQueryHi;  // last VirtualQuery region; reset before each scan
static bool Readable(const void *p, size_t n) {
    uintptr_t &lo = gQueryLo, &hi = gQueryHi;
    static bool ok;
    uintptr_t a = (uintptr_t)p;
    if (a < lo || a + n > hi) {
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery(p, &mbi, sizeof mbi)) return false;
        lo = (uintptr_t)mbi.BaseAddress;
        hi = lo + mbi.RegionSize;
        ok = mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) &&
             (mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE));
        if (a + n > hi) return false;
    }
    return ok;
}

static bool ValidMsgName(const char *s) {
    int i = 0;
    for (; i < 16 && s[i]; i++)
        if (!((s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '_'))
            return false;
    return i > 0 && i < 16;
}

// The engine allocates and frees heap pages while loading, so a region found readable can vanish:
// every read goes through SEH; Readable() only skips obvious garbage cheaply.
static bool SafeRead(void *dst, const void *src, size_t n) {
    __try {
        memcpy(dst, src, n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Returns the chain length if p heads a valid list containing TeamScore, else 0.
static int ChainLength(const usermsg_t *p) {
    int len = 0;
    bool teamScore = false;
    usermsg_t node;
    for (; p && len < 1000; p = node.next, len++) {
        if (((uintptr_t)p & 3) || !Readable(p, sizeof node) || !SafeRead(&node, p, sizeof node) || !ValidMsgName(node.szName))
            return 0;
        teamScore |= !strcmp(node.szName, "TeamScore");
    }
    return teamScore && len < 1000 ? len : 0;
}

// The list head is the pointer with the longest valid chain (pointers into the middle see shorter chains).
static usermsg_t *FindUserMsgList(HMODULE hw) {
    usermsg_t *best = nullptr;
    int bestLen = 0;
    gQueryLo = gQueryHi = 0;
    ForEachWritableSection(hw, [&](uintptr_t *p, size_t n) {
        for (size_t i = 0; i < n; i++) {
            uintptr_t v = p[i];
            if (v < 0x10000 || (v & 3)) continue;
            int len = ChainLength((const usermsg_t *)v);
            if (len > bestLen) { bestLen = len; best = (usermsg_t *)v; }
        }
    });
    if (best) Log("user-message list: %d entries, head stored in hw.dll data", bestLen);
    return best;
}

// ---- hooks
static int HookVidInit(void) {
    int r = gOrigVidInit();
    gScreen.iSize = sizeof(gScreen);
    gEngfuncs->pfnGetScreenInfo(&gScreen);
    draw::Invalidate();  // GL context may have been recreated
    ResetIcons();        // sprite handles belong to the previous map
    ResetSpecBars();
    SpectateOnMapLoad();
    ResetRadar();
    return r;
}

static void HookCalcRefdef(ref_params_s *pp) {
    gOrigCalcRefdef(pp);
    if (gEngineThreadInitDone) SpectateOnView(pp);
}

// Engine API calls that must not race the engine thread. HUD_Frame runs every frame, menus included,
// so cvars and commands exist before a map is loaded (e.g. for exec csphud.cfg from the menu console).
static void EngineThreadInit() {
    if (gEngineThreadInitDone) return;
    RegisterBarCvars();
    RegisterTopbar();
    RegisterCommands();
    RegisterSpecBars();
    RegisterSpectate();
    RegisterRadar();
    HookMissingUserMsgs();
    gEngfuncs->Con_Printf("CSP HUD Reborn loaded (%dx%d). Type csp_help for commands.\n", gScreen.iWidth, gScreen.iHeight);
    gEngineThreadInitDone = true;
}

static void HookFrame(double time) {
    EngineThreadInit();
    UpdateSpecBars();
    gOrigFrame(time);
}

static int HookRedraw(float time, int intermission) {
    int r = gOrigRedraw(time, intermission);
    EngineThreadInit();
    draw::Begin();
    DrawRadar();
    DrawHealthBars();
    DrawTopbar();
    DrawSponsor();
    draw::End();
    return r;
}

static DWORD WINAPI InitThread(LPVOID) {
    HMODULE hw = nullptr, client = nullptr;
    for (int t = 0; t < 1200; t++, Sleep(100)) {  // up to 2 minutes for the engine to finish loading
        if (!hw) hw = GetModuleHandleA("hw.dll");
        if (!client) client = GetModuleHandleA("client.dll");
        if (!hw || !client) continue;
        if (!gClFuncs) gClFuncs = FindClFuncs(hw, client);
        if (!gEngfuncs) gEngfuncs = FindEngfuncs(hw, client);
        if (gClFuncs && gEngfuncs && gClFuncs->pHudRedrawFunc) break;
    }
    if (!gClFuncs || !gEngfuncs) {
        Log("init failed: hw=%p client=%p clfuncs=%p engfuncs=%p (candidates %d)", hw, client, gClFuncs, gEngfuncs, gEngfuncsCandidates);
        return 1;
    }
    Log("hw.dll=%p client.dll=%p clfuncs=hw+0x%X engfuncs=client+0x%X (%d pointers)", hw, client,
        (unsigned)((uintptr_t)gClFuncs - (uintptr_t)hw), (unsigned)((uintptr_t)gEngfuncs - (uintptr_t)client), gEngfuncsRun);

    // the client hooks its messages in HUD_Init, shortly after Initialize: retry until the list is there
    DWORD t0 = GetTickCount();
    usermsg_t *msgs = nullptr;
    for (int t = 0; t < 60 && !msgs; t++) {
        msgs = FindUserMsgList(hw);
        if (!msgs) Sleep(1000);
    }
    Log("user-message search took %lu ms, %d handlers swapped", GetTickCount() - t0, msgs ? HookUserMsgList(msgs) : 0);

    gScreen.iSize = sizeof(gScreen);
    gEngfuncs->pfnGetScreenInfo(&gScreen);
    gOrigVidInit = gClFuncs->pHudVidInitFunc;
    gOrigRedraw = gClFuncs->pHudRedrawFunc;
    gOrigFrame = gClFuncs->pHudFrame;
    gClFuncs->pHudVidInitFunc = HookVidInit;
    gClFuncs->pHudRedrawFunc = HookRedraw;
    if (gOrigFrame) gClFuncs->pHudFrame = HookFrame;
    gOrigCalcRefdef = gClFuncs->pCalcRefdef;
    if (gOrigCalcRefdef) gClFuncs->pCalcRefdef = HookCalcRefdef;
    Log("hooks installed, screen %dx%d", gScreen.iWidth, gScreen.iHeight);
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        gSelf = inst;
        DisableThreadLibraryCalls(inst);
        CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr);
    }
    return TRUE;
}
