# Wacki — architektura portu

Wysokopoziomowa mapa modułów, scene lifecycle i per-frame tick.
Pary tematyczne: [script-vm.md](script-vm.md) (główna tablica
opcode'ów VM), [per-entity-vm.md](per-entity-vm.md) (per-entity VM),
[audio-pipeline.md](audio-pipeline.md),
[entity-system.md](entity-system.md), [pe-loader.md](pe-loader.md),
[asset-format.md](asset-format.md), [flic-decoder.md](flic-decoder.md),
[platform-hal.md](platform-hal.md).

---

## 1. Module map

```mermaid
flowchart TB
    main[main.c<br/>argc/argv, SIGINT]
    dataroot[data_root.c<br/>szukanie Dane_02.dta]
    platform[platform/<br/>okno, wejście, audio,<br/>pliki, save]
    pe[pe_loader.c +<br/>embedded_wacki_pe.c<br/>WACKI.EXE slice table]

    main --> dataroot
    main --> platform
    dataroot --> platform

    game[game.c<br/>stage loop + stage loader]
    scene[scene/<br/>komnata, play_loop,<br/>frame_tick, click_queue,<br/>actor_walk, bg_mask, ...]

    main --> game
    main --> menu
    menu --> game
    game --> scene

    vm[vm/<br/>main.c — 84 opcodes<br/>parser, script_obj]
    actor[actor/<br/>vm.c — 37 opcodes<br/>walker, render, alloc, list]
    audio[audio.c +<br/>audio/sfx.c +<br/>music_stream.c]
    arch[archive.c + depack.c<br/>DTA + PKv2]
    assets[assets.c<br/>ANIM/MASK/FILD loader]
    graphics[graphics.c +<br/>anim/paint_primitives.c +<br/>anim/alpha_blit.c]
    save[save.c<br/>Wacki.sav r/w]
    flic[audio/cutscene.c + flic.c +<br/>flic/decoder.c<br/>AVI cutscenes]
    hud[hud/<br/>panel, inventory,<br/>items, cursor]
    menu[menu/<br/>main_menu, slot_picker,<br/>chapter_select, options,<br/>port_attribution]
    text[text/<br/>balloon, dialog]
    font[font.c<br/>Futura.30]

    scene --> vm
    scene --> actor
    scene --> audio
    scene --> hud
    game --> arch
    game --> assets
    scene --> pe
    vm --> pe
    vm --> assets
    assets --> arch
    actor --> graphics
    audio --> arch
    text --> font
    menu --> save
    game --> flic
    menu --> flic

    bridge[script_bridge/<br/>ScriptCall* — opcody<br/>na encjach i palecie]
    vm --> bridge
    bridge --> actor
```

`src/stubs.c` trzyma resztki: kilka wspólnych zmiennych (`g_actor`,
`g_komnata_flags`) i puste odpowiedniki funkcji DirectDraw z oryginału.

Tools (źródła w `tools/`):

| Tool | Co robi |
|---|---|
| `dta-extract` | Wyrzuca wszystkie pliki z `Dane_NN.dta` na dysk |
| `pkv2-depack` | Dekompresuje pojedynczy blob PKv2 |
| `embed-pe-data` | Build-time — czyta `WACKI.EXE`, emituje `src/embedded_wacki_pe.c` |
| `dta-validate.sh` | Regresja byte-perfect depack (1782 SHA-256) |
| `smoke-runner.sh` | Uruchamia grę headless na ograniczony czas. Kody wyjścia: 0 = OK, 1 = brak binarki albo zły argument, 2 = gra nie znalazła danych lub nie wczytała etapów, 3 = crash albo błąd sanitizera |
| `build-miyoo.sh`, `build-portmaster.sh`, `build-ps2.sh`, `build-ps2-iso.sh` | Cross-compile w Dockerze |
| `pack-macos-app.sh`, `pack-miyoo.sh`, `pack-portmaster.sh`, `pack-ps2.sh` | Pakują gotową binarkę do wydania |
| `gen-changelog.sh`, `gen-ps2-icon.py` | Lista zmian do wydania; ikona save'a na PS2 |

Przeglądarka assetów (`make viewer`) to osobny podprojekt w
[`assets-explorer/`](../assets-explorer/README.md).

---

## 2. Ścieżka startu

```
int main(argc, argv)
└── WackiMain
    ├── plat_system_early_init → przygotowanie systemu (katalog roboczy
    │                            w .app na macOS, wacki.log na Windows, …)
    ├── ConfigLoad             → wacki.cfg, potem zmienne WACKI_SCALE / …
    ├── parse_cli_args + apply_env_overrides
    ├── log_version_banner     → „Wacki port vX.Y.Z (build …)"
    ├── FindDataRoot           → szukaj Dane_02.dta; brak = komunikat, kod 1
    ├── PlatformInit           → SDL_Init + Window + Renderer + Texture
    ├── InitializeGameSubsystems
    │   ├── InitializeDirectSound        (audio device mixera)
    │   ├── OpenDtaArchiveFile("Dane_02.dta")
    │   ├── LoadScriptFile dla Item.scr, Wacky.scr, Gadki.scr
    │   └── PreloadCommonAssets → BuildStageTable, bohaterowie, ikony
    │                             przedmiotów, kursory, Futura.30
    ├── (--play-avi / --test-cutscenes: zagraj i wyjdź)
    └── RunMainGameLoop                  (menu/main_menu.c)
        ├── LoadSaveStateOrInitialize → ApplySavedSettings
        └── intro Dane_10 → menu tytułowe (RunMenuScene):
            ├── „Maluch"  → prolog, ekran ładowania,
            │               RunGameStageLoop(FULL_RESET)
            ├── projektor → film.wyc i jeszcze raz intro
            ├── wczytaj   → slot picker, RunGameStageLoop(SAVE_LOAD)
            ├── autorzy   → Dane_12 + ekran o porcie
            └── wyjście   → Pytanie (tak/nie)
```

Danych z WACKI.EXE nie trzeba ładować: są wlinkowane w binarkę, a
`PeLoaderRead` tylko tłumaczy adresy (→ [pe-loader.md](pe-loader.md)).

---

## 3. Per-frame tick (w trakcie gry)

```mermaid
sequenceDiagram
    participant Loop as play_loop.c
    participant Tick as ProcessGameFrameTickInner
    participant Plat as platform_sdl.c
    participant VM as actor/vm.c
    participant Wlk as actor/walker.c
    participant Hit as scene/hit_test.c
    participant Snd as audio/sfx.c
    participant Rend as actor/render.c
    participant HUD as hud
    participant GR as graphics.c

    Loop->>Tick: ProcessGameFrameTickInner
    Tick->>Plat: PumpEvents — zdarzenia SDL, pad, wirtualny kursor
    Tick->>Tick: refresh_frame_deltas — g_frame_delta_ms/ticks
    Tick->>GR: tło .pic + PaintSceneBgAtlasIfAny
    Tick->>Hit: PanelHitTest + ClickHitTest — co jest pod kursorem
    Tick->>Tick: HandleSceneInput — LPM/PPM → DispatchClickEvent
    Tick->>VM: EntityWalkerTick — per-entity VM
    VM->>Wlk: krok walkera
    VM->>Snd: TriggerFrameSfx — przy ustawieniu klatki
    Tick->>Tick: UpdateActorMovement, FlushQueuedClicks, TickSpeechBalloon
    Tick->>Rend: EntityRenderAll — sort po foot_y, blit do shadow, maski
    Tick->>HUD: PaintHudOverlay, UpdateCursorState, PaintCursor
    Loop->>GR: FlushFrameToPrimary
    GR->>Plat: PlatformPresent — SDL_LockTexture + RenderCopy
    Loop->>Snd: TickMenuMusic
    Loop->>Loop: klawisze: ESC, SPACE, F5, F9, F3, F12
    Loop->>Loop: EnginePaceFrame — deadline-aware 33ms cap
```

Dopóki działa skrypt albo ładuje się komnata, `HandleSceneInput` nic nie
robi. Skrypt, który czeka (op FRAME_TICK, WAIT_MS, chodzenie, dialog), sam
kręci tą samą klatką.

Klawiatura w pętli głównej:
- `ESC` → koniec etapu, powrót do menu tytułowego, bez pytania
- `SPACE`, `TAB` → toggle `g_active_actor` (Ebek ↔ Fjej), tak jak PPM.
  SPACE tylko tam, gdzie jest prawdziwa klawiatura
- `F5` → `QuickSaveToSlot(0)`
- `F9` → `QuickLoadFromSlot(0)`
- `F11` → pełny ekran
- `F12` (na Androidzie Wstecz) → Pytanie, czy wyjść do menu
- `F3` → statystyki sesji do loga (poziom INFO, więc na wydanym buildzie z `-v`)

Frame pacing: `EnginePaceFrame(target_ms)` z `src/timer.c` to
deadline-aware sleep — śpi tylko `target_ms - work_ms`, nigdy nie
dodaje pełnego delay'a na górze nadszarpniętej klatki. Używają go wszystkie
pętle, które rysują klatki: `play_loop.c`, czekające opcody w `vm/main.c`,
`actor_walk.c`, menu, dialogi i ściemnianie.

---

## 4. Cykl życia sceny

```
RunGameStageLoop(flags)                    jedna iteracja = jeden etap
  ├── prepare_stage_state
  │   ├── FULL_RESET (0x02): wyzeruj script_vars, ResetInventory, LoadStage(1)
  │   └── SAVE_LOAD (0x10): zostaw stan z save'a albo z wybranego etapu
  ├── LoadKomnataScene(g_cur_komnata)
  ├── play_demo_scene                      → pętla z §3
  │   └── kończy się, gdy ustawiony jest g_game_over_code
  │       (skrypt, ESC, F12, zamknięcie okna)
  ├── ReleaseRoom, ResetFrameSfxState
  └── epilog według g_game_over_code (najpierw ściemnienie):
      ├── 1 → śmierć: Dane_14.dta, menu tytułowe
      ├── 3 → outro etapu → mapa wyboru rozdziału (menu/chapter_select.c)
      │       → przejście → intro nowego etapu → następna iteracja
      ├── 4 → outro + przejście bez mapy, menu tytułowe
      ├── 2 → ESC albo F12: menu tytułowe
      └── 99 → zamknięcie okna: koniec programu
```

Gdy na mapie wszystkie cztery etapy są skończone, najpierw leci
`Dane_13.dta`, a mapa pokazuje zielony przycisk finału (etap 5).

Zmiana komnaty nie wychodzi z pętli. Op `0x20` (`ScriptGoToKomnata`),
wczytanie save'a z menu i F9 wołają `LoadKomnataScene(id)` w miejscu:

```
LoadKomnataScene(id)                       (scene/komnata_scene.c)
  ├── zresetuj walkery bohaterów, zwolnij tło i maskę chodzenia, ucisz muzykę
  ├── LoadKomnata(id)                      (scene/komnata.c)
  │   ├── ReleaseRoom                      (Ebek i Fjej zostają)
  │   ├── perspektywa, [sampl] komnaty
  │   ├── PanelPageSwap                    (pierwsze 6 slotów ekwipunku)
  │   ├── RunScriptInterpreter(enter_script)
  │   ├── dwa ticki klatki                 (jednorazowe elementy tła)
  │   └── drugi skrypt komnaty, jeśli jest
  ├── tło <komnata>.pic i, jeśli skrypt jej nie ustawił, maska <komnata>.fld
  └── PlayRoomMusic, czyste odrysowanie tła
```

---

## 5. Script VMs

Dwie powiązane maszyny wirtualne — szczegóły w osobnych dokumentach:

| VM | Plik | Opcode'y | Trigger | Dokument |
|---|---|---:|---|---|
| Main | `src/vm/main.c` | 84 (0x00..0x57) | DispatchClickEvent, skrypty wejścia do komnaty, op 0x24/0x25 | [script-vm.md](script-vm.md) |
| Per-entity | `src/actor/vm.c` | 37 (0x00..0x24) | `EntityWalkerTick` raz na klatkę per active entity | [per-entity-vm.md](per-entity-vm.md) |

Wspólne globalne state:
- `g_script_vars` — globalna tablica u32, z której save trzyma 0x129 wpisów
- `g_return_reg` (= `g_script_vars[4]`) — rejestr powrotu
- `g_active_actor`, `g_cur_etap`, `g_cur_komnata`

Główny VM zarządza scenariuszem (dialogi, click handlery, enter_scripts).
Per-entity VM zarządza pojedynczymi sprite'ami (walk, anim cycle, frame
oscillation, walk-to-target). Obie mają nagłówek instrukcji `[op:u8][len:u8]`,
ale `len` liczą inaczej: main VM w dwordach (instrukcja = `len*4` bajtów),
per-entity VM w słowach u16 (`len*2`).

Bytecode obu siedzi w danych WACKI.EXE. Pliki `.scr` to zwykły tekst:
dźwięki, głosy przedmiotów i dialogi.

---

## 6. Audio

Pełen opis: [audio-pipeline.md](audio-pipeline.md). Skrót:

- **Mixer** (`src/audio.c`): single `SDL_AudioDevice`, 22050 Hz S16,
  wewnętrznie zawsze stereo. 16 kanałów (0 = music, 1 = dialog,
  2..5 = tło komnaty, 6..15 = SFX pool). SFX mają panoramę z pozycji
  encji na ekranie. Opcje z okna SOŁUND zmieniają gotowy miks.
- **mmiyoo compat**: gdy backend daje mono (Miyoo Mini Plus), mixer
  callback downmix'uje L+R → 1 channel po finalnym mixie. `s_dev_chans`
  trzyma actually-negotiated channel count.
- **`[sampl]` triggery**: `Wacky.scr` ma per-(`[etap]`,`[komnata]`)
  sekcje z `[sampl] WAV1 WAV2 ... (N,M)` definicjami. Parser
  (`src/audio/sfx.c::ParseSamplTagsForKomnata`) ładuje to do
  `g_sfx_table[]`. `TriggerFrameSfx(asset, frame)` wołane gdy
  per-entity VM ustawia klatkę — startuje/zatrzymuje wav-y
  zgodnie z tuplami. O zapętleniu decyduje chunk `smpl` w pliku WAV.
- **Tło komnaty**: linie `[sampl]` komnaty spoza `[animacja]` grają wszystkie
  naraz, w pętli.
- **AVI cutscene audio**: `src/flic.c` otwiera **własny** SDL_AudioDevice
  na czas odtwarzania (mixer oddaje swój przez `mixer_release`, bo mmiyoo
  nie supportuje multi-device). Mixer otwiera go znowu przy pierwszym
  dźwięku po filmie.

---

## 7. Renderer (graphics.c)

8-bit paletted back-buffer (`g_back_shadow`, 640×480). Każdy blit
celuje w ten shadow; `FlushFrameToPrimary` uploaduje go do
`SDL_Texture` przez 8→32 palette LUT.

Path prezentacji (`PlatformPresent`):
1. `SDL_LockTexture` → mapuje GPU memory texture jako pisaczowa
2. LUT loop: `shadow[i]` (u8 indeks) + `palette_rgb[idx*3]` → ARGB pixel
3. `SDL_UnlockTexture` commit'uje
4. `SDL_RenderCopy` + `SDL_RenderPresent`

Eliminuje jedno 1.2 MB memcpy per frame vs naive `SDL_UpdateTexture`
(który robi expand do staging buffera + drugi copy). Fallback path jest
zachowany jeśli Lock zawiedzie.

Rodziny blit'ów:

| Funkcja | Use case |
|---|---|
| `BlitSpriteToBackbuffer` | flat 8bpp copy z color-key'em |
| `PaintImageToBackbuffer` | flat 8bpp copy bez color-key'a |
| `BlitSpriteScaledColorKey[Flip]` | sprite'y w skali: perspektywa bohaterów, sprite'y podwojone (2x) |
| `BlitAlphaScaled[ToBackbuffer]` | alpha-plane scaled blit — 3 tryby; dziś wołają go tylko testy |
| `DepackRleFrame` | rozpakuj RLE-encoded ANIM frames (kind=3) |

Tryby `BlitAlphaScaled`:
- 0 = nearest neighbor z x-step LUT
- 1 = 1D horizontal box filter + RGB12 kwantyzacja
- 2 = 2D box filter + RGB12 kwantyzacja

Tint przez `SetAlphaTint(rgb)` (R w najniższym bajcie, 0x808080 = identity); LUT-y auto-rebuilds
przy `InstallPalette`. Renderer używa z tego tylko `TintPixels`: przebarwia
klatki sprite'ów z flagą `0x10` w pokojach ze źródłami światła (op `0x41`).

Bohaterów za scenerią chowają maski: po narysowaniu sprite'a z flagą
CUT_BY_MASKS `actor/render.c` przywraca tło tam, gdzie leży włączona maska
stojąca bliżej niż on (→ [entity-system.md](entity-system.md#maski)).

---

## 8. System Entity

Pełen opis: [entity-system.md](entity-system.md). Skrót:

- Każdy obiekt sceny = `Entity`, blok pamięci dostępny przez byte-offsety
  z `include/entity_offsets.h` (makro `EOFF(e, off, type)`)
- Cztery wartości `kind`: 1 (wczytany asset), 2 (sprite), 3 (maska
  zasłaniająca sprite'y), 4 (niewidoczny click payload sprite'a albo maski)
- Dwie listy: **render list** (Z-sorted by foot_y, blit back-to-front)
  i **click list** (cele hit-testu)
- **Update table** osobno — `RegisterEntityForUpdate(e, kind, id)`
  rezerwuje logical `(kind, id)`. Lookup LIFO żeby skrypty mogły
  shadow'ować i restoreować registracje.

---

## 9. Save / load (save.c)

Pełen opis (atomic write, slot lifecycle, kompatybilność z oryginałem):
[save-file.md](save-file.md). Skrót:

```
WackiSaveFile (na dysku = w pamięci):
├── magic         "SAVE"
├── settings      WackiSettings (światło, przejścia, dźwięk, dialogi)
└── slots[10]     WackiSlot:
                  ├── stage_indicator (komnata id; 0 = empty slot)
                  ├── etap_id (1..5)
                  ├── name[30]
                  ├── script_vars[0x129]
                  ├── entity_state[0x11C]
                  ├── scene_snapshot[0x1E]           (ekwipunek)
                  └── world_default_snapshot[0x2664] (miniaturka)
```

API:
- `LoadSaveStateOrInitialize` — czyta Wacki.sav albo zakłada puste sloty
- `LoadSaveSlot(idx)` — restore vars + LoadStage(etap)
- `WriteSaveFile` — dump g_save z powrotem na dysk (atomic write
  via tmp+rename, na Windows `MoveFileEx` zamiast `rename`)
- `QuickSaveToSlot(idx)` / `QuickLoadFromSlot(idx)` — F5/F9

---

## 10. Targety builda (Makefile)

| Target | Output | Uwagi |
|---|---|---|
| `make` / `make all` | `dist/wacki` + tools | Default release build |
| `make engine` | `dist/wacki` | Tylko engine |
| `make tools` | `dist/dta-extract`, `dist/pkv2-depack` | Asset tools |
| `make viewer` | `assets-explorer/dist/wacki-viewer` | Przeglądarka assetów |
| `make debug` | `dist/wacki-debug` | `-O0 -g -fsanitize=address,undefined` |
| `make test` | `dist/run-tests` | Testy jednostkowe, bez SDL2 i danych gry |
| `make test-asan` | `dist/run-tests-asan` | Te same testy pod ASan + UBSan |
| `make miyoo` | `dist/wacki-miyoo` | Cross-compile via Docker dla armv7l (Miyoo Mini Plus) |
| `make ps2` / `make ps2-iso` | `dist/wacki-ps2.elf` / ISO z danymi gry | Cross-compile via Docker (ps2dev) |
| `make run` | (uruchamia `./dist/wacki`) | Quick test |
| `make clean` | — | Wyrzuca cały `dist/` i wygenerowany `src/embedded_wacki_pe.c` |

PortMaster buduje `tools/build-portmaster.sh`, a Androida Gradle
(→ [android/README.md](../android/README.md)). Każda binarka zależy od
wszystkich nagłówków, więc po zmianie w `.h` wystarczy zwykłe `make`.

Default CFLAGS: `-O2 -Wall -Wextra -Wpedantic`.
Knob `STATIC_SDL2=1` włącza static link + size opts (`-Os`, section GC,
LTO na desktopie). `TARGET=miyoo|portmaster|ps2` wybiera `mk/<target>.mk`
(→ [platform-hal.md](platform-hal.md)).

## 11. Flagi runtime

CLI flags i odpowiadające im env vars konsumowane przez engine. CLI
ma pierwszeństwo nad ENV, a ENV nad `wacki.cfg`. Flagi i zmienne działają w
jednym uruchomieniu: `ConfigSave` zapisuje tylko to, co gracz zmienił w grze
(pierwszy wybór trybu, F11, rozmiar okna). Parser i
`apply_env_overrides` są w `src/main.c`, zmienne okna czyta `src/config.c`.
Nieznane flagi są pomijane bez słowa.

**Display / okno:**

| Flaga | Env equivalent | Efekt |
|---|---|---|
| `--scale N` | `WACKI_SCALE=N` | Window N×640 × N×480, N od 1 do 8 (framebuffer dalej 640×480) |
| `--scaler MODE` | `WACKI_SCALER=MODE` | `nearest` / `linear` / `best` — jakość upskalingu |
| `--fullscreen` / `-f` | `WACKI_FULLSCREEN=1` | Borderless desktop fullscreen (F11 toggle w grze) |

**Dane gry:**

| Flaga | Env equivalent | Efekt |
|---|---|---|
| — | `WACKI_PATH=...` | Katalog z `Dane_*.dta`, sprawdzany jako pierwszy. Dalej: katalog roboczy i `./data`, katalog binarki, dyski i płyty, na desktopie okno wyboru folderu |

**Logging:**

Domyślny `g_log_min_level` zależy od buildu: **`WARN`** w release (cicho —
wydany port nie spamuje `INFO`), **`INFO`** w dev (`-DWACKI_VERBOSE`).
Linia z wersją wypisuje się zawsze, także w release; chowa ją dopiero poziom
`ERROR`.

| Flaga | Env equivalent | Efekt |
|---|---|---|
| `-v` / `--verbose` | `WACKI_LOG_LEVEL=trace` | Min level = `TRACE` (`TRACE`/`DEBUG` wymagają `-DWACKI_VERBOSE`) |
| `-q` / `--quiet` | `WACKI_LOG_LEVEL=error` | Min level = `ERROR` (tylko błędy) |
| — | `WACKI_LOG_LEVEL=<trace\|debug\|info\|warn\|error>` | Ustaw poziom na wydanym buildzie bez rekompilacji; `-v`/`-q` wygrywa |
| — | `WACKI_INPUT_DEBUG=1` | Dump keydown/mousedown event w `platform_sdl.c` |

**CI / smoke / dev:**

| Flaga | Env equivalent | Efekt |
|---|---|---|
| `--headless` | `WACKI_HEADLESS=1` | Skip Window/Renderer/Texture (dummy SDL drivers) |
| `--start-stage N` | `WACKI_START_STAGE=N` | Dev: zamiast menu i intra mapa wyboru rozdziału, etapy 1..N-1 zaliczone (N = 1..5) |
| `--play-avi <DANE_NN.dta>` | — | Pojedyncza próba odtworzenia konkretnego AVI |
| `--test-cutscenes` | — | Batch sweep wszystkich cutscenek (`implies --no-pacing`) |
| `--no-pacing` | — | Wyłącz `SDL_Delay` pacing klatek (decode jak najszybciej) |

CI (`.github/workflows/build.yml`) puszcza `make test` i `make test-asan`,
a obok buduje macOS arm64, Linux x86_64, Windows x86_64 (MSYS2/mingw), Miyoo
Mini Plus armv7l, PortMaster aarch64 + armhf, PS2 i Androida. Push tagu `v*` automatycznie publikuje artefakty na GitHub Releases
i, jeśli jest klucz, na itch.io.
