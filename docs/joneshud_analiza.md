# joneshud.dll: analiza i plan novog HUD-a

Analiziran fajl: `dj\joneshud.dll.orig`, SHA256 `ef17c94e1626697b77a0fed48fd00de6cd608e555a292e45f3771bf3e1b90ec1`.

Nastao je u Visual Studio 2010 (PDB `...\Projects\joneshud\Release\joneshud.pdb`), build od 31. 1. 2012. Arhitektura je x86, a DLL ima ASLR (`DYNAMIC_BASE`) i ne izvozi nijednu funkciju.

Metod: Capstone disassembly cele `.text` sekcije (15 780 instrukcija), uz stringove i tabelu importa. REA nije mogao da dekompajlira, jer na ovom računaru nema Ghidre ni IDA-e.

Oznake u dokumentu:
- **[V]** sam video u kodu.
- **[Z]** je zaključak iz koda, koji nije proveren u igri.
- **[?]** je nepoznato.

## 1. Pokretanje

1. **[V]** `DllMain` (`0x100033d0`) na `DLL_PROCESS_ATTACH` pokreće thread `0x10003400`.
2. **[V]** Thread čeka da se pojave `hw.dll` i `client.dll`: zove `GetModuleHandleA` u petlji, uz `Sleep(10)`.
3. **[V]** Folder plugina je `<folder DLL-a>\` i čuva se u globalnoj promenljivoj. Iz njega se učitavaju zastave, sprajtovi i PNG-ovi.
4. **[V]** Iz `hw.dll` uzima strukture na **zakucanim offsetima**. Zato radi samo na ovoj verziji `hw.dll` (Build 4554):

| Offset u hw.dll | Šta je | Šta DLL radi sa tim |
|---|---|---|
| `+0x166a98` | `cl_enginefunc_t` (engine API za klijenta) | kopira 0x65 dword-ova kod sebe |
| `+0x11fe320` | `cldll_func_t` (tabela client.dll funkcija koje engine zove) | kopira 0x28 dword-ova i **menja 3 pokazivača** |
| `+0x1aff74` | glava liste user poruka (`usermsg`: id, size, name[16], next @+0x18, pfn @+0x1C) | menja handler (`pfn`) za 5 poruka |
| `+0x1829b8`, `+0x182a7c` | **[?]** dve engine strukture; prva služi za pretvaranje indeksa modela u ime oružja | |

5. **[V]** Menja ove pokazivače u `cldll_func_t`:
   - `+0x08 HUD_VidInit` ide na `0x10005200`: uzima `SCREENINFO` (`pfnGetScreenInfo`), označi da fontove treba napraviti ponovo, pa poziva original.
   - `+0x0C HUD_Redraw` ide na `0x10005100`: crta HUD, pa poziva original.
   - `+0x84 HUD_Frame` ide na `0x10005090`: svakih 1000 ms (`GetTickCount`) smanjuje tajmer runde za 1, pa poziva original.
6. **[V]** Menja handlere ovih user poruka. Svaki prvo pročita podatke, pa pozove originalni handler:

| Poruka | Handler | Šta pamti |
|---|---|---|
| `ScoreInfo` | `0x1000aa20` | frags i deaths po igraču (tabela `0x1000f6e0`, 20 bajtova po igraču) |
| `TeamScore` | `0x1000a7d0` | rezultat tima; string `"TERRORIST"` ili CT se upisuje u dva globala |
| `RoundTime` | `0x1000a8c0` | sekunde runde u lokalni tajmer; briše oznaku "bomba postavljena" |
| `TextMsg` | `0x1000a940` | na `#Bomb_Planted`: tajmer = `dj_c4timer` i prikaz `BOMB` |
| `DeathMsg` | `0x1000ab20` | ubica: ubistva u rundi +1, a na headshot i HS +1 |

7. **[V]** Registruje cvar-ove i komande preko engine API-ja, pa ispisuje baner u konzolu.

## 2. Crtanje (HUD_Redraw)

**[V]** Redosled svakog frejma:

1. Ako je bio VidInit, pravi ponovo 4 fonta. Koristi `CreateFontW` i `wglUseFontBitmapsA` (256 display listi), a širine znakova uzima iz `GetTextExtentPointW`. Visine su 18, 22, 26 i 38 px, plus `Verdana Bold` od 22 px.
   - **Bag u originalu [V]:** ime fonta se šalje kao ANSI string u `CreateFontW`, pa Windows ne nađe Verdanu i uzme zamenski font.
2. Ako je `dj_draw_topbar == 1`, crta topbar (`0x10002ef0`):
   - pozadinu (`0x10003310`)
   - tajmer `m:ss` ili `BOMB` (`0x100030e0`)
   - imena timova (font 38)
   - rezultat iz `TeamScore` i iz `dj_team_X_score`
   - 3 PNG teksture: zastava 1, zastava 2 i sponzor (`0x1000a6c0`, GL quad)
3. Ako je `dj_draw_healthbars == 1`, crta health barove (`0x100015d0`). Za svakog od 32 igrača:
   - entitet dobija preko `GetEntityByIndex`. Preskače ga ako ima `EF_NODRAW`, ako nije igrač ili ako mu je `messagenum` stariji od lokalnog igrača.
   - **HP čita direktno iz memorije `client.dll`:** `client + 0x12b334 + i*0x68`. **[Z]** To je `g_PlayerExtraInfo[i]` u CS klijentu, a klijent ga puni iz poruke `HLTV`.
   - ime čita preko `PlayerInfo_ValueForKey(i, "name")`
   - oružje: `curstate.weaponmodel` pretvara u ime, pa u sprite `d_<oružje>` iz `dj\sprites.txt`
   - tim i C4/defuser: **[Z]** iz `curstate` polja (+0x2DC, +0x314)
   - geometrija: pozadina 200x32 (alfa 0xB2), obojeni kvadrat 32x32, traka HP-a dužine `(w−32)·hp/100` sa sjajem u gornjoj polovini i okvir. Tekst za HP je font 18 centriran sa obrisom, a ime je font 18. Ikonice ide preko engine `SPR_Set` i `SPR_DrawAdditive`, a ogledalo za drugu stranu radi `glScalef(-1,1,1)`.
4. **[V]** `dj_draw_scoreboard` postoji kao cvar, ali `HUD_Redraw` ne zove nijednu funkciju za scoreboard. Statistika iz `ScoreInfo` i `DeathMsg` se skuplja, ali **[?]** se nigde ne prikazuje.

Ostale pomoćne funkcije **[V]**:
- PNG dekoder je ugrađen (lodepng-stil: IDAT, PLTE, tRNS…), a tekstura se pravi preko `glGenTextures` i `glTexImage2D`.
- `0x10004eb0` je pravougaonik u boji (GL quad sa blend-om).
- `0x10004f90` je okvir (`GL_LINE_LOOP` i `glLineWidth`).

## 3. Cvar-ovi i komande [V]

Svi imaju prefiks `dj_`.

- **Komande:** `help`, `reload`, `strip_tag`, `strip_clear_tags`, `swap`, `increment`, `decrement`, `toggle`, `c4timer`, `set_team_1_flag`, `set_team_2_flag`, `set_sponsor`, `debug`
- **Komanda `connect`:** original preimenuje engine komandu `connect` i ispisuje `**Use the plugin-specific command to con…`. **[?]** Nije jasno zašto.
- **Prekidači:** `draw_topbar`, `draw_healthbars`, `draw_scoreboard`
- **Tekst:** `team_1_name`, `team_2_name`, `team_1_score`, `team_2_score`
- **Pozicije:** `*_xpos` i `*_ypos` za `team_N_name`, `topbar`, `sponsor`, `flag_N`, `roundtimer`, `team_N_clanscore`, `team_N_teamscore`, i `ct_1..5` / `t_1..5` za barove. Uz to `topbar_width` i `topbar_height`.

Veličine barova, fontova i ikonica **nisu** cvar-ovi. Sve su konstante u kodu, pa je zato bio potreban hex patch.

## 4. Slabosti originala

1. Zakucani offseti u `hw.dll` i `client.dll`. Svaka druga verzija igre znači pad ili crno crtanje. To je verovatno uzrok pada od `0xc0000005` kad se DLL ubaci prerano: tabele još nisu popunjene, a thread čeka samo da moduli postoje.
2. Bez skaliranja: sve je u pikselima, pa je HUD na 2K sitan.
3. Font je bitmap preko `wglUseFontBitmaps`, bez antialiasing-a i bez skaliranja. Uz to je ime fonta pogrešno prosleđeno.
4. Scoreboard je najavljen, ali nije završen.
5. `hltv.cfg` u paketu na F11 radi `unbindall; exec keda.cfg`, a `keda.cfg` ne postoji. To nije deo DLL-a.

## 5. Plan novog projekta (čist kod, bez kopiranja originala)

Cilj je isti HUD za gledanje HLTV demoa, ali skalabilan i otporan na verziju igre.

**Ubacivanje:** ostaje `HudLauncher.exe` (LoadLibrary). DLL sam čeka da engine bude spreman, umesto fiksnih 30 s.

**Pronalaženje struktura bez zakucanih offseta:**
- `cldll_func_t`: `client.dll` izvozi `HUD_Redraw`, `HUD_Frame`, `HUD_VidInit` i `Initialize`. Treba naći u `.data` sekciji `hw.dll` niz pokazivača koji su baš te adrese, poređane po redosledu iz SDK-a.
- `cl_enginefunc_t`: u `.data` sekciji `client.dll` (`gEngfuncs`) treba naći blok od 40+ uzastopnih pokazivača koji svi pokazuju u `.text` sekciju `hw.dll`.
- Lista user poruka: u `.data` sekciji `hw.dll` treba naći pokazivač na čvor čiji je `name` `"ScoreInfo"` ili neka druga poznata poruka, pa proveriti lanac preko `next`.
- HP: hook poruke `HLTV` (**[Z]** bajt indeks igrača i bajt HP). Tako nije potreban offset u `client.dll`. Ovo treba prvo proveriti u igri.

**Crtanje:**
- Jedan faktor skale `dj_scale` (npr. `ScreenHeight/1080`) množi sve dimenzije: barove, fontove i ikonice.
- Fontovi preko teksturnog atlasa (GDI ili stb_truetype) sa antialiasing-om. Skaliraju se uz `glScalef`, a ne zavise od `wglUseFontBitmaps`.
- Ikonice ostaju engine sprajtovi (`SPR_DrawAdditive`) sa `glScalef`. Već je provereno da engine poštuje modelview.
- PNG: `stb_image` (jedan header).

**Kompatibilnost:** isti nazivi `dj_*` cvar-ova, tako da postojeći `2560x1440.cfg` i `1920x1080.cfg` rade bez izmena. Nove opcije su `dj_scale`, `dj_bar_width`, `dj_bar_height` i `dj_font`.

**Alati:** MSVC 14.51 (VS Build Tools 18, već instaliran), x86, CMake ili jedan `build.bat`. Engine strukture (`cl_enginefunc_t`, `cldll_func_t`, `cl_entity_t`) se pišu ručno po javnom HL SDK-u.

**Redosled rada (procena):**
1. Kostur: inject, pronalaženje tabela, hook `HUD_Redraw`, jedan pravougaonik na ekranu. Oko 1–2 sata.
2. Fontovi, health barovi, HP iz poruke `HLTV`, ikonice. Oko 2–3 sata.
3. Topbar, tajmer, zastave, sponzor, cvar-ovi i komande. Oko 2 sata.
4. Testiranje na pravom HLTV demou, na 1080p i 2K. Oko 1 sat.

## 6. Šta je ostalo nepoznato

- Tačan raspored polja na `hw+0x1829b8` i `hw+0x182a7c`.
- Format poruke `HLTV` u ovom `client.dll`.
- Zašto original preimenuje `connect`.
- Funkcije topbara nisu pročitane instrukciju po instrukciju. Raspored elemenata je izveden iz poziva i cvar-ova.
