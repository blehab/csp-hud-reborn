// Hides the black spectator bars of CS 1.6 and their status text (VGUI2 panels of the
// spectator GUI) without editing resource/UI/Spectator.res, which some clients rewrite at every launch.
#include "hud.h"
#include <windows.h>
#include <cstring>

namespace {
typedef void *(*CreateInterfaceFn)(const char *, int *);
typedef unsigned VPANEL;

// IPanel (VGUI_Panel007) slots, checked in vgui2.dll of Build 4554 and of a newer Steam-based client
// (slot 0 is the destructor; each slot forwards to VPanel with the expected argument count).
enum { P_SETVISIBLE = 14, P_ISVISIBLE = 15, P_GETCHILDCOUNT = 17, P_GETCHILD = 18, P_GETNAME = 36 };
const int kEngineVGuiGetPanel = 1;  // IEngineVGui (VEngineVGui001): slot 0 destructor, 1 GetPanel(type)
const int kPanelRoot = 0;

template <class R, class... A> R VCall(void *obj, int slot, A... a) {
    using Fn = R(__thiscall *)(void *, A...);
    return ((Fn)(*(void ***)obj)[slot])(obj, a...);
}

void *Interface(const char *module, const char *name) {
    HMODULE m = GetModuleHandleA(module);
    auto create = m ? (CreateInterfaceFn)GetProcAddress(m, "CreateInterface") : nullptr;
    return create ? create(name, nullptr) : nullptr;
}

bool ContainsNoCase(const char *s, const char *sub) {
    for (; *s; s++)
        if (!_strnicmp(s, sub, strlen(sub))) return true;
    return false;
}

// The bars, the status text in the top-right corner (team counts, round timer, map name) and the
// followed player's name at the bottom (the HUD marks that player itself).
const char *const kHidden[] = {
    "TopBar", "BottomBar", "bottombarblank", "CTScoreLabel", "CTScoreValue", "TERScoreLabel",
    "TERScoreValue", "DividerBar", "timerimage", "timerlabel", "extrainfo", "playerlabel",
};
const int kMaxBars = 64;

cvar_t *cvHide;
void *gPanel;  // IPanel
VPANEL gBars[kMaxBars];
int gBarCount;
bool gSearched, gHidden;

bool IsHiddenName(const char *name) {
    for (const char *h : kHidden)
        if (!strcmp(name, h)) return true;
    return false;
}

void Collect(VPANEL p, const char *parentName, int depth) {
    if (!p || depth > 16 || gBarCount >= kMaxBars) return;
    const char *name = VCall<const char *>(gPanel, P_GETNAME, p);
    if (!name) name = "";
    if (parentName && ContainsNoCase(parentName, "spec") && IsHiddenName(name)) gBars[gBarCount++] = p;
    int n = VCall<int>(gPanel, P_GETCHILDCOUNT, p);
    if (n < 0 || n > 1024) return;
    for (int i = 0; i < n; i++) Collect(VCall<VPANEL>(gPanel, P_GETCHILD, p, i), name, depth + 1);
}
}  // namespace

void RegisterSpecBars() { cvHide = gEngfuncs->pfnRegisterVariable("csp_hide_specbars", "1", 0); }

void ResetSpecBars() {
    gSearched = false;
    gBarCount = 0;
}

// Engine thread, every frame (VGUI paints after the client frame, so the bars never flash).
void UpdateSpecBars() {
    if (!cvHide) return;
    if (!gSearched) {
        gSearched = true;
        gPanel = Interface("vgui2.dll", "VGUI_Panel007");
        void *engineVGui = Interface("hw.dll", "VEngineVGui001");
        if (gPanel && engineVGui) Collect(VCall<VPANEL>(engineVGui, kEngineVGuiGetPanel, kPanelRoot), nullptr, 0);
        Log("spectator bars: %d panels found", gBarCount);
    }
    const bool hide = cvHide->value != 0;
    if (!hide && !gHidden) return;  // never touch the bars unless we hid them
    for (int i = 0; i < gBarCount; i++)
        if (VCall<bool>(gPanel, P_ISVISIBLE, gBars[i]) == hide) VCall<void>(gPanel, P_SETVISIBLE, gBars[i], !hide);
    gHidden = hide;
}
