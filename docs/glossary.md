# Glosariusz — terminy z silnika i scenariuszy

Pliki `.scr` Wackich (`Wacky.scr`, `Item.scr`, `Gadki.scr`) i nazwy assetów
są po polsku. Engine internalnie używa transliteracji bez
ogonków albo skróconych form. Ta lista mapuje to co spotkasz w
plikach na zwykłą terminologię.

## Hierarchia gry

| Polski (skrypt) | Angielski (kod) | Co to |
|---|---|---|
| `etap` | stage / chapter | Rozdział gry — 5 etapów (1..5) |
| `komnata` | room / scene | Pojedyncze pomieszczenie/lokacja — 4, 8, 6, 6 i 1 w kolejnych etapach |
| `init` | per-stage default | Specjalna „komnata" w `Wacky.scr` — [animacja]/[sampl] wspólne dla całego etapu |
| `enter script` | scene entry script | Bytecode wykonywany przy wejściu do komnaty |
| `secondary script` | secondary script | Drugi bytecode komnaty, rusza zaraz po enter scripcie i dwóch klatkach. Ma go tylko `magaz3j` |
| `[etap]` `[komnata]` `[animacja]` `[sampl]` `[rozmowa]` | section tags | Hierarchiczne tagi w `Wacky.scr` i `Gadki.scr` |

## Aktorzy i NPC

| Polski | Angielski | Co to |
|---|---|---|
| `Ebek` | — | Główny bohater 1 (atlas `ebek.wyc`) |
| `Fjej` | — | Główny bohater 2 (atlas `fjej.wyc`) |
| `aktywny aktor` | active actor | `g_active_actor` — 0 (Ebek) lub 1 (Fjej), `SPACE` albo prawy przycisk myszy przełącza |
| `partner` | partner actor | Ten drugi |
| `przedm` | item / przedmioty | Asset z inventory items (atlas `przedm.wyc`) |
| `pasek` | bar — życie | Health bar — `pasek#N.wyc` per stage |
| `panel` | HUD panel | Pasek na dole ekranu: 6 slotów inventory, strzałki stron, portrety, OPCJE |

## Verb ID

Gra nie ma listy czasowników do wyboru. Verb ID to numer **obiektu**, który
da się kliknąć albo wziąć do ręki, a skrypt wybiera para `(this, that)`:
co trzymasz i w co klikasz.

| Verb ID | Co to |
|---|---|
| 0x01, 0x02 | Ebek, Fjej |
| 0x0F | "użyj na przedmiocie z panelu": sam przedmiot jest w `var[0x0F]` |
| 0x26 | Nic, czyli pusta ręka i pusty slot. Enter script dostaje parę 0x26/0x26 |
| 0x27, 0x28 | W skryptach: `this` i `that` |
| 0x29 .. 0xB6 | Przedmioty z inventory |
| pozostałe | Rzeczy w komnatach, osobno dla każdego etapu |

`g_held_item` to verb ID przedmiotu "w ręce" (0x26 = nic).

## Assety (rozszerzenia plików)

| Ext | Co to | Magic |
|---|---|---|
| `.wyc` | ANIM atlas — sprite sheet z animacją | `ANIM` (`0x4D494E41`) |
| `.msk` | MASK — kształty 1bpp: zasłanianie postaci (walk-behind) i pola do klikania | `MASK` (`0x4B53414D`) |
| `.fld` | FILD — walkability bitmap dla sceny | `FILD` (`0x444C4946`) |
| `.pic` | PIC — tło sceny, 8-bit paletted | `RAWB` (`0x42574152`) |
| `.pal` | PAL — paleta 256 × RGB triple albo gotowy LUT RGB12 | (no magic) |
| `.scr` | Tabele dźwięków i dialogów | zwykły tekst |
| `.wav` | Standard RIFF WAVE | `RIFF/WAVE` |
| `.dta` | `Dane_02`: archiwum z assetami. Reszta to zwykły WAV i filmy AVI | `BASE/SPIS`, `RIFF` |

Pełna spec: [asset-format.md](asset-format.md).

## Skrypty z dysku

| Plik | Co zawiera |
|---|---|
| `Wacky.scr` | Dźwięki: [etap]/[komnata]/[animacja]/[sampl], czyli który WAV przy której klatce |
| `Item.scr` | WAV-y z nazwą przedmiotu, grane gdy kursor postoi nad nim 2 s: `[001] p_001.wav` |
| `Gadki.scr` | Dialogi: [rozmowa] z WAV-em i znacznikami [eb]/[fj]/[nic], kto mówi |

Logiki gry w nich nie ma. Bytecode obu VM-ów siedzi w `WACKI.EXE`
(→ [pe-loader.md](pe-loader.md)).

## VM jargon

| Termin | Co znaczy |
|---|---|
| `główna VM` / `main VM` | `RunScriptInterpreter` w `src/vm/main.c` — 84 opcode'y dla scenariusza |
| `per-entity VM` | `ExecEntityScript` w `src/actor/vm.c` — 37 opcode'ów dla animacji pojedynczych encji |
| `opcode` | Pojedyncza instrukcja bytecode'u — `[op:u8][len:u8][operands]`; `len` liczy dwordy w głównym VM, a słowa u16 w per-entity VM |
| `dispatcher` | Główna pętla switch w VM |
| `script_vars` | `g_script_vars[]` — globalna tablica 297 int32 vars |
| `return_reg` | `g_script_vars[4]` — rejestr powrotu (RAND, HAS_ITEM, przerwany marsz itd.) |
| `bytecode VA` | Original 0x004xxxxx address — resolved through PE loader slice table |

## Tagi w `[sampl]` tuplach

```
[sampl] wav1.wav wav2.wav (N,) (N,M) (,M)
```

| Kształt | Znaczenie |
|---|---|
| `(N,)` | Zagraj przy klatce N |
| `(N,M)` | Zagraj przy N, zatrzymaj przy M |
| `(,M)` | Tylko stop — przy klatce M zatrzymaj cokolwiek z tego [sampl] |

Pełen opis: [audio-pipeline.md](audio-pipeline.md).

## Save / load

| Termin | Co to |
|---|---|
| `Wacki.sav` | Plik save'a, format `WackiSaveFile` w `include/wacki/types.h` |
| `slot` | Jeden z 10 slot'ów — `slots[0]` nadpisuje quicksave (F5/F9) |
| `stage_indicator` | ID komnaty w slocie (0 = empty) |
| `scene_snapshot` | Nazwa myli: to inventory, 60 slotów |
| `world_default_snapshot` | Nazwa myli: to miniaturka 126×78 do menu Save/Load |

## Często mylone

- **`komnata` vs `scena`** — używane wymiennie. Engine kod używa
  „scene", scripty używają „komnata".
- **`etap` vs `stage`** — to samo. Script używa polskiego.
- **`atlas` vs `asset`** — atlas konkretnie znaczy `.wyc` (sprite sheet),
  asset to ogólnie każdy ładowany plik (atlas, mask, fild itd.).
- **`drawn_x/y` vs `anchor_x/y`** — anchor to **logiczna** pozycja entity
  (gdzie skrypt ją trzyma), drawn to **rendered** pozycja po
  przejściu przez per-frame VM. Mogą się różnić jeśli VM oscyluje
  (`X_OSCILLATE`/`Y_OSCILLATE` opcode'y).
- **`bytecode` vs `script`** — w tych dokumentach "skrypt" to zwykle ciąg
  bytecode'u z danych `WACKI.EXE` (enter script, skrypt kliknięcia), a nie
  plik `.scr`. Pliki `.scr` to tekst.
