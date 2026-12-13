# CSP HUD Reborn

An open-source revival of the **CSP Spectator HUD** for Counter-Strike 1.6. The original was created by **spddl** and powered by **j0nes'** `joneshud.dll` (2012).

The original stopped working on most clients years ago. This project brings it back, written from scratch, and extends it. It is open source so the community can keep it alive. See [CREDITS.md](CREDITS.md).

What it draws over **HLTV demos and HLTV streams**:
- health bars with real HP, weapon, C4 and defuse-kit icons
- a top bar with team names, flags, round score, round timer (red while the bomb ticks) and series score
- first person after an HLTV demo or HLTV loads, with the followed player marked by a gold frame (mouse buttons switch players as usual)
- a radar with the whole map (the game's own overview image) showing:
  - every player with view direction (names optional), and an X where a player died
  - the bomb carrier, the dropped or planted bomb (blinking)
  - grenades in flight with a short trail, each with its own shape and letter: HE = orange diamond "H", flash = yellow burst "F", smoke = grey "S" (and a cloud once it lands)

  ![Radar: flash "F", HE "H", smoke clouds "S" and the planted C4](docs/screenshots/radar_grenades.jpg)

It scales to any resolution (1080p, 1440p, 4K) and hides the black spectator bars.

![CSP HUD Reborn on a 5v5 HLTV demo](docs/screenshots/build4554.jpg)

| First person, followed player marked | LuxClient (current Steam engine) | Counter-Strike WaRzOnE, 1080p |
|---|---|---|
| ![](docs/screenshots/first_person.jpg) | ![](docs/screenshots/luxclient.jpg) | ![](docs/screenshots/warzone.jpg) |

## Use it (one file)

1. Download `csphud.exe` from [Releases](../../releases).
2. Start Counter-Strike 1.6 as usual.
3. Run `csphud.exe`. It finds the running game and loads the HUD.
   You can also run it first: it waits until you start the game.
4. Play a demo (`viewdemo name` / `playdemo name`) or connect to an HLTV.

`csp_help` in the console lists every command and setting.

Tested on the same 5v5 HLTV demo with:
- the non-Steam Build 4554, at 1440p
- LuxClient 1.6, based on the current Steam engine, at 1440p
- Counter-Strike WaRzOnE, at 1080p

> **Only for demos and HLTV.** The HUD is loaded into the game the same way cheats are (`LoadLibrary` + `CreateRemoteThread`). Do not run it while playing on public servers: server-side anti-cheats can flag it. Some antivirus programs flag DLL loaders like this one by heuristics. The source is all here, and you can build it yourself.

## Settings

Put these in a config, e.g. [cfg/csphud.cfg](cfg/csphud.cfg) copied to `cstrike\`, then run `exec csphud.cfg`:

```
csp_team_1_name "RAKIJA"                 // team 1 = CT side (left), team 2 = T side (right)
csp_team_2_name "SNEG"
csp_set_team_1_flag Serbia               // country name (241 flags built in, list: csp_flags) or your own PNG/JPG/BMP
csp_set_team_2_flag Montenegro
csp_team_1_score 1                       // series (maps) score, shown under the timer when not 0-0
csp_swap                                 // swap names, flags and series score at half-time
csp_set_sponsor logo.png                 // optional sponsor image, bottom-left
csp_scale 0                              // 0 = automatic (screen height / 1080); 1.5 = 50% bigger
csp_hide_specbars 1                      // hide the black spectator bars and their text
csp_auto_firstperson 1                   // first person after an HLTV demo / HLTV loads
csp_draw_radar 1                         // radar (top-left); csp_radar_size 330 = longer side in 1080p units
csp_radar_names 0                        // 1 = player names next to the dots
```

Handy binds: `bind KP_PLUS "csp_increment csp_team_1_score"`.

Health bar positions are automatic. `csp_ct_1_xpos`/`ypos` … `csp_t_5_xpos`/`ypos` override them in pixels.

Live health comes from the `HLTV` message, which servers send only to HLTV proxies. In HLTV demos and streams the bars show real HP. On a normal server as a spectator they show 100 or 0 (dead).

Coming from the original HUD? Its `dj_*` commands are now `csp_*` (e.g. `dj_team_1_name` is `csp_team_1_name`).

## Build

Requirements:
- Visual Studio Build Tools (MSVC, x86)
- .NET Framework 4 (`csc.exe`, part of Windows)

```
build.bat
```

Output: `bin\csphud.exe`. It embeds `bin\csphud.dll` and the flags from `assets/flags` (GoSquared, MIT). At run time both are written to `%LOCALAPPDATA%\csphud\`, and the DLL logs to `csphud.log` there.

Releases are automatic: every pull request merged into `main` is built on GitHub Actions ([release.yml](.github/workflows/release.yml)) and published as `v<VERSION>.<build>` with `csphud.exe` attached. Bump [VERSION](VERSION) for a new major or minor version.

## How it works

Unlike the original, the DLL hardcodes no engine offsets:
- **Client entry points:** `cldll_func_t` is found in hw.dll's data by client.dll's exported `Initialize`/`HUD_Init`/`HUD_VidInit`/`HUD_Redraw`. The HUD hooks:
  - `HUD_Redraw`, `HUD_VidInit` and `HUD_Frame`
  - `V_CalcRefdef`, to tell which player the camera follows
- **Engine API:** `cl_enginefunc_t` is client.dll's copy of hw.dll's table. Its start is where the two copies stop matching. That works for any table length: 133 functions in Build 4554, 190 in current Steam builds.
- **User messages:** found in the engine's message-hook list. The HUD hooks `HLTV`, `TeamInfo`, `ScoreAttrib`, `TeamScore`, `RoundTime`, `TextMsg` and `DeathMsg`, then forwards each to the client.
- **Drawing:** OpenGL inside `HUD_Redraw`, with an antialiased GDI font atlas. Weapon icons come from `sprites/hud.txt` through the engine's sprite calls. Images are loaded through WIC.
- **Spectator bars:** hidden through VGUI2 (`VGUI_Panel007`). No game files are changed.
- **Radar:** reads `overviews/<map>.txt` and its image, the files CS uses for overview mode. World positions are mapped with the HL SDK overview layout (`4096 / ZOOM` units around `ORIGIN`, 4:3, `ROTATED`). The image is cropped to the map, and its flat background is keyed out. Grenades and the bomb are entities with the `w_hegrenade`, `w_flashbang`, `w_smokegrenade`, `w_c4` and `w_backpack` models.

[docs/joneshud_analiza.md](docs/joneshud_analiza.md) has the analysis of the original `joneshud.dll` (in Serbian).

Engine structure layouts follow the public HL SDK / ReHLDS. Message formats follow ReGameDLL_CS.

## Contributing

Issues and pull requests are welcome, especially:
- tests on other CS 1.6 clients
- new HUD elements, such as the scoreboard the original planned but never drew
- translations of the docs

## License

[MIT](LICENSE) for the code in this repository. The flag images are MIT, by GoSquared. The original CSP Spectator HUD and joneshud.dll belong to their authors (see [CREDITS.md](CREDITS.md)) and are not included.
