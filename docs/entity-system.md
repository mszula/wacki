# Entity system

Każdy obiekt w scenie Wackich — Ebek, Fjej, postacie i rekwizyty,
maski, pola do klikania — to **Entity**. Single, opaque
struct z którego pól prawie wszystko reszta engine'u czyta przez
bezpośredni `EOFF(e, OFFSET, type)`.

## Layout

`Entity` to po prostu blok pamięci ~240 bajtów. Pola są dostępne przez
**byte-offsety**, nie nazwy struktur — żeby zachować dokładnie to co
oryginał ma w swoich `.data` tablicach. Pełna lista offsetów:
`include/entity_offsets.h`.

Najważniejsze pola:

| Offset | Pole | Co trzyma |
|---:|---|---|
| `+0x08` | `flags` (u16) | 0x01 RENDERABLE, 0x04 DOUBLED, 0x10 LIT, 0x20 ONESHOT_BG_PEND, 0x40 FADE_OR_BG, 0x80 HIDDEN, 0x100 ALPHA_PLANE, 0x200 NO_FOOT_BAKE, 0x400 PERSPECTIVE (port nikomu jej nie nadaje), 0x2000 CUT_BY_MASKS, 0x8000 PENDING_FREE |
| `+0x0A` | `drawn_x` | Pozycja gdzie ostatnio narysowany (set przez VM lub render path) |
| `+0x0C` | `drawn_y` | j.w. |
| `+0x0E`/`+0x10` | `width`/`height` | Rozmiar bieżącej klatki |
| `+0x22` | `anchor_x` | Logiczna pozycja entity — co script chce żeby było |
| `+0x24` | `anchor_y` | j.w. |
| `+0x26` | `foot_y` | Głębokość sprite'a, key do Z-sort: dolna krawędź klatki albo wartość ustalona skryptem (flaga 0x200) |
| `+0x28` | `atlas_slot` | Pointer (przez ent_ptr_intern) na AnimAsset |
| `+0x2C` | `bytecode_slot` | Pointer (interned) na bytecode per-entity VM |
| `+0x30` | `frame_idx` | Bieżąca klatka animacji |
| `+0x32` | `pc` | Program counter w u16-stride |
| `+0x3A` | `state_flags` | bit 0 FRAME_READY, bit 1 ANIM_ACTIVE (anchor to stopy), bit 2 WALKER_FRESH |
| `+0x3C` | `delay` | Per-entity VM tick counter |
| `+0x3E` | `delay_reset` | Reset value cyklicznego delay |
| `+0x44`/`+0x48` | walker X/Y | Fixed-point pos (X.16, Y.16) |
| `+0x4C`/`+0x50` | krok walkera | Krok na oś (16.16), walker stops gdy oba zerują |
| `+0x54`/`+0x56` | cel walkera | Target X/Y w pikselach |
| `+0x58` | `scale_pct` | Perspective scaling (0 = no scale, 100 = original) |

Maski i payloady kliknięć używają tego samego bloku inaczej:

| Offset | Maska (kind=3 w update table) | Payload kliknięcia (kind=4) |
|---:|---|---|
| `+0x08` | 2 | 1 = sprite, 2 = maska |
| `+0x0A` | X | owner (slot): sprite albo maska |
| `+0x0C` | Y | dalszy ciąg slotu |
| `+0x0E` | szerokość | tabela verbów (slot), tylko dla sprite'a |
| `+0x10` | wysokość | dalszy ciąg slotu |
| `+0x12` | głębokość | verb_id |
| `+0x14` | 0x8000 = włączona, 0x10 = klika zawsze, reszta = kształt (1 = 8bpp, 2 = 1bpp, 4 = cały prostokąt) | — |
| `+0x16` | piksele kształtu (slot) | — |

`include/entity_offsets.h` definiuje `EOFF(e, off, type)` makro do
typesafe-ish access oraz `ENT_OFF_*` symbole dla każdego znanego offsetu.

## Kategorie (`kind`)

Skrypty rozróżniają obiekty przez `kind` w **update table** (niżej).
Struktura Entity ma też własne pole `kind` za `+0xE0`, ale to wewnętrzna
sprawa portu i nie ma związku z tymi numerami.

| `kind` | Co to jest | Kto tworzy | Render? | Click? |
|---:|---|---|:---:|:---:|
| 1 | Wczytany asset (`AnimAsset`, nie Entity) | op 0x2D, 0x2C | nie | nie |
| 2 | Sprite, w tym Ebek i Fjej (id 1 i 2) | op 0x30, `SpawnActorEntity` | tak | przez payload |
| 3 | Maska, jedna na klatkę assetu | op 0x2E, 0x2F | nie, zasłania sprite'y | przez payload |
| 4 | Click payload sprite'a albo maski | razem z kind 2 i 3 | nie | tak |

Kliknięcie trafia więc zawsze w payload, a ten wskazuje swojego `ownera`.
`FindEntityByVerbId(verb)` idzie po click list i zwraca ownera payloadu,
ale tylko wtedy, gdy to payload sprite'a; dla maski daje NULL.

## Update table

Oddzielnie od list renderera/clicków, engine trzyma **update table**
indeksowaną przez `(kind, id)` — `RegisterEntityForUpdate(e, k, id)`.
Dzięki niej skrypt mówi "asset 5" albo "sprite 12", a nie zna
wskaźników. Tabela mieści 500 wpisów. Lookup
`FindUpdateRegistration(kind, id)` to LIFO, więc późniejsze rejestracje
"shadow'ują" wcześniejsze pod tym samym (k, id).

Usuwanie assetu działa odwrotnie: op 0x31 wyrejestrowuje **najstarszy**
asset o danym id. Skrypty na tym polegają, gdy podmieniają obiekt:
```scr
load asset A as id=N
load asset B as id=N  # shadow A
destroy id=N          # znika A i wszystkie sprite'y N
spawn id=N            # bierze B
```

## Lifecycle

```mermaid
stateDiagram-v2
    [*] --> Allocated: AllocEntity()
    Allocated --> Registered: RegisterEntityForUpdate()
    Registered --> Linked: LinkEntityToList()
    Linked --> Ticking: per-frame
    Ticking --> Ticking: entity VM advances frame
    Ticking --> Hidden: flags |= EFLAG_HIDDEN
    Hidden --> Ticking: ScriptCallShowEnt
    Ticking --> Unregistered: UnregisterEntityByPtr()
    Unregistered --> Unlinked: UnlinkEntity()
    Unlinked --> Freed: FreeEntity()
    Freed --> [*]
```

Komnata enter:
1. `ReleaseRoom` (`src/actor/release.c`) — zdejmuje wszystko z obu list
   i z update table, zwalnia encje i assety poprzedniej komnaty. Zostają
   Ebek, Fjej i ich payloady, z powrotem na własnych arkuszach chodzenia;
   tablica slotów `ent_ptr_intern` jest zakładana od nowa, a tablica
   zapamiętanych stanów (op 0x35-0x3A) pusta
2. `RunScriptInterpreter(enter_script)` — script spawnuje propy + scenery
3. Per-spawn: `AllocEntity` → set fields → `RegisterEntityForUpdate` →
   `LinkEntityToList`, a jeśli skrypt podał verby, to jeszcze payload
   kliknięcia

`destroy id=N` (op 0x31, 0x32):
1. `ScriptCallDestroyEnt(id, also_unreg_asset)`; op 0x31 wyrejestrowuje
   przy tym najstarszy asset N i zatrzymuje jego dźwięki. Pamięć assetu
   idzie do zwolnienia, gdy nic go już nie pokazuje (`RetireAsset`,
   `SweepRetiredAssets`), najpóźniej przy zmianie komnaty
2. Dla kind 2, 3 i 4, dopóki jest wpis (k, id):
   - bohaterowie i ich payloady są pomijani
     (`is_protected_actor_entry`), bo maski też miewają id 1 i 2
   - **`StopAllSfxForAsset(atlas->name)`** — żeby pętle SFX nie żyły dalej
   - `UnregisterEntityByPtr` → `UnlinkEntity` → `FreeEntity`

**Wskaźnik na encję albo asset trzymany przez klatkę musi być `WeakRef`.**
Klatka (`ProcessGameFrameTick`) może uruchomić skrypt z kolejki, a ten
zniszczyć encję albo wczytać inną komnatę. `WeakRef.target` robi się wtedy
NULL. Tak trzymają je dialogi i opcode'y czekające na encję.

## Render list

Z-sorted blit, raz na klatkę gry, na shadow buffer (8-bpp paletted):

```mermaid
flowchart LR
    A[Render list<br/>256 entries cap] --> M[Maski na bok]
    M --> B[qsort by foot_y]
    B --> C[For each entity]
    C --> D{HIDDEN<br/>or PENDING_FREE?}
    D -- tak --> SKIP[skip]
    D -- nie --> E{FADE_OR_BG?}
    E -- tak --> F{ONESHOT_BG_PEND?}
    F -- tak --> G[paint_oneshot_bg<br/>once → BG]
    F -- nie --> SKIP
    E -- nie --> H[Resolve atlas + frame]
    H --> I{Off-screen?}
    I -- tak --> SKIP
    I -- nie --> L[LIT i jest źródło światła?<br/>przebarw klatkę]
    L --> J[Blit do shadow<br/>w skali, 2x albo 1:1]
    J --> K[CUT_BY_MASKS?<br/>przywróć tło pod maskami]
```

Sortowanie po `foot_y` (`+0x26`) — niższe Y idą pierwsze (rysowane
najpierw, są **z tyłu**). Wyższe Y są bliżej kamery → na wierzchu.

### Maski

Maska to kawałek scenerii namalowany w tle, który stoi bliżej niż część
postaci. Nie jest rysowana ani sortowana. Sprite z flagą CUT_BY_MASKS
traci piksele leżące pod włączoną maską o głębokości (`+0x12`) większej
niż jego `foot_y`, więc widać tam to, co narysowano wcześniej. Oryginał
wycinał te piksele z bitmapy sprite'a; port rysuje cały sprite, a potem
przywraca zapamiętane tło. Flagę mają Ebek i Fjej oraz sprite'y, którym
nada ją skrypt w op 0x30. Maski włącza, wyłącza i przesuwa w głąb skrypt
(op 0x50, 0x51).

### Światło

Op 0x41 stawia w komnacie źródła światła. Sprite z flagą LIT (bohaterowie
zawsze) jest wtedy przebarwiany kolorem policzonym w punkcie, w którym
stoi: na anchorze, a bez niego na środku dolnej krawędzi. Dotyczy to
klatek RLE i sprite'ów z flagą ALPHA_PLANE. Opcja "Grafika" to wyłącza,
a w komnacie bez źródeł światła port rysuje kolory bez zmian.

## One-shot BG paint

Entity z `EFLAG_FADE_OR_BG | EFLAG_ONESHOT_BG_PEND` (flags bits 0x40 + 0x20)
maluje swoją klatkę **raz na BG**, potem ma czyszczony bit ONESHOT_BG_PEND.
Namalowana klatka trafia też do trwałej warstwy (`SaveSceneBgAtlas`),
którą engine co klatkę nakłada na świeżo odrysowany `.pic`, więc zostaje
na ekranie także po usunięciu entity. Use case: elementy tła, które
zmieniają się rzadko (np. drzwi śluzy, czytnik kart). Każda zmiana klatki
ustawia PEND ponownie przez per-entity VM, render path wywołuje
`paint_oneshot_bg`, BG się aktualizuje, PEND clears.

Historyczny gotcha: oryginalny port wywoływał `FlushFrameToPrimary()`
**w środku** loop'a renderera w `paint_oneshot_bg`. To prezentowało
half-rendered frame'a (bez actorów, bo oni są sortowani PO BG-paint
entities). Aktorzy migali. Naprawione w `2469a66` przez usunięcie
inner flush'a — outer flush w `paint_frame` końcuje wszystko atomowo.

## Click hit-test

```mermaid
flowchart TB
    A[Punkt x, y] --> B[Następny payload<br/>z click list]
    B --> C{Payload sprite'a<br/>czy maski?}
    C -- sprite --> D{Widoczny piksel klatki<br/>pod kursorem?}
    D -- nie --> B
    D -- tak --> E{Zasłonięty<br/>bliższą maską?}
    E -- tak --> B
    E -- nie --> F[Zapamiętaj, jeśli głębszy<br/>od dotychczasowego trafienia]
    F --> B
    C -- maska --> G{Włączona i trafiona<br/>w kształt?}
    G -- nie --> B
    G -- tak --> H{Bliżej niż dotychczasowe<br/>trafienie albo pierwsza?}
    H -- nie --> B
    H -- tak --> I[Koniec: verb maski]
    B -- koniec listy --> J[Verb najbliższego sprite'a<br/>albo 0x26]
```

`ClickHitTest` (`src/scene/hit_test.c`) sprawdza ten sam obraz, który
widzi gracz: pozycję, skalę, podwojenie i odbicie liczy tak jak renderer,
a klatki RLE rozpakowuje. Wystarczy prostokąt zamiast piksela, gdy sprite
ma flagę 0x1000, ale żaden skrypt gry jej nie ustawia. Verb sprite'a
zależy od bieżącej klatki (tabela verbów), verb maski jest stały.

Maski z op 0x2F działają tylko jako pola do klikania: nie trafiają na
render list, więc nic nie zasłaniają.

## Walker — fixed-point line stepping

Walker state w polach `+0x44`-`+0x56` (`ENT_OFF_WALKER_*`):
- `+0x44`, `+0x48` (int32) — pozycja X i Y (16.16)
- `+0x46`, `+0x4A` (int16, wysokie połówki tych samych pól) — piksele
- `+0x4C`, `+0x50` (int32) — krok na oś (16.16)
- `+0x54`, `+0x56` (int16) — cel

Każdy krok w opcode'ach `WALK_TO_X/XY` sprawdza oś: jeśli wysoka połówka
jest równa celowi, krok tej osi jest zerowany, inaczej dodaje się go do
pozycji. Walking kończy się gdy oba kroki są 0.

Aliasing-safe: kompilator może spróbować zreordować
dodanie kroku (int32) z następującym odczytem wysokiej połówki
(int16). Bez `-fno-strict-aliasing` walker przeszacowuje target
o 1px per tick i nigdy nie zatrzymuje (T-bug naprawiony w
`actor/vm.c` z explicit local-variable copy każdej iteracji).
Makefile cementuje to dodatkowo flagą.

## Per-click waypoint Dijkstra

`BindActorWalker(actor_idx, click_x, click_y)` to entry point dla
ruchu pinged przez click:

Jeśli skrypt trzyma bohatera (bity 0x8000 albo 0x4000 w `var[1]` /
`var[2]`, opis w [script-vm.md](script-vm.md)), nic się nie dzieje.
W przeciwnym razie:

1. **Phase 1**: jeśli klik na non-walkable, cofaj się po linii w stronę
   postaci do pierwszego walkable pixela
2. **Phase 2**: spróbuj prostej linii do target'u
3. **Phase 3**: jeśli linia przerwana → Dijkstra na waypoint graph
   (`ActorWaypoints` per actor) — najkrótsza ścieżka przez bandy
   perspektywy → bind walker do pierwszego hop'a, reszta queue'd
4. Gdy ścieżki nie ma, postać idzie po linii tak daleko, jak się da

`PerActorWaypointAdvanceTick` woływany co klatkę — gdy walker drains,
advance do kolejnego waypoint'a; ostatni leg → `BindActorWalker`
do celu z Phase 1. Dopóki skrypt trzyma bohatera, trasa czeka. Op 0x0E
i 0x33 ją kasują (`DropActorWalkPath`).

## Referencje w kodzie

- **Allocator + lists**: `src/actor/alloc.c`, `src/actor/list.c`
- **Update table**: `src/actor/registration.c`
- **Slot interning**: `src/actor/intern.c` (`ent_ptr_intern`, `ent_ptr_resolve`)
- **Per-entity VM**: `src/actor/vm.c` ([per-entity-vm.md](per-entity-vm.md))
- **Walker + Dijkstra**: `src/actor/walker.c`
- **Renderer, maski, światło**: `src/actor/render.c`
- **Rejestracja masek**: `src/scene/mask_list.c`
- **Hit-test**: `src/scene/hit_test.c`
- **Offsets**: `include/entity_offsets.h`
- **Tests**:
  - `tests/test_entity_layout.c` — compile-time invariants
  - `tests/test_ent_ptr_intern.c` — interning
  - `tests/test_update_registration.c` — LIFO + EXCEPT semantics
  - `tests/test_click_hit_test.c`, `test_click_queue.c`
  - `tests/test_per_entity_vm*.c` — VM
  - `tests/test_walker.c`, `test_actor_walk.c` — fixed-point math, marsz i skala
  - `tests/test_walkbehind_masks.c`, `test_sprite_light.c` — maski i światło
