// User-message handlers. Formats follow ReGameDLL_CS (WRITE_* calls in dlls/*.cpp).
// Each handler records what the HUD needs, then calls the client's original handler.
#include "hud.h"
#include <cstring>

PlayerState gPlayers[kMaxPlayers + 1];
int gTeamScore[3];
float gRoundEnd, gFrozenLeft = -1;
bool gBombPlanted;

namespace {
struct Reader {
    const unsigned char *p, *end;
    Reader(int size, void *buf) : p((const unsigned char *)buf), end((const unsigned char *)buf + size) {}
    int Byte() { return p < end ? *p++ : -1; }
    int Short() {
        if (end - p < 2) { p = end; return -1; }
        int v = (short)(p[0] | (p[1] << 8));
        p += 2;
        return v;
    }
    const char *String(char *out, int n) {
        int i = 0;
        while (p < end && *p && i < n - 1) out[i++] = (char)*p++;
        while (p < end && *p) p++;  // skip the rest of an over-long string
        if (p < end) p++;           // terminator
        out[i] = 0;
        return out;
    }
};

bool ValidIndex(int i) { return i >= 1 && i <= kMaxPlayers; }

Team TeamFromName(const char *s) {
    if (!strcmp(s, "CT")) return TEAM_CT;
    if (!strcmp(s, "TERRORIST")) return TEAM_T;
    return TEAM_NONE;
}

int HLTV(Reader r) {  // byte index (0 = all), byte health|DRC_FLAG_FACEPLAYER, or byte FOV without the flag
    int idx = r.Byte(), v = r.Byte();
    if (v < 0 || !(v & 0x80)) return 0;
    int hp = v & 0x7F;
    if (idx == 0)
        for (PlayerState &p : gPlayers) p.health = hp;
    else if (ValidIndex(idx))
        gPlayers[idx].health = hp;
    return 0;
}
int TeamInfo(Reader r) {  // byte index, string team
    char team[32];
    int idx = r.Byte();
    r.String(team, sizeof team);
    if (ValidIndex(idx)) gPlayers[idx].team = TeamFromName(team);
    return 0;
}
int ScoreAttrib(Reader r) {  // byte index, byte SCORE_STATUS_* flags
    int idx = r.Byte(), flags = r.Byte();
    if (ValidIndex(idx) && flags >= 0) {
        gPlayers[idx].attrib = flags;
        if (!(flags & ATTR_DEAD) && gPlayers[idx].health == 0) gPlayers[idx].health = 100;  // respawned
    }
    return 0;
}
int TeamScore(Reader r) {  // string team, short score
    char team[32];
    r.String(team, sizeof team);
    int score = r.Short();
    Team t = TeamFromName(team);
    if (t != TEAM_NONE && score >= 0) gTeamScore[t] = score;
    return 0;
}
int DeathMsg(Reader r) {  // byte killer, byte victim, byte headshot, string weapon
    r.Byte();
    int victim = r.Byte();
    if (ValidIndex(victim)) {
        gPlayers[victim].health = 0;
        gPlayers[victim].attrib |= ATTR_DEAD;
    }
    return 0;
}

int RoundTime(Reader r) {  // short seconds; sent at round start (freeze time) and when it ends
    int secs = r.Short();
    if (secs < 0) return 0;
    gRoundEnd = gEngfuncs->GetClientTime() + secs;
    gFrozenLeft = -1;
    gBombPlanted = false;
    return 0;
}
int TextMsg(Reader r) {  // byte destination, string message (+ optional arguments)
    static const char *const kRoundEnd[] = {
        "#Target_Bombed", "#Bomb_Defused", "#CTs_Win", "#Terrorists_Win", "#Round_Draw", "#Target_Saved",
        "#All_Hostages_Rescued", "#Hostages_Not_Rescued", "#VIP_Escaped", "#VIP_Not_Escaped",
        "#Terrorists_Escaped", "#Terrorists_Not_Escaped",
    };
    char msg[64];
    r.Byte();
    r.String(msg, sizeof msg);
    float now = gEngfuncs->GetClientTime();
    if (!strcmp(msg, "#Bomb_Planted")) {
        float c4 = gEngfuncs->pfnGetCvarFloat("csp_c4timer");
        gRoundEnd = now + (c4 > 0 ? c4 : 35);
        gFrozenLeft = -1;
        gBombPlanted = true;
        return 0;
    }
    for (const char *e : kRoundEnd)
        if (!strcmp(msg, e)) {
            if (gFrozenLeft < 0) gFrozenLeft = gRoundEnd > now ? gRoundEnd - now : 0;
            if (!strcmp(e, "#Bomb_Defused") || !strcmp(e, "#Target_Bombed")) gBombPlanted = false;
        }
    return 0;
}

struct Hook {
    const char *name;
    int (*parse)(Reader);
    pfnUserMsgHook orig;
    bool done;
};
Hook gHooks[] = {
    { "HLTV", HLTV }, { "TeamInfo", TeamInfo }, { "ScoreAttrib", ScoreAttrib },
    { "TeamScore", TeamScore }, { "DeathMsg", DeathMsg }, { "RoundTime", RoundTime }, { "TextMsg", TextMsg },
};

template <int I> int Handler(const char *name, int size, void *buf) {
    gHooks[I].parse(Reader(size, buf));
    return gHooks[I].orig ? gHooks[I].orig(name, size, buf) : 1;
}
const pfnUserMsgHook kHandlers[] = { Handler<0>, Handler<1>, Handler<2>, Handler<3>, Handler<4>, Handler<5>, Handler<6> };
static_assert(sizeof kHandlers / sizeof kHandlers[0] == sizeof gHooks / sizeof gHooks[0], "one handler per hook");
}  // namespace

int HookUserMsgList(usermsg_t *head) {
    int n = 0;
    for (usermsg_t *m = head; m; m = m->next)
        for (int i = 0; i < (int)(sizeof gHooks / sizeof gHooks[0]); i++)
            if (!gHooks[i].done && !strcmp(m->szName, gHooks[i].name) && m->pfn != kHandlers[i]) {
                gHooks[i].orig = m->pfn;
                gHooks[i].done = true;
                m->pfn = kHandlers[i];
                n++;
            }
    return n;
}

void HookMissingUserMsgs() {
    for (int i = 0; i < (int)(sizeof gHooks / sizeof gHooks[0]); i++)
        if (!gHooks[i].done) {
            gHooks[i].done = true;
            gEngfuncs->pfnHookUserMsg(gHooks[i].name, kHandlers[i]);
            Log("hooked %s through pfnHookUserMsg (client had no handler)", gHooks[i].name);
        }
}
