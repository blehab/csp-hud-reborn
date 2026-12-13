// Top bar: [flag][team 1 name][score] [timer] [score][team 2 name][flag], centred at the top.
// Team 1 is CT and team 2 is T, as in the original HUD (csp_swap exchanges names, flags and series scores).
// Sizes are 1080p units multiplied by the same scale as the health bars.
#include "hud.h"
#include "draw.h"
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <algorithm>

namespace {
cvar_t *cvDraw, *cvName[2], *cvSeries[2], *cvY, *cvSponsor[3];  // sponsor: x, y, height
char gFlagPath[2][MAX_PATH];

const Color kShadow = { 0, 0, 0, 200 }, kWhite = { 255, 255, 255, 255 }, kEdge = { 0, 0, 0, 230 };
const Color kSide[2] = { { 15, 35, 85, 215 }, { 85, 15, 15, 215 } };
const Color kScoreBox[2] = { { 25, 70, 170, 235 }, { 170, 25, 25, 235 } };
const Color kTimerBox = { 0, 0, 0, 225 }, kBombBox = { 150, 0, 0, 235 };

int Px(float v, float s) { return (int)lroundf(v * s); }

void ShadowText(FontId f, float x, float y, const char *s, Color c, float off, int maxW = 0) {
    draw::Text(f, x + off, y + off, s, kShadow, maxW);
    draw::Text(f, x, y, s, c, maxW);
}

void CenteredText(FontId f, float cx, float y, float h, const char *s, Color c, float off) {
    ShadowText(f, cx - draw::TextWidth(f, s) / 2.0f, y + (h - draw::FontHeight(f)) / 2.0f, s, c, off);
}

bool FileExists(const char *p) {
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

// Folder of csphud.dll, with a trailing backslash (csphud.exe writes the flags there).
void DllDir(char *out) {
    HMODULE self;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&DllDir, &self);
    GetModuleFileNameA(self, out, MAX_PATH);
    *(strrchr(out, '\\') + 1) = 0;
}

// Absolute path as given; otherwise next to csphud.dll, then the game's dj\ (original HUD files), then cstrike\.
bool ResolvePath(const char *arg, char *out) {
    if (strchr(arg, ':') || arg[0] == '\\') {
        strcpy_s(out, MAX_PATH, arg);
        return FileExists(out);
    }
    char dll[MAX_PATH], game[MAX_PATH];
    DllDir(dll);
    GetModuleFileNameA(nullptr, game, MAX_PATH);  // hl.exe
    *(strrchr(game, '\\') + 1) = 0;
    const char *fmts[] = { "%s%s", "%sdj\\%s", "%scstrike\\%s" };
    const char *bases[] = { dll, game, game };
    for (int i = 0; i < 3; i++) {
        snprintf(out, MAX_PATH, fmts[i], bases[i], arg);
        for (char *c = out; *c; c++) if (*c == '/') *c = '\\';
        if (FileExists(out)) return true;
    }
    return false;
}

// Console argument 1 -> resolved path, or nullptr after printing usage / not found.
const char *ImageArg(const char *cmd, char *path) {
    if (gEngfuncs->Cmd_Argc() < 2) {
        gEngfuncs->Con_Printf("Usage: %s <image file>  (PNG/JPG/BMP, e.g. flags/Serbia.png)\n", cmd);
        return nullptr;
    }
    if (!ResolvePath(gEngfuncs->Cmd_Argv(1), path)) {
        gEngfuncs->Con_Printf("Error - File '%s' not found\n", gEngfuncs->Cmd_Argv(1));
        return nullptr;
    }
    return path;
}
// A flag by country name, as in csp_flags: "Serbia", "Bosnia and Herzegovina" -> flags\Bosnia-and-Herzegovina.png
bool ResolveFlagName(const char *name, char *out) {
    char file[MAX_PATH];
    snprintf(file, sizeof file, "flags\\%s.png", name);
    for (char *c = file + 6; *c; c++) if (*c == ' ') *c = '-';
    return ResolvePath(file, out);
}

void SetFlag(int team) {
    const char *cmd = team ? "csp_set_team_2_flag" : "csp_set_team_1_flag";
    if (gEngfuncs->Cmd_Argc() < 2) {
        gEngfuncs->Con_Printf("Usage: %s <country | image file>  (e.g. Serbia, or flags/Serbia.png; list: csp_flags)\n", cmd);
        return;
    }
    const char *arg = gEngfuncs->Cmd_Argv(1);
    char path[MAX_PATH];
    if (!ResolvePath(arg, path) && !ResolveFlagName(arg, path)) {
        gEngfuncs->Con_Printf("Error - Flag or file '%s' not found (csp_flags lists the flags)\n", arg);
        return;
    }
    strcpy_s(gFlagPath[team], path);
    draw::RequestImage((ImageId)(IMAGE_FLAG_1 + team), path);
}

// Lists the flags shipped with csphud.exe (and any PNG added to that folder).
void ListFlags() {
    char pattern[MAX_PATH];
    DllDir(pattern);
    strcat_s(pattern, "flags\\*.png");
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        gEngfuncs->Con_Printf("No flags folder next to csphud.dll. Run csphud.exe again to write it.\n");
        return;
    }
    char line[256] = "";
    int n = 0;
    do {
        *strrchr(fd.cFileName, '.') = 0;
        if (strlen(line) + strlen(fd.cFileName) + 2 > 100) {
            gEngfuncs->Con_Printf("%s\n", line);
            line[0] = 0;
        }
        strcat_s(line, fd.cFileName);
        strcat_s(line, "  ");
        n++;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    gEngfuncs->Con_Printf("%s\n%d flags. Use: csp_set_team_1_flag Serbia\n", line, n);
}
void SetFlag1() { SetFlag(0); }
void SetFlag2() { SetFlag(1); }
void SetSponsor() {
    char path[MAX_PATH];
    if (ImageArg("csp_set_sponsor", path)) draw::RequestImage(IMAGE_SPONSOR, path);
}

// Exchanges two cvar strings immediately (copies first: Cvar_Set frees the old string).
void SwapCvars(cvar_t *a, cvar_t *b) {
    char sa[128], sb[128];
    strcpy_s(sa, a->string);
    strcpy_s(sb, b->string);
    gEngfuncs->Cvar_Set(a->name, sb);
    gEngfuncs->Cvar_Set(b->name, sa);
}

void Swap() {
    SwapCvars(cvName[0], cvName[1]);
    SwapCvars(cvSeries[0], cvSeries[1]);
    char tmp[MAX_PATH];
    strcpy_s(tmp, gFlagPath[0]);
    strcpy_s(gFlagPath[0], gFlagPath[1]);
    strcpy_s(gFlagPath[1], tmp);
    draw::RequestImage(IMAGE_FLAG_1, gFlagPath[0]);
    draw::RequestImage(IMAGE_FLAG_2, gFlagPath[1]);
    gEngfuncs->Con_Printf("Teams swapped.\n");
}
}  // namespace

void RegisterTopbar() {
    cvDraw = gEngfuncs->pfnRegisterVariable("csp_draw_topbar", "1", 0);
    cvName[0] = gEngfuncs->pfnRegisterVariable("csp_team_1_name", "Team 1", 0);
    cvName[1] = gEngfuncs->pfnRegisterVariable("csp_team_2_name", "Team 2", 0);
    cvSeries[0] = gEngfuncs->pfnRegisterVariable("csp_team_1_score", "0", 0);
    cvSeries[1] = gEngfuncs->pfnRegisterVariable("csp_team_2_score", "0", 0);
    cvY = gEngfuncs->pfnRegisterVariable("csp_topbar_ypos", "0", 0);
    gEngfuncs->pfnRegisterVariable("csp_c4timer", "35", 0);
    gEngfuncs->pfnAddCommand("csp_set_team_1_flag", SetFlag1);
    gEngfuncs->pfnAddCommand("csp_set_team_2_flag", SetFlag2);
    gEngfuncs->pfnAddCommand("csp_swap", Swap);
    gEngfuncs->pfnAddCommand("csp_set_sponsor", SetSponsor);
    gEngfuncs->pfnAddCommand("csp_flags", ListFlags);
    cvSponsor[0] = gEngfuncs->pfnRegisterVariable("csp_sponsor_xpos", "0", 0);
    cvSponsor[1] = gEngfuncs->pfnRegisterVariable("csp_sponsor_ypos", "0", 0);
    cvSponsor[2] = gEngfuncs->pfnRegisterVariable("csp_sponsor_height", "60", 0);
}

// Sponsor image: height csp_sponsor_height (1080p units), bottom-left by default.
void DrawSponsor() {
    const float aspect = draw::ImageAspect(IMAGE_SPONSOR);
    if (aspect <= 0 || !cvSponsor[2]) return;
    const float s = HudScale(), h = cvSponsor[2]->value * s, w = h * aspect;
    const float x = cvSponsor[0]->value != 0 ? cvSponsor[0]->value : Px(10, s);
    const float y = cvSponsor[1]->value != 0 ? cvSponsor[1]->value : gScreen.iHeight - h - Px(10, s);
    draw::Image(IMAGE_SPONSOR, x, y, w, h);
}

void DrawTopbar() {
    if (!cvDraw || cvDraw->value == 0) return;
    const float s = HudScale();
    draw::SetFontSize(FONT_TEAM, Px(26, s), true);
    draw::SetFontSize(FONT_SCORE, Px(34, s), true);
    draw::SetFontSize(FONT_TIMER, Px(32, s), true);

    const float total = (float)Px(820, s), h = (float)Px(60, s), timerW = (float)Px(140, s);
    const float sideW = (total - timerW) / 2, scoreW = (float)Px(70, s), flagW = (float)Px(64, s), pad = (float)Px(10, s);
    const float x0 = (gScreen.iWidth - total) / 2, y = cvY->value, off = std::max(1.0f, roundf(1.5f * s));
    const float t = std::max(1.0f, roundf(s));

    for (int side = 0; side < 2; side++) {
        const float sx = side ? x0 + sideW + timerW : x0;
        draw::Rect(sx, y, sideW, h, kSide[side]);
        // outer edge: flag; inner edge (next to the timer): round score
        const float flagX = side ? sx + sideW - pad - flagW : sx + pad;
        const float scoreX = side ? sx : sx + sideW - scoreW;
        bool flag = draw::Image((ImageId)(IMAGE_FLAG_1 + side), flagX, y + pad / 2, flagW, h - pad);
        draw::Rect(scoreX, y, scoreW, h, kScoreBox[side]);
        char score[8];
        snprintf(score, sizeof score, "%d", gTeamScore[side ? TEAM_T : TEAM_CT]);
        CenteredText(FONT_SCORE, scoreX + scoreW / 2, y, h, score, kWhite, off);

        const float nameL = side ? scoreX + scoreW + pad : (flag ? flagX + flagW + pad : sx + pad);
        const float nameR = side ? (flag ? flagX - pad : sx + sideW - pad) : scoreX - pad;
        const int maxW = (int)(nameR - nameL), nameW = std::min(draw::TextWidth(FONT_TEAM, cvName[side]->string), maxW);
        const float nx = side ? nameL : nameR - nameW;  // names hug the score boxes
        ShadowText(FONT_TEAM, nx, y + (h - draw::FontHeight(FONT_TEAM)) / 2, cvName[side]->string, kWhite, off, maxW);
    }

    // timer: counts down to gRoundEnd, frozen after the round ends, red while the bomb ticks
    const float tx = x0 + sideW;
    draw::Rect(tx, y, timerW, h, gBombPlanted ? kBombBox : kTimerBox);
    char timer[16] = "--:--";
    if (gRoundEnd > 0) {
        float left = gFrozenLeft >= 0 ? gFrozenLeft : std::max(0.0f, gRoundEnd - gEngfuncs->GetClientTime());
        int secs = (int)ceilf(left);
        snprintf(timer, sizeof timer, "%d:%02d", secs / 60, secs % 60);
    }
    CenteredText(FONT_TIMER, tx + timerW / 2, y, h, timer, kWhite, off);
    draw::Frame(x0, y, total, h, t, kEdge);

    // series (maps) score under the timer, only when set
    if (cvSeries[0]->value != 0 || cvSeries[1]->value != 0) {
        char series[32];
        snprintf(series, sizeof series, "%s - %s", cvSeries[0]->string, cvSeries[1]->string);
        const float sh = (float)Px(30, s);
        draw::Rect(tx, y + h, timerW, sh, kTimerBox);
        CenteredText(FONT_TEAM, tx + timerW / 2, y + h, sh, series, kWhite, off);
    }
}
