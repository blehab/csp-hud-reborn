// Console helpers kept from the original HUD so existing binds keep working,
// e.g. bind KP_PLUS "csp_increment csp_team_1_score".
#include "hud.h"
#include <cstdio>
#include <cstdlib>

namespace {
bool ValidCvarName(const char *s) {
    if (!*s) return false;
    for (; *s; s++)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '_')) return false;
    return true;
}

// Immediate (pfnClientCmd would queue it behind the rest of the running config).
void SetCvar(const char *name, float value) { gEngfuncs->Cvar_SetValue(name, value); }

const char *CvarArg(const char *usage) {
    const char *name = gEngfuncs->Cmd_Argc() >= 2 ? gEngfuncs->Cmd_Argv(1) : "";
    if (ValidCvarName(name)) return name;
    gEngfuncs->Con_Printf("Usage: %s\n", usage);
    return nullptr;
}

void Step(float sign) {
    const char *name = CvarArg(sign > 0 ? "csp_increment <cvar> [amount]" : "csp_decrement <cvar> [amount]");
    if (!name) return;
    float amount = gEngfuncs->Cmd_Argc() >= 3 ? (float)atof(gEngfuncs->Cmd_Argv(2)) : 1.0f;
    SetCvar(name, gEngfuncs->pfnGetCvarFloat(name) + sign * amount);
}
void Increment() { Step(1); }
void Decrement() { Step(-1); }

void Toggle() {
    if (const char *name = CvarArg("csp_toggle <cvar>")) SetCvar(name, gEngfuncs->pfnGetCvarFloat(name) != 0 ? 0.0f : 1.0f);
}

// Prints what the HUD knows about each player slot.
void Debug() {
    static const char *const kTeam[] = { "-", "CT", "T" };
    const int n = gEngfuncs->GetMaxClients();
    for (int i = 1; i <= n && i <= kMaxPlayers; i++) {
        PlayerInfoBuf pb = {};
        gEngfuncs->pfnGetPlayerInfo(i, &pb.info);
        const PlayerState &p = gPlayers[i];
        if (p.team != TEAM_NONE || (pb.info.name && pb.info.name[0]))
            gEngfuncs->Con_Printf("csp_debug %2d team=%s hp=%d attrib=%d spectator=%d name=\"%s\"\n", i, kTeam[p.team], p.health,
                                  p.attrib, pb.info.spectator, pb.info.name ? pb.info.name : "(null)");
    }
    gEngfuncs->Con_Printf("csp_debug followed=%d spec_mode_internal=%g\n", gSpecTarget, gEngfuncs->pfnGetCvarFloat("spec_mode_internal"));
    RadarDebug();
}

// Positions are read every frame, so there is nothing to reload; kept for old configs and binds.
void Reload() { gEngfuncs->Con_Printf("HUD reloaded.\n"); }

void Help() {
    gEngfuncs->Con_Printf(
        "CSP HUD Reborn commands:\n"
        "  csp_set_team_1_flag / csp_set_team_2_flag <country or image>   e.g. Serbia (csp_flags lists 241 flags)\n"
        "  csp_set_sponsor <image>                            sponsor image (bottom-left by default)\n"
        "  csp_swap                                           swap team names, flags and series scores\n"
        "  csp_increment / csp_decrement <cvar> [amount]       e.g. csp_increment csp_team_1_score\n"
        "  csp_toggle <cvar>                                  switch a cvar between 0 and 1\n"
        "  csp_reload, csp_help\n"
        "cvars (sizes are 1080p units scaled by csp_scale; positions 0 = automatic):\n"
        "  csp_scale (0 = screen height / 1080)   csp_draw_topbar   csp_draw_healthbars\n"
        "  csp_team_1_name  csp_team_2_name  csp_team_1_score  csp_team_2_score (series)\n"
        "  csp_topbar_ypos  csp_c4timer  csp_sponsor_xpos  csp_sponsor_ypos  csp_sponsor_height  csp_hide_specbars  csp_auto_firstperson\n"
        "  csp_ct_1..5_xpos/ypos  csp_t_1..5_xpos/ypos\n"
        "  csp_draw_radar  csp_radar_size (longer side)  csp_radar_xpos  csp_radar_ypos  csp_radar_names\n");
}
}  // namespace

void RegisterCommands() {
    gEngfuncs->pfnAddCommand("csp_increment", Increment);
    gEngfuncs->pfnAddCommand("csp_decrement", Decrement);
    gEngfuncs->pfnAddCommand("csp_toggle", Toggle);
    gEngfuncs->pfnAddCommand("csp_reload", Reload);
    gEngfuncs->pfnAddCommand("csp_help", Help);
    gEngfuncs->pfnAddCommand("csp_debug", Debug);
}
