# Save / load — `Wacki.sav`

Wacki trzyma stan gry w jednym pliku `Wacki.sav` w katalogu roboczym
gry (`Wacki.app` na macOS: `~/Library/Application Support/Wacki/`).
Format jest **dosłowny dump struktury `WackiSaveFile` z RAM-u**
(123 072 bajtów = 0x1E0C0), bez kompresji. Engine czyta go raz przy
starcie, a pisze (atomically) po każdym save'ie i po wyjściu z menu
opcji, jeśli gracz coś w nim zmienił.

Na PS2 ten sam obraz leży na karcie pamięci w dwóch kopiach
(→ [niżej](#ps2-dwie-kopie-na-karcie)).

## Layout

```
+--- offset 0 ---+--- offset 4 ---+--- offset 12 ---+
| magic 'SAVE'   | WackiSettings  | slot[0]         |
| 4 bytes        | 8 bytes        | 0x3012 bytes    |
+----------------+----------------+-----------------+
                                  | slot[1]         |
                                  | 0x3012 bytes    |
                                  +-----------------+
                                  | … slot[9]       |
                                  +-----------------+
total: 0x1E0C0 bytes (123 072)
```

```mermaid
flowchart LR
    subgraph WackiSaveFile["WackiSaveFile (0x1E0C0 B)"]
        M["magic = 'SAVE'<br/>(4 B, LE)"]
        S["WackiSettings<br/>(8 B)"]
        SLOT0["slot[0]<br/>0x3012 B"]
        SLOT1["slot[1]"]
        DOT["…"]
        SLOT9["slot[9]"]
    end
    M --> S --> SLOT0 --> SLOT1 --> DOT --> SLOT9
```

### Magic + Settings

```c
#define WACKI_SAVE_MAGIC      0x45564153u   /* "SAVE" little-endian */
#define WACKI_SAVE_FILE       "Wacki.sav"

typedef struct WackiSettings {
    uint8_t video_mode, fades_on,     all_sound_on, speakers_swapped;
    uint8_t stereo_on,  full_rate_on, dialogues_on, format;
} WackiSettings;
```

`magic` jest jedynym validator'em — niezgodność = treated as no-file,
silnik resetuje slot table i zapisuje defaults na pierwsze write.

Bajty 4..10 znaczą to samo co w oryginale:

| Bajt pliku | Pole | Przycisk | 1 | 0 | Domyślnie |
|---:|---|---|---|---|---:|
| 4 | `video_mode` | GRAFIKS 0x12 | światło na sprite'ach | bez światła | 1 |
| 5 | `fades_on` | GRAFIKS 0x13 | ekran gaśnie stopniowo | przejście od razu | 1 |
| 6 | `all_sound_on` | SOŁUND 0x12 | dźwięk | cisza | 1 |
| 7 | `speakers_swapped` | SOŁUND 0x16 | głośniki zamienione | zwykła kolejność | 0 |
| 8 | `stereo_on` | SOŁUND 0x14 | stereo | mono | 1 |
| 9 | `full_rate_on` | SOŁUND 0x13 | 22 kHz | 11 kHz | 1 |
| 10 | `dialogues_on` | SOŁUND 0x15 | dialogi (op 0x52/0x53) | pomijane | 1 |
| 11 | `format` | brak | wersja znaczenia bajtów, patrz niżej | stary plik | 1 |

Co opcje dźwięku robią z miksem:
[audio-pipeline.md](audio-pipeline.md#opcje-z-okna-sołund). Przycisk
zmienia sam bajt i obrazek, a słychać to po zamknięciu okna SOŁUND, tak
jak w oryginale.

`fades_on` działa dziś tylko przy końcu gry (`FadeOutToBlack`). Oryginał
gasił i zapalał ekran także przy każdej zmianie pokoju, port tych przejść
nie ma.

### Stare zapisy

Wcześniejsze wersje portu czytały cztery z tych bajtów inaczej: 5 jako
SFX, 6 jako muzykę, 8 jako głosy, 9 jako dymki. Kto wyłączył samą muzykę,
po zmianie znaczeń miałby grę bez żadnego dźwięku. Dlatego bajt 11, którego
oryginał nie używa, a stary port zawsze zerował, mówi, według której
umowy plik powstał:

- `format == 0`: `upgrade_settings` w `src/save.c` ustawia bajty 5, 6, 8
  i 9 na domyślne 1. Bajty 4, 7 i 10 zostają, bo znaczyły to samo albo
  były zerem.
- `format == 1` (`WACKI_SETTINGS_FORMAT`): bajty czytane wprost.

Slotów to nie dotyczy, zapisane gry wczytują się bez zmian. Plik na dysku
dostaje nowy format przy najbliższym zapisie.

Dwa skutki uboczne:

- Plik z gry z 1998 r. też ma tam 0, więc wyłączony w nim dźwięk, stereo,
  22 kHz albo przejścia wracają do wartości domyślnych.
- Nowy plik otwarty w starej wersji portu zostanie odczytany po staremu,
  np. „mono" jako „bez głosów".

### WackiSlot — 0x3012 B per slot

```c
typedef struct WackiSlot {
    uint16_t stage_indicator;            /* +0x00: komnata id; 0 = empty slot */
    uint16_t etap_id;                    /* +0x02: stage 1..5                 */
    char     name[30];                   /* +0x04: display name (Mazovia ASCII) */
    uint32_t script_vars[0x129];         /* +0x22: 297 globalne int32         */
    uint32_t entity_state[0x11C];        /* +0x4C6: 284 per-entity state      */
    uint32_t scene_snapshot[0x1E];       /* +0x936: inventory, 60 × uint16    */
    uint8_t  world_default_snapshot[0x2664]; /* +0x9AE: miniaturka 126×78, 8bpp */
} WackiSlot;
```

Compile-time invariant: `sizeof(WackiSlot) == WACKI_SLOT_SIZE` (0x3012).
Wymuszane przez typedef tablicy o rozmiarze -1 w `include/wacki/types.h`.
Nazwy dwóch ostatnich pól są historyczne i mylące, patrz niżej.

**Co znaczą poszczególne pola:**

- `stage_indicator` = id komnaty gdzie save został zrobiony. Wartość `0`
  oznacza **empty slot** — `LoadSaveSlot` reject'uje takie. Save w
  trakcie menu (cur_komnata=0) jest odmawiany.
- `etap_id` = stage 1..5. Przy load'zie wywołuje się `LoadStage(etap)`
  **przed** restorem zmiennych (kolejność istotna, patrz niżej).
- `name` = display name w UI Save/Load menu, 30 bajtów z NUL na końcu.
  Font umie Mazovię (kody 0x80+), ale menu przyjmuje z klawiatury tylko
  ASCII, do 20 znaków. Domyślne `"Pusty"`; zapis bez wpisanej nazwy
  dostaje `"etap N kM"`.
- `script_vars` = 297 globalnych int32 zmiennych. Wszystko co script'y
  modyfikują przez op `VAR_SET`/`VAR_ADD`/itp. — flagi progressu,
  dialog progres, etc.
- `entity_state` = 142 wpisy po 4 × uint16, po jednym na przedmiot
  (verb-id 0x29 i dalej): id do pokazania w panelu, flaga, że trafił do
  inventory, i dwa pola, których port nie używa.
- `scene_snapshot` = inventory: 60 slotów uint16, `0x26` = pusty slot
  (`Inventory()` w `src/hud/inventory.c`).
- `world_default_snapshot` = miniaturka gry pokazywana w menu Save/Load.
  Robiona przy otwarciu menu opcji; F5 jej nie zmienia.

Pozycji aktorów i klatek animacji w slocie nie ma: load wchodzi do
komnaty od nowa, przez jej enter script.

## Atomic write

```mermaid
flowchart TB
    A[WriteSaveFile] --> B[Open 'Wacki.sav.tmp']
    B --> C[fwrite całego g_save]
    C --> F[fflush + fsync + fclose]
    F --> D{Któryś krok zawiódł?}
    D -- tak --> E[remove tmp + log error,<br/>stary save nietknięty]
    D -- nie --> G[atomic_replace<br/>tmp → real file]
    G --> H{Rename failure?}
    H -- tak --> E
    H -- nie --> J[Done]
```

Bez tej sztuczki: `fopen("Wacki.sav", "wb")` **truncuje natychmiast**
(naive original implementation). Crash między open a fwrite zostawia
**zero-byte Wacki.sav**, a kolejny launch zaczyna z pustymi slotami.
Atomic write via tmp+rename eliminuje to okno.

Liczy się wynik **każdego** kroku, nie tylko `fwrite`: końcówka obrazu
siedzi w buforze stdio, więc na pełnym dysku `fwrite` zwraca sukces, a
błąd zgłasza dopiero `fflush` (albo `fclose`).

Cross-platform abstrakcja:

| OS | Implementacja |
|---|---|
| POSIX (macOS, Linux, Miyoo) | `rename(tmp, real)` — POSIX rename atomically replaces destination |
| Windows | `MoveFileExA(tmp, real, MOVEFILE_REPLACE_EXISTING)` — Win32 `rename` odmawia overwrite'a, więc używamy `MoveFileEx` |
| PS2 | bez pliku tymczasowego i rename, zob. niżej |

Wrapper `atomic_replace` w `src/platform/sdl/save_host.c` zawiera `#ifdef _WIN32` switch.
Gdy zapis się nie uda, `WriteSaveFile` i `QuickSaveToSlot` zwracają 0,
a F5 i menu Save pokazują graczowi okno błędu (`PlatformShowMessageBox`).
Slot zostaje wypełniony w pamięci, więc F9 działa do końca sesji, a
następny udany zapis utrwali go na dysku.

### Uszkodzony save

Plik, którego loader nie przyjął (za krótki albo zły magic), nie jest
kasowany: `plat_save_write` przed pierwszą podmianą przenosi go do
`Wacki.sav.bad`. Kopia jest zawsze jedna — następny uszkodzony plik ją
zastępuje. Dotyczy to implementacji plikowej (`save_host.c`); karta
pamięci PS2 takiej kopii nie robi.

### PS2: dwie kopie na karcie

Karta pamięci nie ma używalnego rename. Port trzyma więc na niej dwa pliki,
`Wacki.sav` i `Wacki2.sav`, i każdy zapis idzie na **starszy** z nich. Za
obrazem 0x1E0C0 bajtów stoi 16-bajtowy trailer: magic `WSV2`, numer zapisu,
rozmiar i checksum FNV-1a. Zapis jest od razu czytany z powrotem, a przy
starcie wygrywa najnowsza kopia, która jest kompletna
(`src/platform/ps2/save_pair.c`).

## Boot init — `LoadSaveStateOrInitialize`

```mermaid
flowchart TB
    A[start gry] --> B[LoadSaveStateOrInitialize]
    B --> C{Wacki.sav exists?}
    C -- nie --> F[Defaults init]
    C -- tak --> D[fread 0x1E0C0 bytes]
    D --> E{full read AND<br/>magic == 'SAVE'?}
    E -- nie --> F
    E -- tak --> G[Use file content]
    F --> H[memset g_save = 0]
    H --> I[magic = 'SAVE',<br/>settings = defaults]
    I --> J[10x: miniaturka domyślna,<br/>name = 'Pusty']
    J --> K[Done — first launch state]
    G --> K
```

Wszystkie ścieżki kończą się z `g_save` zainicjalizowanym i `magic`
zawsze poprawnym. Defaults (gdy plik nie istnieje albo jest skorumpowany):

```c
g_save.settings = (WackiSettings){
    .video_mode       = 1,
    .fades_on         = 1,
    .all_sound_on     = 1,
    .speakers_swapped = 0,
    .stereo_on        = 1,
    .full_rate_on     = 1,
    .dialogues_on     = 1,
    .format           = WACKI_SETTINGS_FORMAT,
};

for (i = 0; i < 10; ++i) {
    memcpy(slot[i].world_default_snapshot, g_default_world_state, 0x2664);
    memcpy(slot[i].name, "Pusty", sizeof "Pusty");
}
```

Bajty 4..10 mają w oryginale takie same wartości domyślne.

## Slot restore — `LoadSaveSlot`

**Kolejność operacji ma znaczenie:**

```c
if (!KomnataExists(slot.etap_id, slot.stage_indicator))
    return 0;                      // 1. Odmowa zanim cokolwiek się zmieni
LoadStage(slot.etap_id);           // 2. Stage init + load assets (ustawia g_cur_etap)
g_cur_komnata = slot.stage_indicator;  // 3. Set komnata po LoadStage
memcpy(g_script_vars,    slot.script_vars,    ...);  // 4. Restore vars
memcpy(g_entity_state,   slot.entity_state,   ...);
memcpy(g_scene_snapshot, slot.scene_snapshot, ...);
```

Wcześniejsza wersja portu miała `LoadStage` **po** memcpy — `LoadStage`
inicjalizuje stage'owy enter_script który modyfikuje `script_vars` do
defaults, czyli **clobberował** restoreowany state. Quickload (F9) i
menu Load po cichu reset'owały wszystkie progress flags. Naprawione
przez przeniesienie `LoadStage` przed memcpy.

## F5 / F9 — quicksave / quickload

Slot 0 zarezerwowany konwencjonalnie dla F5/F9 cyklu, ale menu Save go nie
blokuje: zapis w pierwszym wierszu i F5 piszą w to samo miejsce.
`QuickSaveToSlot(0)` i `QuickLoadFromSlot(0)`
mappowane do hotkey'ów w `play_loop.c`.

```c
int QuickSaveToSlot(uint16_t idx) {
    if (idx >= WACKI_SAVE_SLOTS) return 0;
    /* Refuse to save when game isn't in-progress — otherwise the slot
     * would be written with stage_indicator=0 and LoadSaveSlot would
     * reject it. */
    if (g_cur_etap == 0 || g_cur_komnata == 0) return 0;

    slot = &g_save.slots[idx];
    slot->stage_indicator = g_cur_komnata;
    slot->etap_id         = g_cur_etap;
    memcpy(slot->script_vars,    g_script_vars,    ...);
    memcpy(slot->entity_state,   g_entity_state,   ...);
    memcpy(slot->scene_snapshot, g_scene_snapshot, ...);
    /* Slot name owned by caller — don't clobber here. */
    return WriteSaveFile();   /* 0 = zapis na dysk się nie udał */
}
```

`QuickSaveToSlot` **nie rusza** `slot.name`, nazwę ustawia caller: menu Save
tę wpisaną przez gracza, a F5 zawsze `"Quick"`.

Quickload to `LoadSaveSlot(idx)` z empty-slot guardem, a po nim
`LoadKomnataScene`. Na padzie quicksave to R1, a quickload L1
(`src/platform/sdl/gamepad_sdl.c`).

## Edge cases

| Sytuacja | Co robi engine |
|---|---|
| `Wacki.sav` brak na dysku | Defaults init, plik powstaje przy pierwszym zapisie gry albo zmianie opcji |
| `Wacki.sav` ma `magic != 'SAVE'` | Treated as corrupted → defaults init, plik trafia do `Wacki.sav.bad` przy pierwszym zapisie |
| `Wacki.sav` jest krótszy niż 0x1E0C0 | Treated as corrupted → defaults init, plik trafia do `Wacki.sav.bad` przy pierwszym zapisie |
| Plik ze starszej wersji portu albo z oryginału (bajt 11 = 0) | Bajty 5, 6, 8 i 9 dostają 1, sloty bez zmian |
| `Wacki.sav.tmp` zostało po crash'u | `WriteSaveFile` overwrite'uje (`fopen(tmp, "wb")` truncuje) |
| `LoadSaveSlot(idx)` na empty slot | Zwraca 0, nie modyfikuje state'u |
| `LoadSaveSlot(idx)` z `idx >= 10` | Zwraca 0 |
| Slot ze stage'em lub komnatą, których gra nie ma | `LoadSaveSlot` zwraca 0, nie modyfikuje state'u, loguje ostrzeżenie |
| `QuickSaveToSlot` przed start'em gry (`cur_etap == 0`) | Zwraca 0, nie zapisuje |
| Disk full / write error | Dowolny krok zapisu zwraca błąd → tmp jest usuwany, oryginał zostaje nietknięty |

## Test coverage

| Plik testowy | Co weryfikuje |
|---|---|
| `tests/test_save.c` | Compile-time invariants — slot size, file size, magic value, field offsets, defaults |
| `tests/test_save_io.c` | Roundtrip — write + load preserves bytes, atomic write (no leaked `.tmp`), full disk keeps the old save, corrupt magic / short file falls back and is kept as `.bad`, exact file size after write, saves of older versions never mute the game |
| `tests/test_options.c` | Przyciski okien SOŁUND i GRAFIKS: każdy zmienia swój bajt, ustawienia wracają po restarcie, bez zmian plik nie powstaje |
| `tests/test_save_slot.c` | `LoadSaveSlot` semantics — copies vars/state/snapshot, set etap/komnata in right order, empty/out-of-range rejection, unknown room refused, quicksave refuses pre-game |
| `tests/test_save_io_extended.c` | Wszystkie 10 slotów niezależnie, settings field-by-field, repeated writes preserve last, entity_state per slot, size stable |
| `tests/test_save_pair.c` | Dwie kopie z PS2 — zapis na zmianę, prąd odcięty po dowolnym bajcie, uszkodzona kopia, pełna albo wymieniona karta |

Test job w CI chodzi na Linuksie, a build joby puszczają `make test` także na
macOS i Windows, więc obie wersje `atomic_replace` są sprawdzane.

## Compatibility z oryginalną binarką

Rozmiar pliku, magic i układ slotów (offsety, liczba zmiennych, inventory,
miniaturka) są takie same jak w `WACKI.EXE` z 1998 r.; sprawdzone w kodzie
oryginału. Samej wymiany plików między portem a oryginałem żaden test nie
pokrywa. Różnice:

- Bajt 11, w oryginale nieużywany, trzyma w porcie wersję ustawień.
- Oryginał pisze plik przy każdym wyjściu z opcji, port tylko po zmianie.
- Pusty slot ma w oryginale obrazek w miejscu miniaturki, a w porcie zera.

## Referencje w kodzie

- **Główna implementacja**: `src/save.c` — `LoadSaveStateOrInitialize`,
  `LoadSaveSlot`, `WriteSaveFile`, `QuickSaveToSlot`, `QuickLoadFromSlot`
- **Opcje**: `src/menu/options.c` — `SolundClick`, `GrafikaClick`,
  `ApplySavedSettings`, `OpenOptionsMenu`
- **Zapis na nośnik**: `include/wacki/platform/storage.h`,
  `src/platform/sdl/save_host.c`, `src/platform/ps2/storage_ps2.c` +
  `save_pair.c`
- **Type definitions**: `include/wacki/types.h` — `WackiSettings`,
  `WackiSlot`, `WackiSaveFile`, magic + size constants
- **F5/F9 wiring**: `src/scene/play_loop.c::handle_quicksave_quickload_requests`
- **Save/Load menu UI**: `src/menu/slot_picker.c` — slot list with names
- **Domyślna miniaturka**: `g_default_world_state` w `src/scene/stage.c`
