// Radar: the whole map from the game's own overview files (overviews/<map>.txt + image, the ones CS uses
// for its overview spectator mode), with players, grenades and the bomb.
#include "hud.h"
#include "draw.h"
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <cmath>
#include <algorithm>

int gMaxEntities = 1024;

namespace {
cvar_t *cvDraw, *cvSize, *cvX, *cvY, *cvNames;

struct Overview {
    bool ok = false;
    float zoom = 1, ox = 0, oy = 0;
    bool rotated = false;
} gOv;
char gLevel[96];

enum Kind { K_NONE, K_HE, K_FLASH, K_SMOKE, K_C4, K_BACKPACK, K_UNKNOWN };
Kind gModelKind[1024];  // by model index, K_UNKNOWN until looked up; reset per map

// Per entity index: recent positions (the flight trail) and when a smoke grenade stopped moving.
const int kTrail = 12;
struct Track {
    int model = 0;
    float stillSince = 0, lastSample = 0;
    float x = 0, y = 0;  // last position, for the stillness test
    int count = 0;       // samples in pos, newest last
    float pos[kTrail][2];
};
Track gTrack[2048];int gDrawn[K_UNKNOWN + 1], gClouds;  // objects drawn in the last frame, for csp_debug

const Color kTeam[3] = { {}, { 70, 140, 255, 255 }, { 240, 60, 50, 255 } };
const Color kTeamDead[3] = { {}, { 70, 140, 255, 170 }, { 240, 60, 50, 170 } };
const Color kOutline = { 0, 0, 0, 220 }, kGold = { 255, 200, 40, 255 }, kWhite = { 255, 255, 255, 255 };

int Px(float v, float s) { return (int)lroundf(v * s); }

// ---- overview files
bool FileExists(const char *p) {
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

// A game-relative path ("overviews/de_dust2.txt") in the mod, its _downloads folder or valve\.
bool GameFile(const char *rel, char *out) {
    char root[MAX_PATH];
    GetModuleFileNameA(nullptr, root, MAX_PATH);  // hl.exe
    *(strrchr(root, '\\') + 1) = 0;
    const char *mod = gEngfuncs->pfnGetGameDirectory ? gEngfuncs->pfnGetGameDirectory() : "cstrike";
    const char *dirs[3][2] = { { mod, "" }, { mod, "_downloads" }, { "valve", "" } };
    for (auto &d : dirs) {
        snprintf(out, MAX_PATH, "%s%s%s\\%s", root, d[0], d[1], rel);
        for (char *c = out; *c; c++) if (*c == '/') *c = '\\';
        if (FileExists(out)) return true;
    }
    return false;
}

// Reads ZOOM, ORIGIN, ROTATED and the first layer's IMAGE from an overview description file.
bool ParseOverview(const char *path, char *image) {
    FILE *f;
    if (fopen_s(&f, path, "rb") != 0) return false;
    char text[8192] = {};
    fread(text, 1, sizeof text - 1, f);
    fclose(f);
    char *tok[512];
    int n = 0;
    for (char *p = text; *p && n < 512;) {
        while (*p && (isspace((unsigned char)*p) || *p == '{' || *p == '}')) p++;
        if (!*p) break;
        if (p[0] == '/' && p[1] == '/') { while (*p && *p != '\n') p++; continue; }
        if (*p == '"') {
            tok[n++] = ++p;
            while (*p && *p != '"') p++;
        } else {
            tok[n++] = p;
            while (*p && !isspace((unsigned char)*p)) p++;
        }
        if (*p) *p++ = 0;
    }
    image[0] = 0;
    for (int i = 0; i < n; i++) {
        if (!_stricmp(tok[i], "ZOOM") && i + 1 < n) gOv.zoom = (float)atof(tok[i + 1]);
        else if (!_stricmp(tok[i], "ORIGIN") && i + 2 < n) { gOv.ox = (float)atof(tok[i + 1]); gOv.oy = (float)atof(tok[i + 2]); }
        else if (!_stricmp(tok[i], "ROTATED") && i + 1 < n) gOv.rotated = atoi(tok[i + 1]) != 0;
        else if (!_stricmp(tok[i], "IMAGE") && i + 1 < n && !image[0]) strcpy_s(image, MAX_PATH, tok[i + 1]);
    }
    return gOv.zoom > 0 && image[0];
}

void LoadOverview() {
    const char *level = gEngfuncs->pfnGetLevelName ? gEngfuncs->pfnGetLevelName() : nullptr;
    if (!level || !level[0] || !strcmp(level, gLevel)) return;
    strcpy_s(gLevel, level);
    gOv = Overview();
    for (Kind &k : gModelKind) k = K_UNKNOWN;
    draw::RequestImage(IMAGE_RADAR, "");

    char map[64], txt[MAX_PATH], image[MAX_PATH], imagePath[MAX_PATH];
    const char *base = strrchr(level, '/');
    strcpy_s(map, base ? base + 1 : level);
    if (char *dot = strrchr(map, '.')) *dot = 0;
    snprintf(txt, sizeof txt, "overviews/%s.txt", map);
    char txtPath[MAX_PATH];
    if (!GameFile(txt, txtPath) || !ParseOverview(txtPath, image) || !GameFile(image, imagePath)) {
        Log("radar: no overview for %s", map);
        return;
    }
    draw::RequestImage(IMAGE_RADAR, imagePath, true);
    gOv.ok = true;
    Log("radar: %s zoom %.2f origin %.0f %.0f rotated %d", map, gOv.zoom, gOv.ox, gOv.oy, gOv.rotated);
}

// World position -> overview image coordinates (0..1). Same layout as the HL SDK's
// CHudSpectator::DrawOverviewLayer: a 4:3 image spanning 4096/zoom units each way from ORIGIN.
void WorldToImage(float wx, float wy, float &u, float &v) {
    const float half = 4096.0f / gOv.zoom, halfA = half / (4.0f / 3.0f);
    if (gOv.rotated) {
        u = (wx - (gOv.ox - half)) / (2 * half);
        v = (gOv.oy + halfA - wy) / (2 * halfA);
    } else {
        u = (gOv.oy + half - wy) / (2 * half);
        v = (gOv.ox + halfA - wx) / (2 * halfA);
    }
}

Kind ModelKind(int index) {
    if (index <= 0 || index >= 1024) return K_NONE;
    if (gModelKind[index] != K_UNKNOWN) return gModelKind[index];
    Kind k = K_NONE;
    if (model_s *m = gEngfuncs->hudGetModelByIndex(index)) {
        if (strstr(m->name, "w_hegrenade")) k = K_HE;
        else if (strstr(m->name, "w_flashbang")) k = K_FLASH;
        else if (strstr(m->name, "w_smokegrenade")) k = K_SMOKE;
        else if (strstr(m->name, "w_c4")) k = K_C4;
        else if (strstr(m->name, "w_backpack")) k = K_BACKPACK;
    }
    return gModelKind[index] = k;
}

struct View {  // where the visible part of the overview sits on screen
    float x, y, w, h, u0, v0, u1, v1, pxPerUnit;
    bool ToScreen(const float *world, float &sx, float &sy) const {
        float u, v;
        WorldToImage(world[0], world[1], u, v);
        sx = x + (u - u0) / (u1 - u0) * w;
        sy = y + (v - v0) / (v1 - v0) * h;
        return sx >= x && sx <= x + w && sy >= y && sy <= y + h;
    }
};

void ShadowText(float x, float y, const char *s, Color c) {
    draw::Text(FONT_RADAR, x + 1, y + 1, s, { 0, 0, 0, 220 });
    draw::Text(FONT_RADAR, x, y, s, c);
}

// Updates the entity's trail and stillness; returns true once a smoke grenade has lain still for a second.
bool UpdateTrack(int i, int model, const float *o, float now) {
    Track &t = gTrack[i];
    if (t.model != model || now < t.lastSample) { t = Track(); t.model = model; t.stillSince = now; t.x = o[0]; t.y = o[1]; }
    if (fabsf(t.x - o[0]) > 1 || fabsf(t.y - o[1]) > 1) { t.x = o[0]; t.y = o[1]; t.stillSince = now; }
    if (now - t.lastSample >= 0.04f) {
        if (t.count == kTrail) { memmove(t.pos, t.pos + 1, sizeof t.pos[0] * (kTrail - 1)); t.count--; }
        t.pos[t.count][0] = o[0]; t.pos[t.count][1] = o[1]; t.count++;
        t.lastSample = now;
    }
    return now - t.stillSince > 1.0f;
}

// Fading line through the entity's recent positions.
void DrawTrail(const View &vw, int i, Color c, float width) {
    const Track &t = gTrack[i];
    for (int k = 1; k < t.count; k++) {
        float x0, y0, x1, y1;
        vw.ToScreen(t.pos[k - 1], x0, y0);
        vw.ToScreen(t.pos[k], x1, y1);
        c.a = (unsigned char)(40 + 180 * k / t.count);
        draw::Line(x0, y0, x1, y1, width, c);
    }
}

void IconLetter(float cx, float cy, const char *letter, Color c) {
    draw::Text(FONT_ICON, cx - draw::TextWidth(FONT_ICON, letter) / 2.0f, cy - draw::FontHeight(FONT_ICON) / 2.0f, letter, c);
}

// Grenades and the bomb. Layer 0 (under the players): smoke clouds. Layer 1 (on top): everything that moves,
// each type with its own shape, colour and letter so they cannot be confused:
//   HE: orange diamond "H"   flash: yellow burst "F"   smoke: grey circle "S"   C4: blinking red square
void DrawObjects(const View &vw, int frameMsg, float now, float s, int layer) {
    const int first = std::min(gEngfuncs->GetMaxClients(), kMaxPlayers) + 1;
    const int last = std::min(gMaxEntities, 2047);
    const float r = std::max(5.0f, 6.5f * s), ot = std::max(1.5f, 1.3f * s);  // icon radius, outline
    const Color kHE = { 255, 105, 20, 255 }, kFlash = { 255, 230, 60, 255 }, kSmoke = { 205, 205, 205, 255 }, kInk = { 20, 20, 20, 255 };
    if (layer == 0) { memset(gDrawn, 0, sizeof gDrawn); gClouds = 0; }
    for (int i = first; i <= last; i++) {
        cl_entity_s *e = gEngfuncs->GetEntityByIndex(i);
        if (!e || EntInt(e, ENT_MESSAGENUM) != frameMsg) continue;  // not in the current snapshot
        const int model = EntInt(e, ENT_MODELINDEX);
        const Kind kind = ModelKind(model);
        if (kind == K_NONE) continue;
        const float *o = EntVec(e, ENT_ORIGIN);
        float sx, sy;
        if (!vw.ToScreen(o, sx, sy)) continue;
        if (layer == 0) {
            const bool still = UpdateTrack(i, model, o, now);
            gDrawn[kind]++;
            if (kind == K_SMOKE && still) {  // landed: the cloud (CS smoke covers roughly 300 units across)
                const float cloud = std::max(r * 2, 150 * vw.pxPerUnit);
                gClouds++;
                draw::Circle(sx, sy, cloud, { 190, 190, 190, 140 });
                draw::Ring(sx, sy, cloud, std::max(1.0f, s), { 240, 240, 240, 220 });
                IconLetter(sx, sy, "S", { 60, 60, 60, 230 });
            }
            continue;
        }
        const bool still = now - gTrack[i].stillSince > 1.0f;
        switch (kind) {
        case K_HE:
            DrawTrail(vw, i, kHE, std::max(1.5f, 1.5f * s));
            draw::Diamond(sx, sy, r * 1.45f + ot, kOutline);
            draw::Diamond(sx, sy, r * 1.45f, kHE);
            IconLetter(sx, sy, "H", kInk);
            break;
        case K_FLASH:
            DrawTrail(vw, i, kFlash, std::max(1.5f, 1.5f * s));
            for (int k = 0; k < 8; k++) {  // burst rays
                const float a = k * 0.7853982f, c = cosf(a), d = sinf(a);
                draw::Line(sx + c * r * 0.6f, sy + d * r * 0.6f, sx + c * r * 1.7f, sy + d * r * 1.7f, std::max(1.5f, 1.4f * s), kFlash);
            }
            draw::Circle(sx, sy, r + ot, kOutline);
            draw::Circle(sx, sy, r, kFlash);
            IconLetter(sx, sy, "F", kInk);
            break;
        case K_SMOKE:
            if (still) break;  // drawn as a cloud under the players
            DrawTrail(vw, i, kSmoke, std::max(1.5f, 1.5f * s));
            draw::Circle(sx, sy, r + ot, kOutline);
            draw::Circle(sx, sy, r, kSmoke);
            IconLetter(sx, sy, "S", kInk);
            break;
        case K_C4: {  // planted bomb, blinking
            const float b = std::max(5.0f, 6.5f * s);
            const bool on = fmodf(now, 1.0f) < 0.6f;
            draw::Rect(sx - b - ot, sy - b - ot, 2 * (b + ot), 2 * (b + ot), kOutline);
            draw::Rect(sx - b, sy - b, 2 * b, 2 * b, on ? Color{ 255, 40, 40, 255 } : Color{ 120, 0, 0, 255 });
            ShadowText(sx + b + 3, sy - draw::FontHeight(FONT_RADAR) / 2.0f, "C4", { 255, 80, 80, 255 });
            break;
        }
        case K_BACKPACK: {  // dropped bomb
            const float b = std::max(4.0f, 5.0f * s);
            draw::Rect(sx - b - ot, sy - b - ot, 2 * (b + ot), 2 * (b + ot), kOutline);
            draw::Rect(sx - b, sy - b, 2 * b, 2 * b, { 255, 150, 30, 255 });
            break;
        }
        default: break;
        }
    }
}

void DrawPlayers(const View &vw, int frameMsg, float s) {
    const int n = std::min(gEngfuncs->GetMaxClients(), kMaxPlayers);
    const float r = std::max(3.5f, 5.5f * s), t = std::max(1.0f, roundf(1.2f * s));
    for (int pass = 0; pass < 2; pass++)  // dead markers first, living players on top
        for (int i = 1; i <= n; i++) {
            const PlayerState &p = gPlayers[i];
            if (p.team == TEAM_NONE) continue;
            const bool dead = (p.attrib & ATTR_DEAD) || p.health <= 0;
            if (dead != (pass == 0)) continue;
            cl_entity_s *e = gEngfuncs->GetEntityByIndex(i);
            if (!e || (!dead && EntInt(e, ENT_MESSAGENUM) != frameMsg)) continue;
            const float *o = EntVec(e, ENT_ORIGIN);
            float sx, sy;
            if (!vw.ToScreen(o, sx, sy)) continue;
            if (dead) {  // X where the player died
                const float d = r * 0.8f;
                draw::Line(sx - d, sy - d, sx + d, sy + d, t + 1, kTeamDead[p.team]);
                draw::Line(sx - d, sy + d, sx + d, sy - d, t + 1, kTeamDead[p.team]);
                if (i == gSpecTarget) draw::Ring(sx, sy, r + t + 3.5f * s, std::max(2.0f, 2 * s), kGold);
                continue;
            }
            // view direction: project a point ahead of the player so rotated overviews stay right
            const float yaw = EntVec(e, ENT_ANGLES)[1] * 0.0174533f;
            const float ahead[2] = { o[0] + 64 * cosf(yaw), o[1] + 64 * sinf(yaw) };
            float ax, ay, dx, dy;
            vw.ToScreen(ahead, ax, ay);
            dx = ax - sx; dy = ay - sy;
            const float len = sqrtf(dx * dx + dy * dy);
            if (len > 0.01f) draw::Line(sx, sy, sx + dx / len * r * 2.3f, sy + dy / len * r * 2.3f, t + 1, kWhite);
            draw::Circle(sx, sy, r + t, kOutline);
            draw::Circle(sx, sy, r, kTeam[p.team]);
            if (p.attrib & ATTR_BOMB) draw::Ring(sx, sy, r + t + 2, t + 1, { 255, 60, 60, 255 });
            if (i == gSpecTarget) draw::Ring(sx, sy, r + t + 3.5f * s, std::max(2.0f, 2 * s), kGold);
            if (cvNames->value != 0) {
                PlayerInfoBuf pb = {};
                gEngfuncs->pfnGetPlayerInfo(i, &pb.info);
                if (pb.info.name)
                    ShadowText(sx + r + 3 * s, sy - draw::FontHeight(FONT_RADAR) / 2.0f, pb.info.name,
                               i == gSpecTarget ? kGold : Color{ 255, 255, 255, 230 });
            }
        }
}
}  // namespace

void RegisterRadar() {
    cvDraw = gEngfuncs->pfnRegisterVariable("csp_draw_radar", "1", 0);
    cvSize = gEngfuncs->pfnRegisterVariable("csp_radar_size", "330", 0);  // longer side, 1080p units
    cvX = gEngfuncs->pfnRegisterVariable("csp_radar_xpos", "0", 0);
    cvY = gEngfuncs->pfnRegisterVariable("csp_radar_ypos", "0", 0);
    cvNames = gEngfuncs->pfnRegisterVariable("csp_radar_names", "0", 0);
}

void ResetRadar() { gLevel[0] = 0; }

void RadarDebug() {
    gEngfuncs->Con_Printf("csp_debug radar: he=%d flash=%d smoke=%d (clouds %d) c4=%d dropped_bomb=%d\n", gDrawn[K_HE],
                          gDrawn[K_FLASH], gDrawn[K_SMOKE], gClouds, gDrawn[K_C4], gDrawn[K_BACKPACK]);
}  // VidInit: the next frame reloads the overview

void DrawRadar() {
    if (!cvDraw || cvDraw->value == 0) return;
    LoadOverview();
    float box[4];
    const float imgAspect = draw::ImageAspect(IMAGE_RADAR);
    if (!gOv.ok || imgAspect <= 0 || !draw::ImageContentBox(IMAGE_RADAR, box)) return;

    // the map's own area of the image, plus a small margin
    const float m = 0.02f;
    View vw;
    vw.u0 = std::max(0.0f, box[0] - m); vw.v0 = std::max(0.0f, box[1] - m);
    vw.u1 = std::min(1.0f, box[2] + m); vw.v1 = std::min(1.0f, box[3] + m);
    const float aspect = (vw.u1 - vw.u0) * imgAspect / (vw.v1 - vw.v0);
    const float s = HudScale(), side = cvSize->value * s;
    vw.w = aspect >= 1 ? side : side * aspect;
    vw.h = aspect >= 1 ? side / aspect : side;
    vw.x = cvX->value != 0 ? cvX->value : (float)Px(10, s);
    vw.y = cvY->value != 0 ? cvY->value : (float)Px(10, s);
    vw.pxPerUnit = vw.w / ((vw.u1 - vw.u0) * 2 * 4096.0f / gOv.zoom);
    draw::SetFontSize(FONT_RADAR, Px(14, s), false);
    draw::SetFontSize(FONT_ICON, std::max(9, Px(10, s)), true);

    const float b = std::max(2.0f, roundf(3 * s));
    draw::Rect(vw.x - b, vw.y - b, vw.w + 2 * b, vw.h + 2 * b, { 0, 0, 0, 215 });
    draw::ImageRegion(IMAGE_RADAR, vw.x, vw.y, vw.w, vw.h, vw.u0, vw.v0, vw.u1, vw.v1, 235);
    draw::Frame(vw.x - b, vw.y - b, vw.w + 2 * b, vw.h + 2 * b, std::max(1.0f, roundf(s)), { 0, 0, 0, 230 });

    // entities count only if they came with the newest snapshot (removed ones keep stale data)
    int frameMsg = 0;
    const int n = std::min(gEngfuncs->GetMaxClients(), kMaxPlayers);
    for (int i = 1; i <= n; i++)
        if (cl_entity_s *e = gEngfuncs->GetEntityByIndex(i)) frameMsg = std::max(frameMsg, EntInt(e, ENT_MESSAGENUM));
    const float now = gEngfuncs->GetClientTime();
    DrawObjects(vw, frameMsg, now, s, 0);  // smoke clouds under the players
    DrawPlayers(vw, frameMsg, s);
    DrawObjects(vw, frameMsg, now, s, 1);  // grenades in flight and the bomb on top
}
