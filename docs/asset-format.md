# Wacki — formaty binarnych assetów

Specyfikacja plików danych z płyty Wackich: kontener archiwum
(`Dane_NN.dta`), kompresja (`PKv2`) oraz poszczególne typy assetów
(`ANIM`, `MASK`, `FILD`, `PIC`, `PAL`).

Wszystkie wartości poza fontem (§8) są little-endian, współrzędne
16-bitowe. Obrazy to 8-bit paletted (paleta z `paleta.pal`, do której
`.pic` domieszcza własną, §6), maski i walkability to 1 bit na piksel.

---

## 1. Kontener — `Dane_NN.dta`

Archiwum DTA trzyma wiele skompresowanych assetów w jednym pliku, a
katalog (też skompresowany) leży na końcu:

```
+-----------+--------------------------------------+
| 'BASE'    | PKv2 blob, PKv2 blob, ...            |
+-----------+--------------------------------------+
| 'SPIS'    | PKv2 blob z katalogiem               |
+-----------+--------------------------------------+
| spis_size | u32, ostatnie 4 bajty pliku          |
+-----------+--------------------------------------+
```

W tym formacie jest tylko `Dane_02.dta`. Pozostałe `Dane_NN.dta` to
zwykłe pliki RIFF: `Dane_01.dta` to WAV z muzyką menu, `Dane_10.dta` i
dalsze to cutsceny AVI (→ [flic-decoder.md](flic-decoder.md)).

### 1.1 Nagłówek
4 bajty: `'BASE'` = 0x45534142. Zaraz za nim (offset 4) zaczyna się
pierwszy blob PKv2, kolejne leżą jeden za drugim. Offset każdego trzyma
katalog.

### 1.2 Katalog (`SPIS`)
Ostatni dword pliku (`spis_size`) mówi, ile bajtów przed nim zaczyna się
blob katalogu. Tuż przed blobem stoi magic `'SPIS'` = 0x53495053, czyli
pod `rozmiar_pliku - (spis_size + 8)`.

Blob to zwykły PKv2 (§2). Po rozpakowaniu jest tablicą wpisów po 16
bajtów. Osobnego licznika nie ma: liczba wpisów = `unpacked_size / 16`
(1782 w `Dane_02`).

| Off | Size | Field | Notes |
|----:|-----:|---|---|
|   0 | 12 | `name` | nul-padded ASCII, wielkie litery (np. `EBEK.WYC`) |
|  12 | 4  | `file_offset` | absolutny byte offset blobu w archiwum |

### 1.3 Lookup flow (port: `src/archive.c`)
```c
OpenDtaArchiveFile(path)  → otwórz plik, sprawdź BASE i SPIS,
                            rozpakuj katalog do RAM (plik zostaje otwarty)
LoadFileFromDta(name, &raw, &sz):
    nazwa → wielkie litery, liniowo po katalogu
    trafienie w RAM cache → kopia z cache
    seek file_offset, header PKv2, reszta blobu, DepackPkv2Buffer → raw
```

Bufor należy do wołającego. Wpis uszkodzony, ucięty albo większy niż
32 MB daje 0, czyli dla wołającego to samo co brak pliku.

RAM cache trzyma do 24 rozpakowanych plików po maks. 64 KB. Istnieje
głównie po to, żeby krótkie SFX nie kosztowały za każdym razem odczytu z
wolnego nośnika (PS2). Assety ekranu tytułowego są w nim przypięte
(`DtaPreload`) bez tego limitu, aż do startu gry.

Na nośnikach z rozróżnianiem wielkości liter `OpenDtaArchiveFile` próbuje
drugi raz z nazwą pliku zamienioną na wielkie litery.

---

## 2. Kompresja — `PKv2`

LZ77 + prefixy variable-length (styl Shannon-Fano). Każdy blob w DTA
zaczyna się 12-bajtowym headerem PKv2:

| Off | Size | Field |
|----:|-----:|---|
|   0 | 4 | `magic` = 'PKv2' |
|   4 | 4 | `compressed_size` (razem z tym headerem) |
|   8 | 4 | `unpacked_size` |

Dalej idzie strumień, a za nim trailer. Offsety trailera liczą się od
ostatniego bajtu blobu (`eot`):

| Off | Size | Znaczenie |
|----:|-----:|---|
| `eot-0x1E` | 4 | długość początkowego literału; bajt niżej zaczyna się strumień (czytany wstecz) |
| `eot-0x1A` | 1 | początkowy bufor bitów |
| `eot-0x19` | 1 | ile bitów w nim zostało (0-8) |
| `eot-0x18` | 6 | zakodowane 12 szerokości bitowych dla długości literałów |
| `eot-0x12` | 6 | zakodowane 12 szerokości bitowych dla offsetów |
| `eot-0x0C` | 12 | bajty z początku bufora, używane przy rozpakowaniu w miejscu |
| `eot` | 1 | tryb: 0 = dane bez kompresji, zwykła kopia |

Zarówno strumień, jak i wynik idą od końca do początku: dekoder czyta
bajty wstecz i zapisuje output od ostatniego bajtu do pierwszego.

Port'owy dekoder żyje w `src/depack.c`:
`int DepackPkv2Buffer(void *src, void *dst, void (*progress)(int))`.
Zwraca 1 albo 0. Uszkodzony strumień (szerokości, długości albo offsety
wychodzące poza bufor) kończy się zerem, bez pisania poza `dst`. Wołający
ręczy tylko za to, że `src` ma `compressed_size` bajtów, a `dst`
`unpacked_size`. Standalone tool `tools/pkv2-depack.c` rozpakowuje
pojedynczy blob.

**Port status:** byte-perfect. `tools/dta-validate.sh` weryfikuje
wszystkie 1782 wpisy z `DANE_02.DTA` przeciwko
`tools/dta-baseline.sha256` i przechodzi.

---

## 3. Atlas ANIM — `.wyc` (`ASSET_MAGIC_ANIM = 'ANIM'`)

Atlasy sprite'ów (aktorzy, propy, przyciski). ANIM, MASK i FILD mają ten
sam 18-bajtowy header:

| Off | Size | Field |
|----:|-----:|---|
|   0 | 4 | `magic` = 'ANIM' (0x4D494E41), 'MASK' albo 'FILD' |
|   4 | 2 | `frame_count` |
|   6 | 2 | offset tablicy szerokości (`off_widths`) |
|   8 | 2 | offset tablicy wysokości (`off_heights`) |
|  10 | 2 | offset tablicy `off_drawX` |
|  12 | 2 | offset tablicy `off_drawY` |
|  14 | 2 | offset tablicy pixel-offsetów |
|  16 | 2 | ANIM: flaga RLE (0 / 1); FILD: offset body (§5); MASK: 0 |

Wszystkie offsety liczą się od początku pliku. Pierwsze cztery tablice to
uint16 na klatkę:
- `off_widths[i]`  — szerokość klatki w pixelach
- `off_heights[i]` — wysokość klatki w pixelach
- `off_drawX[i]`, `off_drawY[i]` — hot-spot klatki. Dla sprite'a bez
  własnej pozycji (tło, przyciski HUD) to po prostu miejsce na ekranie,
  dla aktorów przesunięcie względem punktu stóp.

Tablica pixel-offsetów to `uint32_t` na klatkę: gdzie zaczynają się jej
piksele. Flaga pod `+16` mówi, jak są zapisane: 0 → raw 8bpp (`kind=2`),
niezero → RLE (`kind=3`). W `Dane_02` są 283 atlasy raw i 462 RLE.

Loader (`LoadAssetFromDtaBase`) sprawdza przed użyciem wszystkie tablice,
offsety i rozmiary klatek. Plik, w którym coś wychodzi poza bufor, albo
bez żadnej klatki jest odrzucany w całości (`damaged header, asset
skipped` w logu) i wołający widzi brak assetu.

### 3.1 Kodowanie RLE (`kind=3`)
Każda klatka zaczyna się od 3 bajtów:

| Off | Size | Field | Notes |
|----:|-----:|---|---|
|   0 | 1 | `fill_value` | zwykle 0 = transparent |
|   1 | 1 | `marker_A` | wprowadza run-of-fill |
|   2 | 1 | `marker_B` | wprowadza run-of-arbitrary-value |

Reguły streamu:
- `byte == marker_A` → następny byte = count-1; emit `count` × `fill_value`
- `byte == marker_B` → następny byte = count-1; następny = value; emit `count` × value
- w innym wypadku → emit byte raz

Dekoder: `DepackRleFrame(src, src_len, dst, dst_len)` w `src/graphics.c`.
Długość skompresowanej klatki nie jest nigdzie zapisana, więc `src_len` to
wszystko, co zostało do końca pliku (`AnimFrameRleSrcLen`).

### 3.2 Co wynika z flagi RLE
Port trzyma ją w `AnimAsset.flag_22`. Atlas z flagą (bit 0) dostaje przy
spawnie ścieżkę alpha-plane (entity flag 0x100): `src/actor/render.c`
rozpakowuje klatkę do bufora, nakłada światło (`TintPixels`), skaluje i
rysuje. Od rodzaju atlasu zależy też kształt klikalny sprite'a: raw
testuje piksel 8bpp, RLE cały prostokąt
(→ [entity-system.md](entity-system.md)).

---

## 4. Plik MASK — `.msk` (`ASSET_MAGIC_MASK = 'MASK'`)

Ten sam header co ANIM, ale piksele są 1-bpp packed: `(w+7)/8` bajtów na
wiersz, najstarszy bit = lewy piksel. Maski mają dwa zastosowania:

- walk-behind (op 0x2E, 0x2F, `src/scene/bg_mask.c` i
  `src/actor/render.c`): kształt kawałka tła, który ma zasłonić aktora,
- klikalne regiony: `ClickHitTest` testuje bit pod kursorem.

Szczegóły w [entity-system.md](entity-system.md).

---

## 5. Walkability FILD — `.fld` (`ASSET_MAGIC_FILD = 'FILD'`)

Per-room bitmapa walkability i graf waypointów. Header jak w §3, zawsze z
jedną klatką. Klatka to bitmapa 1-bpp o tym samym układzie co w MASK:

- `off_drawX[0]`, `off_drawY[0]` — origin bitmapy na tle,
- bit ustawiony → walkable, wszystko poza bitmapą → nie.

Czyta ją `is_walkable_at(x, y)` w `src/scene/walkability.c`.

Pod offsetem z `+16` leży body z punktami grafu ścieżek:

```
i16 count | i16 X[count] | i16 Y[count]
```

Loader publikuje je w `g_persp_profile[]` jako `off_drawX[0] - X[i]`,
`off_drawY[0] - Y[i]` (współrzędne ekranowe), maks. 0x22 punktów na pokój.
Mimo nazwy zmiennej z perspektywą nie mają nic wspólnego: to węzły, po
których `ActorWaypointsSceneInit` prowadzi bohaterów wokół przeszkód.

---

## 6. Tła PIC — `.pic`

Statyczne tła pokoi i okien dialogowych, 8-bpp paletted. Pokoje mają
640×400, ekrany pełne 640×480, okna menu mniej.
Format (consumer: `paint_rawb_pic` w `src/anim/paint_primitives.c`):

| Off | Size | Field | Notes |
|----:|-----:|---|---|
|     0 | 4 | `magic` | `'RAWB'` = 0x42574152 |
|     4 | 2 | `w` | szerokość |
|     6 | 2 | `h` | wysokość |
|     8 | 0x300 | `palette` | 256×3 RGB |
| 0x308 | w*h | pixels | flat 8bpp |

Paleta z pliku jest **domieszana** do bieżącej (`MergePalette`): wpisy
czarne (0,0,0) są pomijane, więc nie kasują kolorów, z których korzystają
sprite'y. Obraz mniejszy niż ekran jest centrowany w obszarze 640×400.

---

## 7. Paleta PAL — `.pal`

Pod tym rozszerzeniem są dwa różne formaty.

**Paleta** (`paleta.pal`, `tlo.pal`, `explozja.pal`): flat 256×3 **RGB**
triplety, 768 bajtów, bez headera. Trafia do `g_palette_rgb` przez
`InstallPalette(rgb, first)`, które przebudowuje też LUT RGB12 dla światła
na sprite'ach. NOTE: bajty to R,G,B (nie BGR) — `plat_video_present`
mapuje e[0]→R, e[1]→G, e[2]→B (`src/platform/sdl/video_sdl.c`).

```
+--- byte 0 ---+--- byte 1 ---+--- byte 2 ---+ ...
| R[0]         | G[0]         | B[0]         | R[1] ...
```

**Gotowy LUT RGB12 → indeks palety** (`menu.pal`, `palEE_KK.pal`), 4104
bajty: `u32` 0x444, `u32` nieustalone, potem 4096 bajtów indeksów pod kluczem
`r + (g << 4) + (b << 8)` (po 4 bity na kanał). Port ich nie używa:
`RebuildAlphaQuantLuts` (`src/anim/alpha_blit.c`) liczy ten sam LUT z
bieżącej palety.

---

## 8. Bitmap font Futura.30

Custom bitmap font. Ładowany raz przy starcie (`PreloadCommonAssets`),
parsowany przez `ParseFutFontFile(raw, size)` (`src/font.c`). Wszystkie
wartości są big-endian, offsety w headerze liczą się od `+0x20`:

| Off | Size | Field | Notes |
|----:|-----:|---|---|
| 0x00 | 4 | `magic` | 0x3F3 |
| 0x18 | 4 | `sub_magic` | 0x3E9 (1bpp) albo 0x3EA (kolor) |
| 0x62 | 1 | sentinel | musi być 0x0C |
| 0x6E | 2 | wysokość komórki | w kodzie `baseline` |
| 0x70 | 1 | flagi | bit 0x40 = font kolorowy (wiele płaszczyzn) |
| 0x72 | 2 | domyślny krok kursora | |
| 0x7A, 0x7B | 1+1 | pierwszy i ostatni znak | 32 i 255 w shipped foncie |
| 0x7C | 4 | offset bitmapy | font 1bpp |
| 0x80 | 2 | bajty na wiersz bitmapy | |
| 0x82 | 4 | offset tablicy (bit offset, szerokość) | 2×u16 na glyph |
| 0x86 | 4 | offset tablicy kroków kursora | u16 na glyph |
| 0x8A | 4 | offset tablicy kerningu | i16 na glyph |
| 0x90, 0x9A | 1, 4×N | liczba płaszczyzn i ich offsety | tylko font kolorowy, maks. 8 |

Glyphy leżą obok siebie w jednej szerokiej bitmapie; tablica szerokości
mówi, od którego bitu wiersza zaczyna się dany znak. `futura.30` z
`Dane_02` jest fontem 1bpp, ścieżkę kolorową sprawdza tylko
`tests/test_font_color.c`. Parser odrzuca plik, którego tablice wychodzą
poza `size`.

Używany przez:
- `RenderTextLineToBuffer`: dymek op 0x09 SHOW_TEXT, okno save/load,
  podpis portu w menu
- `MeasureTextLine` dla layoutu

Teksty gry są w CP-1250. Przed rysowaniem dymka 18 polskich znaków
przechodzi przez LUT (`TextTranslationLutInit` w `src/text/balloon.c`) na
sloty 0xC2-0xFB, w których Futura.30 ma ich glyphy.

---

## Reference implementations

| Format | Reader | Writer (tool) |
|---|---|---|
| DTA | `src/archive.c` | `tools/dta-extract.c` |
| PKv2 | `src/depack.c` | `tools/pkv2-depack.c` |
| ANIM | `src/assets.c` (`LoadAssetFromDtaBase`) | eksplorator assetów (PNG, GIF) |
| MASK | `src/assets.c` + `ClickHitTest` | — |
| FILD | `src/assets.c` + `is_walkable_at` | — |
| PIC | `paint_rawb_pic` w `src/anim/paint_primitives.c` | — |
| PAL | `InstallPalette` w `src/graphics.c` | — |
| Font | `src/font.c` | — |

`dta-extract` od razu rozpakowuje PKv2 i zapisuje pliki pod nazwami z
małych liter, do istniejącego katalogu (wpisów jest 1782, więc nie
odpalaj go w katalogu repo):

```bash
make tools
mkdir -p /tmp/wacki-assets
./dist/dta-extract data/Dane_02.dta /tmp/wacki-assets
```

`pkv2-depack <in> <out>` przyda się tylko do surowego blobu wyciętego z
archiwum. Podgląd i eksport do PNG/GIF/WAV:
[assets-explorer](../assets-explorer/README.md).
