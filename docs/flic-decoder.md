# Cutscenes — AAFLC w kontenerze AVI

Wacki używa krótkich filmików (intro, śmierć, przejścia między etapami)
zapisanych jako **AAFLC** (Autodesk Animator FLIC) opakowane w
**RIFF AVI**. Oryginał polegał na Win 9x'owym MCI AVIVideo +
`VIDEO.DRV` (FLCCODEC NE DLL) — port wykonuje własny portable
dekoder w C, walking po kontenerze AVI ręcznie.

Pliki implementacji:

| Plik | Co robi |
|---|---|
| `src/audio/cutscene.c` | `PlaySceneCutsceneAvi(name)`: szuka pliku w cwd, `g_data_root` i `./data` |
| `src/flic.c` | `PlayFlicAviFile`: przejście po kontenerze AVI, kolejkowanie audio, pacing, skip |
| `src/flic/decoder.c` | Dekoder pojedynczych klatek FLIC (palety, BRUN, DELTA_FLC, BLACK, COPY) |

Filmy to osobne pliki `Dane_NN.dta` (→ [tabela na końcu](#skąd-cutsceney)).
Jest ich 16, razem ~260 MB.

## Wysokopoziomowy pipeline

```mermaid
flowchart TB
    A[PlayFlicAviFile path] --> B[avi_open_stream<br/>64 KB nagłówka do RAM]
    B --> C[avi_parse_header<br/>avih + strl, początek movi]
    C --> D{ma audio?}
    D -- tak --> E[plat_avi_audio_begin]
    D -- nie --> F[skocz do pierwszego chunk'a movi]
    E --> F
    F --> G[stream_pump_one, aż audio ma 750 ms zapasu<br/>i jest klatka w ringu]
    G --> H{klatka w ringu?}
    H -- nie, koniec pliku --> P
    H -- tak --> I[flic_decode_frame<br/>FlushFrameToPrimary<br/>PlatformPumpEvents]
    I --> K{klik / klawisz / quit?}
    K -- tak --> L[plat_avi_audio_flush]
    K -- nie --> O[poczekaj do terminu klatki<br/>liczonego od pierwszej]
    O --> G
    L --> P[avi_close<br/>plat_avi_audio_end]
```

## AVI container — przejście przez chunk'i

RIFF AVI to drzewko 8-bajtowych chunk'ów: `[4-byte FourCC][4-byte size]
[data]`. LIST'y dodają 4-bajtowy typ na początku body. Wacki AVIs mają
prosty layout:

```
RIFF [size] "AVI "
  LIST "hdrl"
    avih       — main header (fps_us, width, height, total frames)
    LIST "strl"
      strh     — stream header (auds / vids)
      strf     — stream format (WAVEFORMATEX dla auds, BITMAPINFO dla vids)
    LIST "strl"
      … (drugi stream — typowo audio jeśli pierwszy był video)
  LIST "movi"
    00dc       — video frame chunk (FLIC body)
    01wb       — audio chunk
    00dc
    01wb
    …
```

Plik jest **streamowany**, nie ładowany w całości (`Dane_11.dta` ma ponad
110 MB, a odtwarzanie idzie tylko do przodu). W RAM-ie naraz są:

- 64 KB prefiksu z nagłówkami (zwalniane po parsowaniu),
- jeden bufor na bieżący chunk audio,
- ring do 32 klatek, które czekają na wyświetlenie.

`stream_pump_one` czyta jeden chunk `movi`:
1. `00dc` → klatka do ringu
2. `01wb` → `plat_avi_audio_push`
3. inny tag → pomiń
4. koniec `movi`, ucięty odczyt albo rozmiar wychodzący poza `movi` →
   koniec filmu

Przejście do następnego chunk'a (`riff_next_chunk`) liczy się w 64 bitach i
pilnuje word-alignment. Uszkodzony rozmiar bliski 4 GB nie zawinie się więc
na ten sam chunk i pętla zawsze się kończy.

## FLIC frame chunks — co dekoder potrafi

Każdy `00dc` body to FLIC frame header (`[u32 size][u16 magic=0xF1FA]
[u16 chunk_count][u8 reserved[8]]`), potem `chunk_count` chunk'ów o
nagłówku `[u32 size][u16 type]`:

| ID | Nazwa | Co robi | Klatki we wszystkich 16 filmach |
|---:|---|---|---:|
| 4 | `COLOR_256` | Aktualizacja palety RGB888, packet-encoded | 16 (pierwsza klatka) |
| 7 | `DELTA_FLC` | Line-skip + RLE delta vs poprzednia klatka | 13800 |
| 11 | `COLOR_64` | Jak `COLOR_256`, ale składowe 6-bit (VGA) | 0 |
| 13 | `BLACK` | Wypełnia shadow buffer kolorem 0 | 0 |
| 15 | `BRUN` | Full-frame run-length-encoded image | 16 (pierwsza klatka) |
| 16 | `COPY` | Uncompressed 8bpp full frame | 0 |
| 18 | `PSTAMP` | Miniaturka, ignorowana | 16 (pierwsza klatka) |

Klatek jest razem 19509. Te bez żadnego chunk'a po prostu powtarzają
poprzedni obraz. Nieznany typ jest pomijany.

Rozmiary w pliku są niezaufane: klatka większa niż 640×480 jest odrzucana
przed dekodowaniem, długość chunk'a jest przycinana do tego, co zostało w
buforze, a każdy odczyt i zapis w dekoderach ma granicę.

### COLOR_256

```
[u16 packet_count]
foreach packet:
  [u8 skip_count]   — advance index cursor o tę liczbę
  [u8 copy_count]   — 0 oznacza 256 (special case)
  [u8 r, u8 g, u8 b] × copy_count
```

Każdy packet aktualizuje fragment palety, wprost w `g_palette_rgb`. LUT'u
RGB12 nie przelicza: to robi dopiero `InstallPalette`, gdy gra ładuje
paletę następnego ekranu.

### BRUN (Byte Run Length)

Pełna klatka 640×480, line-by-line:
```
foreach line (h):
  [u8 packet_count]  — ignorowane
  pętla packet'ów aż wypełni szerokość:
    [s8 count]
    jeśli count >= 0:  [u8 value]; emit count × value
    jeśli count < 0:   emit -count surowych bajtów
```

Pierwsza klatka filmu to zawsze BRUN (klucz), kolejne to DELTA_FLC.

### DELTA_FLC

Koduje *różnicę* względem poprzedniej klatki:

```
[u16 line_count]                      — linie, które coś zmieniają
dopóki line_count > 0:
  [u16 opcode], dwa najstarsze bity:
    11 (0xC000):  przeskocz -(s16)opcode linii w dół; nie liczy się jako linia
    10 (0x8000):  ostatni pixel linii = opcode & 0xFF; linia gotowa
    inaczej:      opcode = liczba packet'ów w tej linii
  foreach packet:
    [u8 skip]    — o tyle pikseli w prawo
    [s8 count]:
      jeśli count >= 0:  [u8 a, u8 b] × count   (surowe pary)
      jeśli count < 0:   [u8 a, u8 b]; emit -count × (a, b)
```

NOTE: w specyfikacji FLC po opcode `10` idzie jeszcze licznik packet'ów tej
samej linii (to dodatek dla nieparzystych szerokości), a port kończy na nim
linię. Żaden z 16 filmów tego opcode'u nie używa.

Implementacja: `flic_delta_flc` w `src/flic/decoder.c`.

### BLACK / COPY

`memset(g_back_shadow, 0, w*h)` / `memcpy(g_back_shadow, body, w*h)`
(krótsze body → kopia tego, co jest).

## Audio playback

Audio to drugi stream (`LIST "strl"` z `auds`). We wszystkich filmach jest
to 22050 Hz mono S16, w chunk'ach po ok. 1 sekundzie, czyli jeden `01wb` na
10 klatek.

Cutscene ma **osobny** `SDL_AudioDevice` w trybie kolejki
(`plat_avi_audio_*`), a nie kanał głównego mixera. Powody:

1. **mmiyoo SDL backend ma tylko jeden slot na device.** Dlatego
   `plat_avi_audio_begin` najpierw zamyka mixer (`mixer_release`). Mixer
   otwiera się sam przy pierwszym dźwięku po filmie.
2. **Format AVI ≠ format mixera** (mono vs stereo).
3. **Bufor**: 4096 sampli (~185 ms przy 22050 Hz) zamiast krótkiego bufora,
   którego potrzebują SFX.

Device może wrócić z innym formatem, niż prosiliśmy: WASAPI gra w
częstotliwości systemu (44.1/48 kHz), mmiyoo tylko mono. Wtedy każdy chunk
przechodzi najpierw przez `SDL_AudioStream`, który przelicza częstotliwość i
kanały.

### Zapas audio

Device opróżnia kolejkę w swoim tempie, więc wolniejsza klatka mogłaby ją
wysuszyć. Pętla czyta dlatego naprzód, aż w kolejce jest
`AUDIO_CUSHION_MS` = 750 ms dźwięku, a klatki minięte po drodze odkłada do
ringu.

PS2 działa inaczej: bufor audsrv to ~53 ms, więc
`plat_avi_audio_needs_pump()` zwraca tam 1 i czas do następnej klatki schodzi
na dokładaniu kolejnych chunk'ów (`src/platform/ps2/audio_ps2.c`).

## Pacing

```c
if (frame_count == 0) clock_ms = SDL_GetTicks();
flic_decode_frame(...);  ++frame_count;
FlushFrameToPrimary();  PlatformPumpEvents();
// skip / quit
if (!g_no_pacing) {
    uint32_t due_ms  = clock_ms + frame_count * frame_us / 1000;
    int32_t  late_ms = SDL_GetTicks() - due_ms;
    if (late_ms > MAX_CATCH_UP_MS) clock_ms += late_ms;
    else if (late_ms < 0)          SDL_Delay(-late_ms);
}
```

Termin każdej klatki liczy się od pierwszej, a nie od poprzedniej.
`SDL_Delay` budzi się kilka ms za późno i przy odliczaniu od poprzedniej
klatki te spóźnienia się sumowały: obraz zostawał o całe sekundy za
dźwiękiem, który device gra własnym, dokładnym tempem.

Spóźniona klatka nie czeka, więc krótkie zacięcie nadrabia się samo. Przy
spóźnieniu większym niż zapas audio (`MAX_CATCH_UP_MS` = 750 ms) dźwięk też
już stanął, więc zamiast gonić przesuwa się zegar filmu.

`frame_us` bierze się z `avih` (100000 albo 100110 µs, czyli ~10 fps).
Wartość 0 albo powyżej 1 s jest traktowana jak uszkodzona i zastępowana
10 fps, bo w trakcie czekania gra nie czyta wejścia.

`--no-pacing` wyłącza czekanie całkowicie. `--test-cutscenes` włącza je samo.

## User skip

Przed pierwszą klatką odtwarzacz czyści zaległe kliknięcia i klawisze. Bez
tego klik, który zamknął mapę etapów, od razu przerywał film.

Po każdej klatce sprawdza wejście. Klik (LMB/RMB) albo dowolny klawisz =
skip: `plat_avi_audio_flush()` (pause + clear + unpause) i wyjście z pętli.
Dźwięk urywa się razem z obrazem, jak w oryginalnym `StopAviPlayback`.

## Skąd cutscene'y

| Plik DTA | Co to | Kiedy |
|---|---|---|
| `Dane_10.dta` | Intro gry | Start programu, przed menu; potem po kliknięciu szpuli filmu |
| `Dane_11.dta` | Finał | Koniec etapu 5 (`alt_avi`) |
| `Dane_12.dta` | Napisy | Przycisk napisów w menu (`TITLE_BTN_CREDITS`) |
| `Dane_13.dta` | Przejście do finału | `game_over_code = 3`, gdy wszystkie 4 etapy są ukończone |
| `Dane_14.dta` | Śmierć | `game_over_code = 1` |
| `Dane_21/31/41/51.dta` | Koniec etapu 1/2/3/4 | `game_over_code = 3`, przed mapą etapów |
| `Dane_22/32/42/52.dta` | Wyjazd z etapu 1/2/3/4 | Po wybraniu na mapie następnego etapu |
| `Dane_30/40/50.dta` | Intro etapu 2/3/4 | Zaraz po filmie wyjazdu |

Nazwy filmów etapu (`intro_avi`, `alt_avi`, `alt3_avi`) pochodzą z
deskryptora etapu w embedowanym PE — zob. [pe-loader.md](pe-loader.md).
Kolejność na granicy etapów trzyma `handle_game_over_chapter_pick` w
`src/game.c`. `game_over_code = 4` gra `alt_avi` i `alt3_avi` jeden po
drugim, bez mapy.

## Test coverage

- `tests/test_flic_decoder.c` — dekoder: COPY i BLACK rysują to, co trzeba,
  uszkodzone chunk'i nie wychodzą poza bufory
- `tests/test_flic_stream.c` — przejście po AVI: zdrowy klip gra,
  uszkodzone rozmiary kończą film, absurdalny czas klatki → 10 fps,
  spóźnione pobudki `SDL_Delay` się nie sumują
- `tests/test_viewer_vflic.c` — osobny demuxer eksploratora assetów

BRUN i DELTA_FLC nie mają testu porównującego obraz z wzorcem.

Prawdziwe filmy (z danymi gry):

```bash
./dist/wacki --play-avi DANE_30.DTA                 # jeden film
./dist/wacki-debug --headless -v --test-cutscenes   # wszystkie 16, bez pacingu
```

Build z `make debug` uruchomiony z `-v` loguje przy każdym filmie liczbę
zdekodowanych klatek.

## Referencje w kodzie

- **AVI container**: `src/flic.c` — `avi_open_stream`, `avi_parse_header`,
  `parse_avih`, `parse_strl`, `stream_pump_one`, `riff_next_chunk`,
  `avi_close`
- **Odczyt pliku**: `plat_flic_*` (`src/platform/sdl/flic_host.c` z buforem
  1 MB; PS2: `src/platform/ps2/storage_ps2.c`)
- **Audio**: `plat_avi_audio_*` (`src/platform/sdl/audio_sdl.c`; PS2:
  `src/platform/ps2/audio_ps2.c`)
- **FLIC dekoder**: `src/flic/decoder.c` — `flic_decode_frame`
  dispatcher + chunk handlers (`flic_color_256`, `flic_brun`,
  `flic_delta_flc`)
- **Public entry**: `PlayFlicAviFile(const char *path)` w `src/flic.c`
- **Konstanty FourCC**: `FOURCC_LIST`, `FOURCC_HDRL`, `FOURCC_STRL`,
  `FOURCC_MOVI`, `FOURCC_AUDS` na początku `src/flic.c`
