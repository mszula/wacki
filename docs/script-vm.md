# Main script VM — full opcode table

Dispatcher: `RunScriptInterpreter` w `src/vm/main.c`. Każda instrukcja
to `[op:u8][len:u8][a0:u16]`, a po niej `len-1` dwordów operandów
(little-endian). `len` liczy dwordy razem z nagłówkiem, więc instrukcja
ma `len*4` bajtów. Opcode większy niż 0x57 albo `len` większy niż 32
kończy skrypt.

Zmienne globalne:
- `g_script_vars[0x200]` — tablica uint32; do zapisu gry idzie pierwsze
  0x129 pozycji
- `g_return_reg` (= młodsze 16 bitów `g_script_vars[4]`) — wynik
  zapytań (RAND, HAS_ITEM, GET_CUR_ROOM itd.); skrypt czyta go zwykłym
  IF-em na `var[4]`

Symbole używane w tabeli:
* **var[i]** — `g_script_vars[i]`
* **reg** — `g_return_reg`
* **a0,a1,a2** — uint16 operandy pod bajtami `+2,+4,+6`; dalsze słowa są
  podpisane przesunięciem (`+8`, `+10`, `+12`)
* **imm32, ptr** — dword pod bajtem `+4`, chyba że podano inaczej; `ptr`
  to adres w danych WACKI.EXE
* **this** — pierwszy argument RunScriptInterpreter
* **that** — drugi argument. Skrypt z tabeli czasowników dostaje
  (this = obiekt, that = czasownik), skrypt z tabeli obiektów odwrotnie
* **entity[id]** — obiekt, którego payload kliknięcia daje w bieżącej
  klatce verb `id` (`FindEntityByVerbId`); **sprite[id]** — obiekt
  zarejestrowany pod `(kind=2, id)`

Operand `a0` równy 0x28 znaczy "this", a 0x27 "that". Wyjątkiem są
opcode'y, które biorą `a0` dosłownie, bo to nie jest id obiektu:
0x10-0x12, 0x14, 0x17, 0x18, 0x20, 0x2A, 0x40, 0x45, 0x46, 0x48, oraz
0x2D-0x32, gdzie `a0` jest id assetu i 0x27/0x28 to zwykłe numery.

Status legenda:
- ✅ — port 1:1 z oryginałem
- 🟡 — port partial / observable różnica vs oryginał, opisana niżej
- ❌ — opcode dispatched ale efekt jest no-op'em
- ▫ — strukturalny marker bez własnej semantyki (consumed by other op's scan)

| Op   | Mnem              | Operands         | Effect                                                                 | Port |
|------|-------------------|------------------|------------------------------------------------------------------------|------|
| 0x00 | IF_THIS           | a0:id            | body runs if `a0` resolves to `this`, else skip to ELSE / ENDIF        | ✅   |
| 0x01 | IF_NE             | a0:i, imm32      | body runs if `var[i] != imm`                                           | ✅   |
| 0x02 | IF_GT             | "                | body runs if `var[i] > imm` (signed)                                   | ✅   |
| 0x03 | IF_LT             | "                | body runs if `var[i] < imm` (signed)                                   | ✅   |
| 0x04 | IF_EQ             | "                | body runs if `var[i] == imm`                                           | ✅   |
| 0x05 | IF_ALL_BITS       | "                | body runs if `(var[i] & imm) == imm`                                   | ✅   |
| 0x06 | ENDIF             | —                | close conditional                                                      | ▫    |
| 0x07 | ELSE              | —                | reached after a taken branch: skip to ENDIF                            | ✅   |
| 0x09 | SHOW_TEXT         | a0:speaker, ptr:text | speech balloon, lines split on "\|"; waits for its timer or a click | ✅   |
| 0x0A | VAR_OR            | a0:i, imm32      | `var[i] \|= imm`                                                       | ✅   |
| 0x0B | FIX_DEPTH         | a0:id, a1:y      | `sprite[a0]` keeps `a1` as its sort depth, whatever its position       | ✅   |
| 0x0C | VAR_ANDNOT        | a0:i, imm32      | `var[i] &= ~imm`                                                       | ✅   |
| 0x0D | VAR_SET           | a0:i, imm32      | `var[i] = imm`                                                         | ✅   |
| 0x0E | SET_SCRIPT        | a0:id, ptr:script | give `entity[a0]` a new per-entity script, from frame 0; drops the rest of a hero's walk | 🟡 |
| 0x0F | SET_SPRITE_SCRIPT | a0:id, ptr:script | same for `sprite[a0]`                                                 | ✅   |
| 0x10 | WALK_EBEK         | a0:x, a1:y       | walk Ebek there and wait; clicks are ignored                           | 🟡   |
| 0x11 | WALK_FJEJ         | "                | same for Fjej                                                          | 🟡   |
| 0x12 | WALK_BOTH         | a0:x, a1:y, a2:mode | walk both; see "Chodzenie i kliknięcia" below                       | 🟡   |
| 0x13 | WAIT_FRAME        | —                | one ProcessGameFrameTick()                                             | ✅   |
| 0x14 | WAIT              | a0:n             | wait `n` ticks of 10 ms (100 = 1 s)                                    | ✅   |
| 0x15 | WAIT_ENT_IDLE     | a0:id            | tick until `entity[a0]` has no step left to walk                       | 🟡   |
| 0x16 | LABEL             | a0:n             | target of 0x17 / 0x18                                                  | ▫    |
| 0x17 | GOTO              | a0:label         | jump to that LABEL in the current block                                | ✅   |
| 0x18 | LOOP              | a0:limit, a1:label | count a pass; while below `limit` → GOTO label, then reset the count | 🟡   |
| 0x19 | QUEUE_TALK        | a0:speaker, ptr:script, ptr@+8:script | for 0x09: script of the speaker while the balloon is up, and the one after it (max 6 speakers) | ✅ |
| 0x1A | INV_ADD           | a0:item          | put an item into the inventory and show the page it landed on          | ✅   |
| 0x1B | INV_REMOVE        | a0:item          | take an item out of the inventory                                      | ✅   |
| 0x1C | INV_NEXT_PAGE     | —                | next inventory page                                                    | ✅   |
| 0x1D | INV_PREV_PAGE     | —                | previous inventory page                                                | ✅   |
| 0x1F | DROP_ENT          | a0:id            | stop the script of `entity[a0]` and park it off screen (x = 1000)      | ✅   |
| 0x20 | GO_ROOM           | a0:room          | change the room; 0x26 = reload the current one                         | ✅   |
| 0x21 | IS_ITEM           | —                | `reg = this` is an item id (0x29..0xB6) `? 2 : 1`                      | 🟡   |
| 0x22 | GET_THAT          | —                | `reg = that`                                                           | ✅   |
| 0x23 | HAS_ITEM          | a0:item          | `reg = 1` if the item is in the inventory, else 0                      | ✅   |
| 0x24 | TAILCALL          | ptr:script       | jump into another script, no return                                    | ✅   |
| 0x25 | CALL_SUB          | ptr:script       | call another script, return on its 0x55 / 0x56 (depth 10)              | ✅   |
| 0x26 | WAIT_ANIM_FRAME   | a0:id, a1:frame  | tick until `entity[a0]` shows frame `a1`                               | 🟡   |
| 0x27 | PATCH_WALK_TARGET | ptr:script, +8:x, +10:y | write (x,y) into the first per-entity op 0x15 of that script    | ✅   |
| 0x28 | SET_ENT_POS       | a0:id, a1:x, a2:y | teleport `entity[a0]`                                                 | ✅   |
| 0x29 | GET_CUR_ROOM      | —                | `reg = g_cur_komnata`                                                  | ✅   |
| 0x2A | RAND              | a0:n             | `reg = WackiRand(n)`                                                   | ✅   |
| 0x2B | HOLD_ITEM         | a0:item          | `g_held_item = a0` for an item id, or 0x26 = empty hand                | 🟡   |
| 0x2C | LOAD_WALK_AREA    | ptr:file         | load the room's `.fld` as `(kind=1, id=0)`, rebuild the walk graph     | 🟡   |
| 0x2D | LOAD_ASSET        | a0:id, ptr:file  | load an animation or a mask under `(kind=1, a0)`; shows nothing        | ✅   |
| 0x2E | SPAWN_MASKS       | a0:id, ptr:verbs | one walk-behind mask per frame of asset `a0`, clickable if `verbs` is given | ✅ |
| 0x2F | SPAWN_HOTSPOTS    | "                | same frames as click areas only, they hide nothing                     | ✅   |
| 0x30 | SPAWN_ENTITY      | a0:id, ptr:verbs, ptr@+8:script, +12:flags | sprite showing asset `a0`                    | ✅   |
| 0x31 | DESTROY_ALL       | a0:id            | remove the sprites, masks and click areas of `a0`, its asset and sounds | ✅  |
| 0x32 | DESTROY_ENTS      | a0:id            | same, but the asset stays loaded                                       | ✅   |
| 0x33 | RESET_ACTORS      | —                | both heroes → idle script; the rest of a walk is dropped               | ✅   |
| 0x34 | GET_ACTOR_ID      | —                | `reg = g_active_actor + 1`                                             | ✅   |
| 0x35 | SAVE_POS          | a0:id            | remember the position of `entity[a0]` (20-slot table)                  | ✅   |
| 0x37 | SAVE_LOOK         | a0:id            | remember its atlas                                                     | ✅   |
| 0x38 | RESTORE_POS       | a0:id, a1:from   | give `entity[a0]` the position remembered for `a1`                     | ✅   |
| 0x3A | RESTORE_LOOK      | a0:id            | give back the remembered atlas, reset the animation                    | ✅   |
| 0x3B | SET_ATLAS         | a0:id, a1:asset  | show asset `a1` on `entity[a0]`, reset the animation                   | ✅   |
| 0x3C | SWAP_ATLAS        | "                | same, with only a partial reset of the animation                       | ✅   |
| 0x3D | WAIT_SPRITE_FRAME | a0:id, a1:frame  | like 0x26 for `sprite[a0]`                                             | 🟡   |
| 0x3E | HIDE              | a0:id            | set entity flags1 bit 0x80                                             | 🟡   |
| 0x3F | SHOW              | a0:id            | clear entity flags1 bit 0x80                                           | ✅   |
| 0x40 | SET_PERSPECTIVE   | a0:base, a1:mul, a2:div | hero scale in % = `base - (400 - y) * mul / div`, clamped to 0..160 | ✅ |
| 0x41 | LIGHT_ADD         | a0:x, a1:y, a2:radius, rgb32@+8 | add a light source to the room                          | 🟡   |
| 0x42 | LIGHT_CLEAR       | —                | forget all light sources                                               | ✅   |
| 0x43 | FLAG_CLEAR        | —                | dead state write (zero readers w oryginale — no-op 1:1)               | ✅   |
| 0x44 | FLAG_SET          | —                | dead state write (zero readers w oryginale — no-op 1:1)               | ✅   |
| 0x45 | SAVE_TICK         | a0:slot          | remember the current time; slots 0..15                                 | ✅   |
| 0x46 | GET_TICK_DELTA    | a0:slot          | `reg =` time since that slot was set                                   | 🟡   |
| 0x47 | NUDGE_ENT         | a0:id, a1:dx, a2:dy | move `entity[a0]` by (dx,dy)                                        | ✅   |
| 0x48 | FADE_START        | a0:step, imm32:target | start a palette fade, `step` % per 0x49; target 0=current 1=white 2=black 3=gray, else a file name | ✅ |
| 0x49 | FADE_STEP         | —                | one step of the fade; `reg = 1` when done                              | ✅   |
| 0x4A | PALETTE_SET       | imm32:target     | install the palette at once                                            | ✅   |
| 0x4B | GET_ENT_X         | a0:id            | `reg = x` of `entity[a0]`: its anchor if anchored, else its left edge  | ✅   |
| 0x4C | GET_ENT_Y         | a0:id            | same for y                                                             | ✅   |
| 0x4D | VAR_ADD           | a0:i, imm32      | `var[i] += imm`                                                        | ✅   |
| 0x4E | VAR_SUB           | a0:i, imm32      | `var[i] -= imm`                                                        | ✅   |
| 0x4F | RESULT_ZERO       | —                | RunScriptInterpreter will return 0; the script goes on. After a click the object script is then skipped | ✅   |
| 0x50 | MASK_ON_OFF       | a0:asset, a1:frame, a2:on | switch one walk-behind mask on or off                         | 🟡   |
| 0x51 | MASK_DEPTH        | a0:asset, a1:frame, a2:y | change the depth of one walk-behind mask                       | 🟡   |
| 0x52 | BEGIN_DIALOG      | a0:speaker, ptr:atlas name, ptr@+8:opts, ptr@+12:script | push a talking head: atlas and mouth script for the speaker | ✅ |
| 0x53 | PLAY_DIALOG       | ptr:key          | play the `[rozmowa]` section `key` of Gadki.scr, then give all speakers their old look back | ✅ |
| 0x54 | SHOW_PICTURE      | ptr:name         | load + display .pic fullscreen, wait for LMB / timeout                 | ✅   |
| 0x55 | END_FORCE         | —                | ends the script like 0x56, but the search for a LABEL or ENDIF steps over it | ✅ |
| 0x56 | EOF               | —                | end of stream                                                          | ✅   |
| 0x57 | DEBUG_LOG         | text@+4          | debug text; the original appends it to `__tmp.txt`                     | 🟡   |

0x08, 0x1E, 0x36 i 0x39 nie mają obsługi ani w oryginale, ani w porcie.

`len` zależy od opcode'u i bywa większe, niż potrzeba. Jeśli instrukcja
nie skoczyła, interpreter przesuwa się o `len*4` bajtów.

## Chodzenie i kliknięcia

Op 0x10 i 0x11 prowadzą jednego bohatera i czekają, aż dojdzie. Op 0x12
prowadzi obu do tego samego punktu, Fjej rusza około pół sekundy po
Ebku. O końcu op 0x12 decyduje `a2`:

- `a2 == 0` (dojście do wyjścia): koniec, gdy dojdzie pierwszy z nich
  albo gdy gracz kliknie. `var[4]` dostaje 1 po kliknięciu i 0 po
  dojściu, a `var[1]` i `var[2]` mówią, czy Ebek i Fjej jeszcze idą
  (0 = doszedł). Skrypt wyjścia czyta `var[4]`, zanim zmieni komnatę.
- `a2 != 0`: czekanie na obu.

To jedyny marsz, który kliknięcie przerywa, i jedyny, który zapisuje
`var[4]`. Podczas 0x10, 0x11 i 0x12 z `a2 != 0` kliknięcia przepadają.

`var[1]` i `var[2]` to też słowa flag Ebka i Fjeja. Dopóki skrypt trzyma
w nich bit 0x8000 (bohater gra animację) albo 0x4000 (skrypt wyjścia
czeka, aż bohaterowie dojdą), `BindActorWalker` nie zaczyna nowego
marszu, a `PerActorWaypointAdvanceTick` następnego odcinka trasy.

## Maski i światło

Op 0x2E stawia maski: niewidoczne kształty z głębokością, za którymi
chowają się postacie. Op 0x50 włącza i wyłącza jedną maskę, op 0x51
zmienia jej głębokość. Oba wskazują maskę przez id assetu i numer
klatki. Jak maska wycina sprite, opisuje
[entity-system.md](entity-system.md).

Op 0x41 dokłada źródło światła: punkt, promień i kolor. Sprite z flagą
0x10 dostaje barwę zależną od miejsca, w którym stoi. Gracz może to
wyłączyć opcją "Grafika". Handlery w kodzie nadal nazywają się
`ScriptCallSoundPlay` / `ScriptCallSoundStop`, z dźwiękiem nie mają nic
wspólnego.

## Różnice oznaczone 🟡

| Op | Co odbiega od oryginału |
|---|---|
| 0x0E | Port przerywa resztę trasy bohatera (oryginał ją zostawiał, więc następny tick wracał do marszu), a ukrytego bohatera na pierwszym planie pokazuje i zamraża jego skalę |
| 0x10-0x12, 0x15, 0x26, 0x3D | Port kończy czekanie najpóźniej po 1024-2048 klatkach, żeby skrypt nie zawisł |
| 0x18 | Oryginał bierze numer etykiety z `a1`, port z `a2`. Skrypty gry mają w `a2` zero, więc port nie znajduje etykiety i pętla wykonuje się raz |
| 0x21, 0x2B | Port porównuje id ze znakiem, więc id mniejsze niż 0x29 też uchodzą za przedmioty |
| 0x2C | Port skipuje exit-reachability graph step + 3502 B scene snapshot |
| 0x3E | Port nie ukrywa nieaktywnego bohatera |
| 0x3D, 0x41, 0x50, 0x51 | Oryginał bierze `a0` dosłownie, port zamienia 0x27/0x28 na that/this |
| 0x46 | Port liczy czas w milisekundach, oryginał w tickach po 10 ms. Skrypty gry nie używają 0x45/0x46 |
| 0x57 | Log idzie do stderr zamiast `__tmp.txt` (intencjonalne — no FS spam), i to tylko w buildzie z `-DWACKI_VERBOSE` |

## Opcode'y oznaczone ❌

*Currently none — wszystkie opcode'y są co najmniej dispatched.*

0x43/0x44 wcześniej tu były jako "no-op bo nie zRE'd consumer". Po
sprawdzeniu xrefs w oryginale: target zmiennej ma 2 WRITE refs
(op 0x43, 0x44) i **zero READ refs** w całym binary — zmienna jest
dead state nawet w oryginale. No-op w porcie jest 1:1 correct, więc
oba ✅.
