// Health bars: up to 5 per team. Sizes are designed for 1080p and multiplied by csp_scale
// (0 = ScreenHeight / 1080). Positions are the csp_ct_N / csp_t_N cvars (dj_* in the original HUD);
// 0 means automatic placement.
#include "hud.h"
#include "draw.h"
#include <cstdio>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <string>
#include <unordered_map>

namespace {
cvar_t *cvDraw, *cvScale, *cvPos[2][5][2];  // [side CT/T][slot][x/y]

// ---- HUD sprites from sprites/hud.txt (640 entries): d_<weapon>, c4, defuser
struct Icon { int hspr = 0; wrect_t rc = {}; };
std::unordered_map<std::string, Icon> gIcons;  // cleared on VidInit: sprite handles are per map
client_sprite_t *gSpriteList;
int gSpriteCount;

const Icon &FindIcon(const char *name) {
    auto it = gIcons.find(name);
    if (it != gIcons.end()) return it->second;
    if (!gSpriteList) gSpriteList = gEngfuncs->pfnSPR_GetList("sprites/hud.txt", &gSpriteCount);
    Icon icon;
    for (int i = 0; i < gSpriteCount; i++)
        if (gSpriteList[i].iRes == 640 && !strcmp(gSpriteList[i].szName, name)) {
            char path[96];
            snprintf(path, sizeof path, "sprites/%s.spr", gSpriteList[i].szSprite);
            icon.hspr = gEngfuncs->pfnSPR_Load(path);
            icon.rc = gSpriteList[i].rc;
            break;
        }
    return gIcons[name] = icon;  // also caches misses (hspr 0)
}

// "models/p_ak47.mdl" -> "d_ak47"; names that differ from the model follow the original HUD's table.
bool WeaponIconName(int idx, char *out, size_t n) {
    cl_entity_s *e = gEngfuncs->GetEntityByIndex(idx);
    if (!e) return false;
    model_s *m = gEngfuncs->hudGetModelByIndex(EntInt(e, ENT_WEAPONMODEL));
    if (!m) return false;
    const char *base = strrchr(m->name, '/');
    base = base ? base + 1 : m->name;
    if (strncmp(base, "p_", 2) != 0) return false;
    char w[32];
    strncpy_s(w, base + 2, _TRUNCATE);
    if (char *dot = strchr(w, '.')) *dot = 0;
    if (strstr(w, "shield")) return false;
    if (!strcmp(w, "c4")) {  // holding the bomb: the HUD's own C4 icon (there is no d_c4)
        strcpy_s(out, n, "c4");
        return true;
    }
    const char *icon = strstr(w, "nade") || strstr(w, "flashbang") ? "grenade" : !strcmp(w, "mp5") ? "mp5navy" : w;
    snprintf(out, n, "d_%s", icon);
    return true;
}

// Draws an icon scaled to height targetH, vertically centred on cy; returns its drawn width.
float DrawIcon(const Icon &ic, float x, float cy, float targetH, bool fromRight, Color c) {
    float iw = (float)(ic.rc.right - ic.rc.left), ih = (float)(ic.rc.bottom - ic.rc.top);
    if (!ic.hspr || ih <= 0) return 0;
    float k = targetH / ih;
    draw::Sprite(ic.hspr, ic.rc, fromRight ? x - iw * k : x, cy - targetH / 2, k, c);
    return iw * k;
}

const Color kBg = { 0, 0, 0, 170 }, kEdge = { 0, 0, 0, 230 }, kGloss = { 255, 255, 255, 22 };
const Color kShadow = { 0, 0, 0, 200 }, kText = { 255, 255, 255, 255 }, kDeadText = { 150, 150, 150, 255 };
const Color kFollowed = { 255, 200, 40, 255 };
const Color kTeamDark[3] = { {}, { 20, 45, 100, 230 }, { 100, 20, 20, 230 } };
const Color kTeamFill[3] = { {}, { 40, 110, 240, 220 }, { 220, 40, 40, 220 } };

int Px(float v, float s) { return (int)lroundf(v * s); }

void ShadowText(FontId f, float x, float y, const char *s, Color c, float off, int maxW = 0) {
    draw::Text(f, x + off, y + off, s, kShadow, maxW);
    draw::Text(f, x, y, s, c, maxW);
}

void DrawBar(int idx, const char *name, Team team, float x, float y, float s) {
    const PlayerState &p = gPlayers[idx];
    const int w = Px(300, s), h = Px(48, s), sq = Px(60, s), pad = Px(8, s);  // sq fits "100"
    const float t = std::max(1.0f, roundf(s)), off = std::max(1.0f, roundf(1.5f * s));
    const bool dead = (p.attrib & ATTR_DEAD) || p.health <= 0;
    const bool left = x + w / 2 < gScreen.iWidth / 2;  // square on the outer edge, mirrored per side
    const float sqX = left ? x : x + w - sq, areaX = left ? x + sq : x, areaW = (float)(w - sq);

    draw::Rect(x, y, (float)w, (float)h, kBg);
    draw::Rect(sqX, y, (float)sq, (float)h, kTeamDark[team]);
    if (!dead) {
        float fw = areaW * std::min(p.health, 100) / 100.0f;
        draw::Rect(left ? areaX : areaX + areaW - fw, y, fw, (float)h, kTeamFill[team]);
    }
    draw::Rect(x, y, (float)w, h / 2.0f, kGloss);
    draw::Frame(x, y, (float)w, (float)h, t, kEdge);
    if (idx == gSpecTarget) {  // the player the camera follows
        const float m = std::max(3.0f, roundf(4.0f * s));
        draw::Frame(x - m, y - m, w + 2 * m, h + 2 * m, m, kFollowed);
    }

    char hp[8];
    snprintf(hp, sizeof hp, "%d", dead ? 0 : p.health);
    float ty = y + (h - draw::FontHeight(FONT_HP)) / 2.0f;
    ShadowText(FONT_HP, sqX + (sq - draw::TextWidth(FONT_HP, hp)) / 2.0f, ty, hp, dead ? kDeadText : kText, off);

    int maxW = (int)areaW - 2 * pad;
    int nameW = std::min(draw::TextWidth(FONT_NAME, name), maxW);
    float nx = left ? areaX + pad : areaX + areaW - pad - nameW;
    ShadowText(FONT_NAME, nx, y + (h - draw::FontHeight(FONT_NAME)) / 2.0f, name, dead ? kDeadText : kText, off, maxW);

    // icons outside the bar, on the side facing the screen centre: weapon, then C4 / defuse kit
    if (dead) return;
    const float gap = (float)pad, cy = y + h / 2.0f;
    float ix = left ? x + w + gap : x - gap;
    char weapon[40];
    if (WeaponIconName(idx, weapon, sizeof weapon)) {
        const bool c4 = !strcmp(weapon, "c4");
        float iw = DrawIcon(FindIcon(weapon), ix, cy, h * (c4 ? 0.6f : 0.5f), !left, c4 ? Color{ 255, 70, 70, 255 } : Color{ 255, 255, 255, 255 });
        ix += left ? iw + gap : -(iw + gap);
    }
    if (p.attrib & ATTR_BOMB) DrawIcon(FindIcon("c4"), ix, cy, h * 0.6f, !left, { 255, 70, 70, 255 });
    else if (p.attrib & ATTR_DEFKIT) DrawIcon(FindIcon("defuser"), ix, cy, h * 0.6f, !left, { 80, 200, 255, 255 });
}
}  // namespace

void ResetIcons() { gIcons.clear(); }

float HudScale() { return cvScale && cvScale->value > 0 ? cvScale->value : gScreen.iHeight / 1080.0f; }

void RegisterBarCvars() {
    cvDraw = gEngfuncs->pfnRegisterVariable("csp_draw_healthbars", "1", 0);
    cvScale = gEngfuncs->pfnRegisterVariable("csp_scale", "0", 0);
    char n[32];
    for (int side = 0; side < 2; side++)
        for (int i = 0; i < 5; i++)
            for (int a = 0; a < 2; a++) {
                snprintf(n, sizeof n, "csp_%s_%d_%cpos", side ? "t" : "ct", i + 1, a ? 'y' : 'x');
                cvPos[side][i][a] = gEngfuncs->pfnRegisterVariable(n, "0", 0);
            }
}

void DrawHealthBars() {
    if (!cvDraw || cvDraw->value == 0) return;
    const float s = HudScale();
    draw::SetFontSize(FONT_NAME, Px(24, s), false);
    draw::SetFontSize(FONT_HP, Px(24, s), true);

    int slot[3] = {};
    const int maxClients = std::min(gEngfuncs->GetMaxClients(), kMaxPlayers);
    for (int i = 1; i <= maxClients; i++) {
        Team team = gPlayers[i].team;
        if (team == TEAM_NONE || slot[team] >= 5) continue;
        PlayerInfoBuf pb = {};
        const hud_player_info_t &info = pb.info;
        gEngfuncs->pfnGetPlayerInfo(i, &pb.info);
        if (!info.name || !info.name[0]) continue;

        int side = team == TEAM_T, n = slot[team]++;
        float x = cvPos[side][n][0]->value, y = cvPos[side][n][1]->value;
        if (x == 0) x = side ? gScreen.iWidth - (float)Px(310, s) : (float)Px(10, s);
        // lower part of the screen, like the classic HLTV HUD: the 5-slot block ends at 88% of the height
        if (y == 0) y = gScreen.iHeight * 0.88f - Px(48, s) - 4 * Px(60, s) + n * (float)Px(60, s);
        DrawBar(i, info.name, team, x, y, s);
    }
}
