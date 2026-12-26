# Per-entity VM (`src/actor/vm.c`)

Każdy animowany NPC, prop czy `obiekt z atlasu` w Wackiim ma własny
mikro-program bytecode'u — ticka go ten VM raz na klatkę gry. Druga
i mniejsza maszyna obok głównego `RunScriptInterpreter`, opisanego
w [script-vm.md](script-vm.md).

Główny VM steruje **scenariuszem** (skrypty wejścia, reakcje na
kliknięcia, dialogi). Per-entity VM steruje **animacją + ruchem** każdego
sprite'a na ekranie.

## Format bytecode'u

Podobny jak w głównym VM: `[op:u8][len:u8]`, a po nich operandy uint16
LE. Różnica jest w `len`: tu liczy **uint16**, nie dwordy, więc
instrukcja ma `len*2` bajtów. Operandy w tabeli niżej zaczynają się
pod bajtem `+2`, a adresy (`ptr`) leżą jako dword pod `+4`.

Bytecode wskazuje pole `+0x2C` (`bytecode_slot`) struktury Entity, a PC
trzyma pole `+0x32`. Każdy entity ma własny PC i własny delay counter
(`+0x3C`/`+0x3E`).

## Pętla wykonania

```mermaid
flowchart TD
    A[EntityWalkerTick] --> B{delay -= g_frame_delta_ticks<br/>delay > 0?}
    B -- tak --> P[post_exec:<br/>anchor → pozycja rysowania,<br/>rozmiar klatki, głębokość]
    B -- nie --> C[delay += delay_reset]
    C --> D[Read op = bytecode at PC]
    D --> E[Dispatch op]
    E --> F{keep_running?}
    F -- tak --> G[PC = next_pc]
    G --> D
    F -- nie --> P
    P --> H[EntityRenderAll]
```

Kluczowe pola Entity:

| Offset | Pole | Co trzyma |
|---|---|---|
| `+0x0A`/`+0x0C` | `drawn_x`/`drawn_y` | Lewy górny róg klatki na ekranie, liczony w post_exec |
| `+0x22`/`+0x24` | `anchor_x`/`anchor_y` | Punkt zaczepienia, na nim pracują skrypty |
| `+0x26` | `foot_y` | Głębokość do sortowania: dolna krawędź klatki, chyba że skrypt ustalił ją sam (op 0x24) |
| `+0x2C` | `bytecode_slot` | Wskaźnik (przez `ent_ptr_intern`) na bytecode |
| `+0x30` | `frame_idx` | Bieżąca klatka animacji do narysowania |
| `+0x32` | `pc` | Program counter, w **u16-indeksach** (nie bajtach) |
| `+0x34`/`+0x36`/`+0x38` | `loop_a`/`loop_b`/`loop_c` | Liczniki op 0x0C-0x0E |
| `+0x3A` | `state_flags` | Bit 0 `FRAME_READY`, bit 1 `ANIM_ACTIVE`, bit 2 `WALKER_FRESH` |
| `+0x3C` | `delay` | Tick-counter — gdy >0, opcode loop pomija |
| `+0x3E` | `delay_reset` | Reset value, dla cyklicznych delay'ów |
| `+0x40`/`+0x42` | `loop_d`/`loop_e` | Pozycja w tabelach drgań (op 0x03/0x04) |
| `+0x44`/`+0x48` | `walker_x`/`walker_y` | Pozycja marszu w 16.16 |
| `+0x4C`/`+0x50` | `walker_dx_rem`/`walker_dy_rem` | Krok na oś w 16.16; zero na obu = marsz skończony |
| `+0x54`/`+0x56` | `walker_tgt_x`/`walker_tgt_y` | Cel marszu |

Pełna lista offsetów: `include/entity_offsets.h`.

## Tabela opcode'ów (37 total)

| Op | Mnemonic | Operandy | Działanie |
|---:|---|---|---|
| 0x00 | `SET_ANCHOR_XY` | `x, y` | Anchor pos := (x, y) |
| 0x01 | `SET_ANCHOR_X` | `x` | Anchor X := x |
| 0x02 | `SET_ANCHOR_Y` | `y` | Anchor Y := y |
| 0x03 | `X_OSCILLATE` | `ptr` | Drganie w osi X według tabeli `{liczba, przesunięcia…}` z danych WACKI.EXE, jedna pozycja na wykonanie |
| 0x04 | `Y_OSCILLATE` | `ptr` | To samo w osi Y |
| 0x05 | `SET_POS_FROM_FRAME` | — | Anchor := hot-spot bieżącej klatki (`off_drawX`, `off_drawY`) |
| 0x06 | `SET_FRAME` | `f` | `frame_idx := f`, najwyżej ostatnia klatka |
| 0x07 | `IF_FRAME` | `f` | `FRAME_READY` := (`frame_idx == f`); skok robi dopiero 0x19 / 0x1A |
| 0x08 | `FRAME_RANGE_CHECK` | `f, lo, hi` | Klatka spoza `[lo, hi]` → `frame_idx := f` |
| 0x09 | `SET_DELAY` | `n` | `delay := n; delay_reset := n` — cykliczny |
| 0x0A | `LABEL` | `id` | Marker dla skoków (no-op runtime) |
| 0x0B | `CLEAR_LOOP_CTRS` | — | Zeruje 3 liczniki loop'ów (+0x34/0x36/0x38) |
| 0x0C | `LOOP_A` | `n, label` | `++cnt_a`; jeśli `cnt_a < n`, skok do label, inaczej `cnt_a := 0`. Ujemny label = pierwszy w skrypcie |
| 0x0D | `LOOP_B` | `n, label` | Jak `LOOP_A` ale cnt_b |
| 0x0E | `LOOP_C` | `n, label` | Jak `LOOP_A` ale cnt_c |
| 0x0F | `SET_RAND_FRAME` | `mod` | `frame_idx := WackiRand(mod)` |
| 0x10 | `SET_DELAY_PAUSE` | `n` | `delay := n` + yield tę klatkę |
| 0x11 | `SET_RAND_DELAY` | `mod` | `delay := WackiRand(mod)` + yield |
| 0x12 | `ADVANCE_FRAME` | `arg` | `frame_idx += arg`; wrap zależny od bitu 0x80 |
| 0x13 | `WAIT_FRAME_LABEL` | `label` | Bezwarunkowy skok do label (nazwa historyczna) |
| 0x14 | `RAND_GATE` | `label` | Skok do label w połowie przypadków |
| 0x15 | `WALK_TO_X` | `x, y, step` | `step` kroków marszu do (x, y) |
| 0x16 | `WALK_TO_XY` | `x, step` | To samo do (x, bieżący Y). Nazwy 0x15 i 0x16 są w kodzie zamienione |
| 0x17 | `ADD_X` | `dx` | Anchor X += dx |
| 0x18 | `ADD_Y` | `dy` | Anchor Y += dy |
| 0x19 | `JUMP_IF_BIT0` | `label` | Skok do label, jeśli `FRAME_READY` |
| 0x1A | `JUMP_IF_NOT_BIT0` | `label` | Skok do label, jeśli nie `FRAME_READY` |
| 0x1B | `SET_FLAG_2` | — | Ustawia `ANIM_ACTIVE`: anchor to stopy, klatka jest rysowana względem niego |
| 0x1C | `CLEAR_FLAG_2` | — | Zdejmuje `ANIM_ACTIVE`: anchor to lewy górny róg |
| 0x1D | `STOP_TICK` | — | Kończy tick, następny zacznie od kolejnej instrukcji |
| 0x1E | `SUBSCRIPT_CALL` | `ptr` | Wymień bytecode_slot, PC := 0, wyzeruj marsz i liczniki. Nie ma powrotu |
| 0x1F | `STOP_RESET` | — | Stop + PC := 0 (restart w następnym ticku) |
| 0x20 | `STOP_KEEP_PC` | — | Stop, PC zostaje na tej instrukcji |
| 0x21 | `END` | — | Jak `STOP_RESET`; na nim kończy się też szukanie labela |
| 0x22 | `ENQUEUE_CLICK` | `obj, verb` | Push (obj, verb) na deferred click queue |
| 0x23 | `SWAP_ATLAS` | `id` | Zmień atlas na `(kind=1, id)` z update table, wyzeruj marsz i liczniki |
| 0x24 | `SET_FADE` | `y` | `foot_y := y` na stałe (flaga 0x0200 wyłącza przeliczanie głębokości). Z fade nie ma to nic wspólnego |

## Charakterystyka

### Pacing przez `g_frame_delta_ticks`

VM **nie ticka opcode'ów** każdą klatkę — używa delay counter'a w
10-ms ticks (jednostka `g_frame_delta_ticks`). Na każdej klatce
delay maleje o liczbę ticków od poprzedniej klatki. Kiedy osiągnie
`≤ 0`, dostaje z powrotem `delay_reset` (reszta poniżej zera przechodzi
dalej, a gdy `delay_reset` = 0, delay też jest zerem), po czym opcode
loop działa aż do opcode'u, który kończy tick: `STOP_TICK`,
`STOP_RESET`, `STOP_KEEP_PC`, `END`, `SET_DELAY_PAUSE` albo
`SET_RAND_DELAY`.

Efekt: skrypt może powiedzieć "co 5 ticków = co 50 ms wykonaj
animation step" i tempo animacji nie zależy wprost od FPS.

### Walker fixed-point

`WALK_TO_X/XY` używa 16.16 fixed-point. Pierwsze wykonanie liczy krok
na oś (`walker_dx_rem`/`walker_dy_rem`) i zapisuje cel, każde następne
dodaje ten krok `step` razy do walker X (`+0x44`) i Y (`+0x48`).
Wysokie 16 bitów obu pól (`+0x46`, `+0x4A`), czytane jako int16, to
pozycja w pikselach i trafia do anchora. Oś, która doszła do celu, ma
krok wyzerowany; dwa zera znaczą koniec marszu, dlatego "czy postać
idzie" sprawdza się na `+0x4C`/`+0x50`, a nie na bytecodzie.
Animacja chodu (lewa/prawa/góra/dół) wybierana zewnętrznie przez
`walk_direction_for(dx, dy)` w `src/actor/walker.c`.

### Wrapping `ADVANCE_FRAME`

```c
case PVM_ADVANCE_FRAME: {
    EOFF(e, STATE_FLAGS) |= FRAME_READY;
    frame_idx += arg;
    if (arg < 0x80) {
        // looping: wrap do 0 gdy >= frame_count
        if (frame_idx >= atlas->frame_count) frame_idx = 0, FRAME_READY = 0;
    } else {
        // one-shot: clamp do ostatniej klatki
        if (frame_idx >= atlas->frame_count) frame_idx = atlas->frame_count - 1, FRAME_READY = 0;
    }
}
```

Bit `0x80` w argumencie wybiera "loop vs clamp". Po przejściu za
ostatnią klatkę `FRAME_READY` gaśnie, więc `JUMP_IF_NOT_BIT0` może
wykryć koniec animacji. Trick z bitowym
flagowaniem w argumentcie pochodzi z oryginału.

### `SUBSCRIPT_CALL` mutuje bytecode pointer

```c
case PVM_SUBSCRIPT_CALL: {
    const void *new_bc = xlat_binary_ptr(addr);   // dword pod +4
    if (!new_bc) { keep_running = 0; next_pc = pc; break; }
    reset_entity_walker_state(e);
    EOFF(e, BYTECODE_SLOT, uint32_t) = ent_ptr_intern(new_bc);
    next_pc = 0;
    break;
}
```

Skrypt może podmienić własny bytecode w locie. Stąd loop
`ExecEntityScript` re-reads `bytecode` z pola Entity **na każdej iteracji** — caching
go na początku funkcji prowadziłby do wykonywania starego skryptu
po `SUBSCRIPT_CALL`.

### Pacing tickiem zewnętrznym

Per-entity VM nie ma swojego `SDL_Delay`. To główna pętla woła
`EnginePaceFrame(33)` raz na klatkę gry (`src/scene/play_loop.c`,
opisane w [architecture.md § 3](architecture.md#3-per-frame-tick-w-trakcie-gry)).
W tej samej klatce tick dostają raz **wszystkie** entity z render list,
które mają atlas, w kolejności `EntityWalkerTick` →
`PerActorWaypointAdvanceTick` → `UpdateActorMovement` →
`FlushQueuedClicks` → render.

## Stop opcodes — różnice w semantyce

| Opcode | Co robi z `keep_running` | Co robi z PC | Typowy use case |
|---|---|---|---|
| `STOP_TICK` (0x1D) | = 0 (stop) | następna instrukcja | Oddaj tick, kontynuuj w następnym |
| `STOP_RESET` (0x1F) | = 0 | := 0 | Loop animation — restart w każdym ticku |
| `STOP_KEEP_PC` (0x20) | = 0 | := pc (stay) | Czekaj zewnętrznego eventu (click, signal) |
| `END` (0x21) | = 0 | := 0 | Alias dla `STOP_RESET` w "końcowych" miejscach |

`STOP_KEEP_PC` jest kluczowy dla skryptów typu "stoję czekając aż
ktoś kliknie/event się wydarzy" — PC zostaje na `STOP_KEEP_PC`,
opcode loop nie ruszy się dopóki coś z zewnątrz nie zmieni stanu.

## Referencje w kodzie

- **Dispatcher**: `src/actor/vm.c::ExecEntityScript`
- **Per-tick caller**: `src/actor/vm.c::EntityWalkerTick`
- **Entity offsets**: `include/entity_offsets.h`
- **Test coverage**: `tests/test_per_entity_vm.c`, `tests/test_per_entity_vm_real.c`
