// Shared state between the engine glue (hud.cpp), message handlers (msgs.cpp) and drawing (bars.cpp).
#pragma once
#include "engine.h"

extern cl_enginefunc_t *gEngfuncs;
extern SCREENINFO gScreen;
void Log(const char *fmt, ...);

// ---- msgs.cpp: game state from user messages
enum { ATTR_DEAD = 1, ATTR_BOMB = 2, ATTR_VIP = 4, ATTR_DEFKIT = 8 };  // ScoreAttrib (cdll_dll.h)
enum Team { TEAM_NONE, TEAM_CT, TEAM_T };

struct PlayerState {
    int health = 100;  // from the HLTV message, which servers send only to HLTV proxies
    int attrib = 0;
    Team team = TEAM_NONE;
};
const int kMaxPlayers = 32;
extern PlayerState gPlayers[kMaxPlayers + 1];  // 1-based entity index
extern int gTeamScore[3];                      // by Team

// Swaps our handlers into the engine's user-message list (atomic pointer writes, any thread).
int HookUserMsgList(usermsg_t *head);
// Engine thread only: registers handlers for messages the client never hooked.
void HookMissingUserMsgs();

// Round timer (client time). Set by RoundTime / TextMsg.
extern float gRoundEnd;    // GetClientTime() when the timer reaches 0
extern float gFrozenLeft;  // seconds shown after the round ended (< 0: running)
extern bool gBombPlanted;

// ---- bars.cpp
void RegisterBarCvars();  // engine thread
void DrawHealthBars();    // inside draw::Begin/End
void ResetIcons();        // on VidInit: sprite handles are per map
float HudScale();         // csp_scale, or ScreenHeight / 1080 when 0

// ---- topbar.cpp
void RegisterTopbar();    // engine thread: cvars and csp_* commands
void DrawTopbar();        // inside draw::Begin/End
void DrawSponsor();       // inside draw::Begin/End

// ---- specbars.cpp: hide the black spectator bars (csp_hide_specbars)
void RegisterSpecBars();  // engine thread
void UpdateSpecBars();    // engine thread, every frame
void ResetSpecBars();     // on VidInit: search the panel tree again

// ---- spectate.cpp: followed player (gSpecTarget, 0 = none) and csp_auto_firstperson
extern int gSpecTarget;
void RegisterSpectate();                      // engine thread
void SpectateOnMapLoad();                     // VidInit
void SpectateOnView(const ref_params_s *pp);  // after the client's V_CalcRefdef

// ---- radar.cpp: overview map with players, grenades and the bomb
extern int gMaxEntities;  // from ref_params_t, set every frame
void RegisterRadar();     // engine thread
void DrawRadar();         // inside draw::Begin/End
void ResetRadar();        // on VidInit
void RadarDebug();        // csp_debug: objects drawn in the last frame

// ---- cmds.cpp
void RegisterCommands();  // engine thread: csp_increment, csp_decrement, csp_toggle, csp_reload, csp_help
