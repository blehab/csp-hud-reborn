// Spectator view: which player the camera follows (marked on the HUD), and first-person mode
// after an HLTV demo or HLTV connection loads (csp_auto_firstperson).
//
// The followed player is not exposed by the engine (CS keeps it in client.dll's own globals), so it is
// derived from the camera: in first person the view origin sits at the followed player's eyes.
#include "hud.h"
#include <windows.h>
#include <algorithm>
#include <cstdio>

int gSpecTarget;

namespace {
cvar_t *cvAuto;
// After a map/demo loads the client's spectator code resets its mode once playback really starts,
// so first person is requested repeatedly until it has held for a while, then left alone.
bool gEnforce;          // set on map load, cleared once first person held kHoldSecs (or kGiveUpSecs passed)
float gEnforceStart, gHeldSince, gLastRequest;
bool gLoggedView;

const float kHoldSecs = 2, kGiveUpSecs = 30, kRetrySecs = 0.5f;

const int kOutInEye = 4;          // OBS_IN_EYE (pm_shared.h)
const float kMaxHorizontal = 48;  // in-eye camera vs interpolated player origin, units
const float kMinEyeZ = -8, kMaxEyeZ = 40;  // eye height is +17 standing, +12 ducked

int FindFollowed(const float *view) {
    int best = 0;
    float bestD = kMaxHorizontal * kMaxHorizontal;
    const int n = std::min(gEngfuncs->GetMaxClients(), kMaxPlayers);
    for (int i = 1; i <= n; i++) {
        const PlayerState &p = gPlayers[i];
        if (p.team == TEAM_NONE) continue;  // dead players count: the camera can stay on a corpse
        cl_entity_s *e = gEngfuncs->GetEntityByIndex(i);
        if (!e) continue;
        const float *o = EntVec(e, ENT_ORIGIN);
        const float dx = view[0] - o[0], dy = view[1] - o[1], dz = view[2] - o[2];
        const float d = dx * dx + dy * dy;
        if (dz >= kMinEyeZ && dz <= kMaxEyeZ && d < bestD) { bestD = d; best = i; }
    }
    return best;
}
}  // namespace

void RegisterSpectate() { cvAuto = gEngfuncs->pfnRegisterVariable("csp_auto_firstperson", "1", 0); }

void SpectateOnMapLoad() {
    gEnforce = true;
    gEnforceStart = gHeldSince = gLastRequest = -1;
    gSpecTarget = 0;
    gLoggedView = false;
}

namespace {
// Requests first person until spec_mode_internal (the CS client's current mode) stays at OBS_IN_EYE.
// Wall-clock time: a demo's client time jumps from ~0 while loading to the recorded server time.
void EnforceFirstPerson() {
    if (!gEnforce || !cvAuto || cvAuto->value == 0) return;
    const float now = GetTickCount64() / 1000.0f;
    if (gEnforceStart < 0) gEnforceStart = now;
    if (now - gEnforceStart > kGiveUpSecs) {
        gEnforce = false;
        Log("first person: gave up after %.0f s (spec_mode_internal %g)", kGiveUpSecs, gEngfuncs->pfnGetCvarFloat("spec_mode_internal"));
        return;
    }
    if (gEngfuncs->pfnGetCvarFloat("spec_mode_internal") == kOutInEye) {
        if (gHeldSince < 0) gHeldSince = now;
        if (now - gHeldSince >= kHoldSecs) {
            gEnforce = false;
            Log("first person: on after %.1f s", now - gEnforceStart);
        }
        return;
    }
    gHeldSince = -1;
    if (gLastRequest < 0 || now - gLastRequest >= kRetrySecs) {
        gLastRequest = now;
        char cmd[32];
        snprintf(cmd, sizeof cmd, "spec_mode %d\n", kOutInEye);
        gEngfuncs->pfnClientCmd(cmd);
    }
}
}  // namespace

// Called after the client's V_CalcRefdef, so vieworg is the final camera position.
void SpectateOnView(const ref_params_s *pp) {
    if (pp->max_entities > 0) gMaxEntities = pp->max_entities;
    if (!gLoggedView) {
        gLoggedView = true;
        Log("view: spectator=%d demoplayback=%d", pp->spectator, pp->demoplayback);
    }
    if (!pp->spectator) {  // playing, or a player's own (POV) demo
        gSpecTarget = 0;
        return;
    }
    gSpecTarget = FindFollowed(pp->vieworg);
    EnforceFirstPerson();
}
