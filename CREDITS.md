# Credits

CSP HUD Reborn exists because of the people who built the original Counter-Strike 1.6 HLTV HUD.
This project revives their work for today's CS 1.6 clients and extends it, as open source.

## The original CSP Spectator HUD

- **spddl** ([spddl.de](https://www.spddl.de/), [GitHub](https://github.com/spddl)) created the **CSP Spectator HUD**.
  It was the broadcast-style spectator overlay for CS 1.6 that this project is named after and follows.
  spddl also built many CS:GO HUDs ([huds.spddl.de](https://huds.spddl.de/)).
- **j0nes** (d1ckj0nes, [Steam](http://steamcommunity.com/id/d1ckj0nes)) wrote **joneshud.dll**, the "HLTV HUD" (last updated 31 January 2012).
  That DLL draws the CSP HUD in the game. It introduced:
  - the top bar with team names, flags, scores and round timer
  - the per-player health bars with weapon icons
  - the bomb timer
  - the console commands this project keeps (now prefixed `csp_` instead of `dj_`)
- **jocel** shared the HLTV overlay package (joneshud.dll with configs and `Spectator.res`) that was studied for this project.

The original credits of joneshud.dll also thank, for code the original used:
- people on Game Deception, including Azorbix, Crusader, LanceVorgin and Xnient (OpenGL font class), boecke, P47R!CK and Sruh, and tabris
- LodePNG by Lode Vandevenne

None of that code is used here.

## How this project relates to the original

joneshud.dll was never maintained after 2012. It hardcodes memory offsets of one engine build, so it crashes or draws nothing on most clients today.

CSP HUD Reborn is a **clean reimplementation**: no original code or binaries are included.
- The original DLL was studied to understand its features and behavior. The notes are in [docs/joneshud_analiza.md](docs/joneshud_analiza.md) (in Serbian).
- The HUD was then written from scratch to work on any GoldSrc CS 1.6 build. It finds the engine structures at run time, scales to any resolution and adds new features: real HP from HLTV, first-person following with a marker, hidden spectator bars and a one-file installer.

If you are spddl or j0nes and want something changed in how your work is credited, please open an issue.

## Other projects and resources

- **[GoSquared flags](https://github.com/gosquared/flags)** (MIT): the 241 flag images in `assets/flags`.
- **[ReHLDS](https://github.com/rehlds/ReHLDS)**, **[ReGameDLL_CS](https://github.com/rehlds/ReGameDLL_CS)**, **[Metamod-R](https://github.com/rehlds/Metamod-R)** and the **Half-Life SDK**: engine structure layouts and user-message formats were checked against their sources. No code is copied.
- **[Luda Ekipa](https://hltv.luda-ekipa.rs/)** HLTV archive: the public match demos used for testing.
