# Health bar (pasek życia) — depletion mechanism

**Status: działa 1:1 z oryginałem.** Pasek nie ma własnej logiki w engine'ie.
Liczbę urazów trzymają skrypty w zmiennej `var[16]`, a skrypt, w którym
bohaterom dzieje się krzywda, podmienia encji paska bytecode. Trzeci uraz to
śmierć.

## Co dzieje się w runtime'ie

```mermaid
flowchart TB
    A[Enter script komnaty] --> B["SPAWN_ENTITY 0x65<br/>(asset pasek#N.wyc)"]
    B --> C["SET_SPRITE_SCRIPT 0x65<br/>klatka 0, 8 albo 16 wg var[16]"]

    D[Skrypt akcji: bohater obrywa] -- TAILCALL --> E[Skrypt urazu]
    E --> F["SET_SPRITE_SCRIPT 0x65<br/>animacja 7 klatek"]
    F --> G["WAIT 100 (1 s)<br/>var[16] += 1"]
    G --> H{"var[16] == 3?"}
    H -- nie --> I["GO_ROOM 0x26<br/>powrót do komnaty"]
    H -- tak --> J["var[16] = 0<br/>var[14] = 1 → Dane_14, koniec gry"]
```

Każdy etap 1-4 ma własny skrypt urazu, a akcje kończą się skokiem do niego
(op 0x24):

| Etap | Skrypt urazu | Ile miejsc do niego skacze |
|---:|---|---:|
| 1 | `0x00423F60` | 4 |
| 2 | `0x0042A420` | 5 |
| 3 | `0x00432CC0` | 12 |
| 4 | `0x0043CE38` | 8 |

Bytecode paska jest krótki: `SET_FRAME` 0, 8 albo 16, potem
`ADVANCE_FRAME 1` siedem razy z `SET_DELAY 4`. `var[16]` siedzi w
`script_vars`, więc save pamięta stan paska.

`src/scene/hud_paint.c::paint_health_bar()` tylko re-blituje aktualną
klatkę entity nad panelem: entity-render pass narysował ją przed panelem,
trzeba ponownie po nim, żeby była na wierzchu.

## Asset

- Plik: `pasek#N.wyc` (N = 1..4 per etap; etap 5 paska nie ma)
- Atlas: 24 klatki 172×3 na pozycji (7, 403) — pełny zielony → żółty →
  czerwony → prawie pusty; po 8 klatek na uraz
- Id assetu i encji: 0x65 (101), flagi 0x0A40
- Ładowany przez `LOAD_ASSET` (op 0x2D) w bytecodzie z `.data` `WACKI.EXE`,
  nie z `Wacky.scr`

## Jak to sprawdzić samemu

Adresy wyżej to VA z `WACKI.EXE` (→ [pe-loader.md](pe-loader.md)). Instrukcje
ruszające pasek zaczynają się od bajtów `0F 02 65 00` (`SET_SPRITE_SCRIPT` dla
encji 0x65), a dodanie urazu to `4D 02 10 00 01 00 00 00`
(`VAR_ADD var[16], 1`).
