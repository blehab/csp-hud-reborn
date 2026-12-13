// Minimal GoldSrc client-side engine types. Layouts follow the public HL SDK / ReHLDS APIProxy.h
// (see ref/ReHLDS/rehlds/engine/APIProxy.h); only the members this HUD calls are typed.
#pragma once
#include <cstddef>
#include <cstdint>

typedef int SpriteHandle;

struct wrect_t { int left, right, top, bottom; };

struct SCREENINFO {
    int iSize, iWidth, iHeight, iFlags, iCharHeight;
    short charWidths[256];
};

struct hud_player_info_t {
    char *name;
    short ping;
    unsigned char thisplayer, spectator, packetloss;
    char *model;
    short topcolor, bottomcolor;
    uint64_t m_nSteamID;
};

// Newer engines fill a longer hud_player_info_t: always pass this padded buffer to pfnGetPlayerInfo.
struct PlayerInfoBuf {
    hud_player_info_t info;
    char spare[224];
};

typedef int (*pfnUserMsgHook)(const char *name, int size, void *buf);

// sprites/hud.txt entry as returned by pfnSPR_GetList (0x98 bytes, as indexed by the original HUD)
struct client_sprite_t {
    char szName[64];
    char szSprite[64];
    int hspr;
    int iRes;
    wrect_t rc;
};
static_assert(sizeof(client_sprite_t) == 0x98, "client_sprite_t layout");

// cl_entity_t is used through offsets only: curstate (entity_state_t) starts at 0x2B0 in the SDK layout,
// matching what the original HUD read (messagenum 0x2BC, effects 0x2EC, weaponmodel 0x364).
// Offsets checked with offsetof() against the HL SDK headers in ref/Metamod-R/metamod/include/common.
// ENT_ORIGIN is the interpolated render origin the client's in-eye camera follows.
struct cl_entity_s;
enum EntityOffset {
    ENT_PLAYER = 0x4, ENT_MESSAGENUM = 0x2BC, ENT_MODELINDEX = 0x2D8, ENT_EFFECTS = 0x2EC, ENT_WEAPONMODEL = 0x364,
    ENT_ORIGIN = 0xB48, ENT_ANGLES = 0xB54,
};
inline int EntInt(const cl_entity_s *e, EntityOffset off) { return *(const int *)((const char *)e + off); }
inline const float *EntVec(const cl_entity_s *e, EntityOffset off) { return (const float *)((const char *)e + off); }

// ref_params_t (passed to V_CalcRefdef): only the fields read here, at their SDK offsets.
struct ref_params_s {
    float vieworg[3];        // 0
    char pad1[76 - 12];
    int spectator;           // 76
    char pad2[184 - 80];
    int max_entities;        // 184
    int demoplayback;        // 188
};
static_assert(offsetof(ref_params_s, spectator) == 76 && offsetof(ref_params_s, demoplayback) == 188, "ref_params_t layout");
const int EF_NODRAW = 128;

struct model_s { char name[64]; };  // only the leading name field is read

struct cvar_t {
    char *name;
    char *string;
    int flags;
    float value;
    cvar_t *next;
};

// cl_enginefunc_t: index order from APIProxy.h. Untyped slots are void*.
struct cl_enginefunc_t {
    SpriteHandle (*pfnSPR_Load)(const char *);               // 0
    int (*pfnSPR_Frames)(SpriteHandle);                      // 1
    int (*pfnSPR_Height)(SpriteHandle, int);                 // 2
    int (*pfnSPR_Width)(SpriteHandle, int);                  // 3
    void (*pfnSPR_Set)(SpriteHandle, int r, int g, int b);   // 4
    void *pfnSPR_Draw, *pfnSPR_DrawHoles;               // 5, 6
    void (*pfnSPR_DrawAdditive)(int frame, int x, int y, const wrect_t *prc); // 7
    void *pfnSPR_EnableScissor, *pfnSPR_DisableScissor;  // 8, 9
    client_sprite_t *(*pfnSPR_GetList)(const char *, int *count); // 10
    void (*pfnFillRGBA)(int x, int y, int w, int h, int r, int g, int b, int a); // 11
    int (*pfnGetScreenInfo)(SCREENINFO *);              // 12
    void *pfnSetCrosshair;                              // 13
    cvar_t *(*pfnRegisterVariable)(const char *name, const char *value, int flags); // 14
    float (*pfnGetCvarFloat)(const char *);             // 15
    const char *(*pfnGetCvarString)(const char *);      // 16
    int (*pfnAddCommand)(const char *, void (*)(void)); // 17
    int (*pfnHookUserMsg)(const char *, pfnUserMsgHook);// 18
    void *pfnServerCmd;                                 // 19
    int (*pfnClientCmd)(const char *);                  // 20
    void (*pfnGetPlayerInfo)(int ent, hud_player_info_t *); // 21
    void *slots22_29[8];                                // 22..29
    void (*pfnConsolePrint)(const char *);              // 30
    void *slots31_35[5];                                // 31..35
    int (*GetMaxClients)(void);                         // 36
    void (*Cvar_SetValue)(const char *, float);         // 37
    int (*Cmd_Argc)(void);                              // 38
    const char *(*Cmd_Argv)(int);                       // 39
    void (*Con_Printf)(const char *fmt, ...);           // 40
    void *slots41_50[10];                               // 41..50
    struct cl_entity_s *(*GetLocalPlayer)(void);        // 51
    void *GetViewModel;                                 // 52
    struct cl_entity_s *(*GetEntityByIndex)(int);       // 53
    float (*GetClientTime)(void);                       // 54
    void *slots55_70[16];                               // 55..70
    const char *(*pfnGetGameDirectory)(void);           // 71
    void *slots72_73[2];                                // 72, 73
    const char *(*pfnGetLevelName)(void);               // 74 ("maps/de_dust2.bsp")
    void *slots75_91[17];                               // 75..91
    const char *(*PlayerInfo_ValueForKey)(int, const char *); // 92
    void *slots93_106[14];                              // 93..106
    model_s *(*hudGetModelByIndex)(int);                // 107
    void *slots108_120[13];                             // 108..120
    void (*Cvar_Set)(const char *, const char *);       // 121
    void *slots122_133[12];                             // 122..133
};
static_assert(sizeof(cl_enginefunc_t) == 134 * 4, "cl_enginefunc_t layout");

// cldll_func_t: the engine's table of client.dll entry points (APIProxy.h order).
struct cldll_func_t {
    int (*pInitFunc)(cl_enginefunc_t *, int);           // 0
    int (*pHudInitFunc)(void);                          // 1
    int (*pHudVidInitFunc)(void);                       // 2
    int (*pHudRedrawFunc)(float time, int intermission);// 3
    void *slots4_18[15];                                // 4..18
    void (*pCalcRefdef)(ref_params_s *);                // 19
    void *slots20_32[13];                               // 20..32
    void (*pHudFrame)(double time);                     // 33
    void *slots34_41[8];                                // 34..41
};
static_assert(offsetof(cldll_func_t, pHudFrame) == 0x84, "cldll_func_t layout");

// Engine's linked list of client user-message hooks (layout observed in hw.dll by the original HUD).
struct usermsg_t {
    int iMsg, iSize;
    char szName[16];
    usermsg_t *next;
    pfnUserMsgHook pfn;
};
