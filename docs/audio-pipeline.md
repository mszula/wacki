# Audio pipeline

Dźwięk idzie dwiema drogami, nigdy naraz:

1. **Mixer** (`src/audio.c`) — 16 kanałów w jednym `SDL_AudioDevice`:
   muzyka, dialogi, tło komnaty i SFX
2. **Cutscene AVI** (`src/flic.c`) — własny `SDL_AudioDevice` na czas filmu.
   Mixer oddaje swój device na początku (`mixer_release`) i otwiera go znowu
   przy pierwszym dźwięku po filmie (→ [flic-decoder.md](flic-decoder.md))

Ten dokument skupia się głównie na najmniej oczywistym kawałku mixera:
**triggerach `[sampl]`** (`src/audio/sfx.c`), czyli SFX zsynchronizowanych z
klatkami animacji.

## Wysokopoziomowy przepływ

```mermaid
flowchart TB
    A[Wacky.scr] --> B[ParseSamplTagsForKomnata<br/>per komnata enter]
    B --> C[("g_sfx_table<br/>jeden wpis na linię [sampl]")]

    D[Per-entity VM tick] --> E[Atlas frame_idx changes]
    E --> F[TriggerFrameSfx<br/>asset_name, frame]
    F --> C
    F --> G{Pierwsza tupla linii<br/>z tą klatką}
    G -- stop --> H[sfx_stop<br/>→ mixer_stop_channel]
    G -- start --> J[Losowy WAV z linii<br/>WackiRand]
    J --> K[sfx_start<br/>→ mixer_assign_region]
    K --> L[SDL audio callback<br/>mixer_pull]
    H --> L
    L --> M[SDL audio device<br/>22050 Hz S16]
```

## Format `[sampl]` w `Wacky.scr`

Plik tekstowy z hierarchią `[etap]N / [komnata]X / [animacja]ATLAS.wyc /
[sampl] ...`. Każdy `[sampl]` wiąże listę WAV'ów z listą tupli
(klatek), które aktywują/dezaktywują wav-y.

Trzy kształty tupli:

| Kształt | Znaczenie |
|---|---|
| `(N,)` | Zagraj przy klatce N |
| `(N,M)` | Zagraj przy N, zatrzymaj przy M |
| `(,M)` | Tylko stop — przy klatce M zatrzymaj to, co gra z tej linii |

Tuple **nie mówią, czy dźwięk się zapętla**. O tym decyduje sam plik WAV
(patrz „Zapętlanie").

### Przykład „muffled rock" (Ebek idle)

```scr
[etap] 1
  [komnata] init
    [animacja] ebek.wyc
      [sampl] Muzik05.wav Muzik06.wav Muzik07.wav Muzik08.wav Muzik09.wav
              (95,) (,1) (,25) (,48) (,49) (,61)
```

Co tu się dzieje:

- Frame 95 Ebeka = klatka idle gdzie zakłada słuchawki → start trigger
- Random pool z 5 WAV'ów → pick jeden
- Każdy z tych plików ma w sobie pętlę, więc muzyka gra, dopóki coś jej
  nie zatrzyma
- 5 stop-only triggers na klatkach 1, 25, 48, 49, 61 — gdy Ebek
  wraca do dowolnej z nich, muzyka milknie

### Sekcje `[komnata] init` vs `[komnata] <name>`

```mermaid
flowchart LR
    A[komnata enter:<br/>load 'maluch.pic'] --> B[parse_komnata_sampl_tags]
    B --> C[ResetDynamicSfxTable]
    C --> D["Pass 1: parse [etap N] / [komnata] init"]
    D --> E["Pass 2: parse [etap N] / [komnata] maluch.pic"]
    E --> F[(g_sfx_table<br/>filled)]
```

`init` to per-stage default — sample'e które aplikują się do każdej
komnaty w etapie (np. idle-music Ebeka). `<name>` to room-specific —
ptak za oknem, dźwięk kiosku, kroki w korytarzu.

Obie sekcje trafiają do `g_sfx_table`. Liczy się tylko pierwszy blok
`[animacja]` danego assetu, tak jak w oryginale; żaden asset nie występuje
naraz w `init` i w sekcji komnaty.

## Per-frame trigger

`TriggerFrameSfx(atlas_name, frame)` wołają opcody per-entity VM, które
ustawiają klatkę (SET_FRAME, RANDOM_FRAME, ADVANCE_FRAME).

Każda linia `[sampl]` żyje osobno: ma własny losowy wybór, własny grający
dźwięk i własne klatki stopu. Dwie linie tego samego assetu mogą grać
jednocześnie. Dla każdej linii:

- Decyduje **pierwsza tupla, która wymienia tę klatkę**, i tylko przy
  dokładnym trafieniu, nie `>=`. Inaczej `(,1)` uciszałoby muzykę
  odpaloną w `(95,)` w tym samym ticku
- **Start** — losuje jeden WAV z linii. Jeśli to ten, który już gra: pętla
  gra dalej bez zmian, dźwięk jednorazowy zaczyna się od nowa. Jeśli inny:
  zastępuje poprzedni
- **Stop** — ucisza to, co gra z tej linii

## Zapętlanie

Tak jak w oryginale, pętlę wyznacza chunk `smpl` w pliku WAV: początek
różny od końca = zapętlaj. Skrypt nie ma na to wpływu. `wav_read_loop`
czyta punkty, `wav_scale_loop` przelicza je na 22050 Hz. Za krótki, ucięty
albo pusty chunk oznacza brak pętli.

Pętla nie musi obejmować całego pliku (np. projektor filmowy, drzwi komory): najpierw raz
leci wstęp, potem powtarza się sam region. Gdy pętla choć raz zawróciła,
kolejne odpalenie zaczyna od jej początku, bez wstępu, aż asset zostanie
zwolniony. To zachowanie oryginału.

Muzyka menu i tło komnaty zawsze powtarzają cały plik.

## Co zatrzymuje pętlę

| Zdarzenie | Gdzie |
|---|---|
| Klatka stopu | `TriggerFrameSfx` |
| Wylosowanie innego WAV-a z tej samej linii | `TriggerFrameSfx` |
| Skrypt zwalnia asset (op 0x31) lub niszczy encję | `ScriptCallDestroyEnt` → `StopAllSfxForAsset` |
| Skrypt ładuje nowy asset pod to samo id | `ScriptCallLoadAsset` → `StopAllSfxForAsset` |
| Encja wychodzi w całości poza ekran w poziomie | `ExecEntityScript` → `PlaceAssetSfx` |
| Zmiana komnaty, wyjście do menu | `ResetFrameSfxState` |

Poza ekranem klatki startu nie dają dźwięku. Po powrocie pętla rusza
ponownie, dźwięk jednorazowy nie. Tak milknie np. silnik samolotu, którego
linia nie ma klatki stopu.

## Mixer (`src/audio.c`)

Pojedynczy `SDL_AudioDevice`, 22050 Hz, S16, **stereo wewnętrznie**:

| Channel | Cel | Caller |
|---|---|---|
| 0 | Music (looped) | `PlayMenuMusic`, `TickMenuMusic` |
| 1 | Dialog speech | `PlayDialogLine`, `IsDialogLinePlaying` |
| 2..5 | Tło komnaty (warstwy, looped) | `PlayRoomMusic`, `StopRoomMusic` |
| 6..15 | SFX pool | `TriggerFrameSfx`, `PlaySfx` |

Gdy pula SFX jest pełna, nowy dźwięk zabiera kanał najstarszemu dźwiękowi
jednorazowemu. Pętli nie zabiera się nigdy, bo jej klatka startu może już
nie wrócić. Każde `mixer_assign` nadaje kanałowi nowy `serial`; linia
`[sampl]` pamięta serial swojego dźwięku i nie ruszy kanału, który w
międzyczasie dostał kto inny.

Sam device leży za audio HAL (`plat_audio_open/lock/close`): SDL w
`src/platform/sdl/audio_sdl.c` (bufor 2048 sampli, ~93 ms), audsrv na PS2.
HAL woła `mixer_pull`, gdy potrzebuje próbek.

### Backend compat (mmiyoo / handheld)

Miyoo Mini Plus SDL2 backend wspiera tylko mono S16 z własnym rozmiarem
bufora. `plat_audio_open` pozwala więc zmienić liczbę kanałów i sampli
(częstotliwość nie, bo wszystko jest już przeliczone na 22050 Hz) i zwraca,
co dostał. Mixer pracuje wewnętrznie w stereo, a na końcu `mixer_pull`
uśrednia L i R, jeśli `s_dev_chans == 1`:

```mermaid
flowchart LR
    A[16 mixer channels<br/>stereo internally] --> B[s_mix_tmp<br/>stereo scratch]
    B --> O[apply_output_options<br/>opcje SOŁUND]
    O --> C{s_dev_chans?}
    C -- 1 --> D[Downmix L+R → mono<br/>per frame]
    C -- 2 --> E[SDL_memcpy stereo]
    D --> F[SDL device buffer]
    E --> F
```

### Panorama

Dźwięki z linii `[sampl]` słychać z tej strony, po której stoi ich encja.
Co tick `ExecEntityScript` podaje do `PlaceAssetSfx` jej kolumnę na ekranie
(kotwicę, a bez niej środek klatki), z której wychodzi panorama
`x * 256 / 640 - 128`, od -127 do 127. Ciszej gra tylko strona dalsza: po
0,078 dB na każdy krok, czyli do 10 dB, a na samym brzegu milknie.
`sfx_pan_gains` zamienia to na wzmocnienia kanału (`gain_l`, `gain_r`,
128 = unity). Muzyka i głosy w dialogach grają zawsze na środku.

Domyślnie strony są odwrócone: encja z lewej gra głośniej w prawym
głośniku. Tak robi oryginał, a przycisk z zamienionymi głośnikami w oknie
SOŁUND to odwraca.

Różnica wobec oryginału: tam panoramę pamięta każdy plik WAV z osobna,
więc nowo wylosowany dźwięk stojącej encji zaczyna na środku. W porcie
pamięta ją linia `[sampl]`.

Opcody 0x41 i 0x42 nie mają z tym nic wspólnego. Mimo nazwy pliku
`src/audio/sound_queue.c` to źródła światła dla sprite'ów
(→ [entity-system.md](entity-system.md)).

### Opcje z okna SOŁUND

Oryginał po wyjściu z okna zamykał kartę dźwiękową i otwierał ją w nowym
formacie albo wcale. Port trzyma stały format wyjścia, więc te same opcje
zmieniają gotowy miks (`AudioApplySettings` → `apply_output_options`):

| Przycisk | Opcja | Co robi port |
|---|---|---|
| 0x12 | cały dźwięk | miks jest zerowany, ale kanały lecą dalej: po włączeniu pętle i muzyka po prostu wracają |
| 0x13 | 22 / 11 kHz | średnia z każdych dwóch ramek i prosta między średnimi: znika góra pasma, jak przy 11 kHz |
| 0x14 | stereo / mono | (L + R) / 2 na obu stronach |
| 0x15 | dialogi | op 0x52/0x53 są pomijane (`g_dialogues_on`), miks bez zmian |
| 0x16 | zamienione głośniki | odwraca panoramę, `sfx_set_speakers_swapped` |

Mono i zamiana głośników zmieniają tylko dźwięki z panoramą oraz muzykę
menu, jedyny plik stereo w grze (zamiana: tylko te pierwsze). Filmiki AVI
mają własne wyjście i opcji nie słuchają, tak jak w oryginale.

Dwie różnice wobec oryginału:

- Przy wyłączonym dźwięku oryginał przeskakuje kwestie dialogu, zanim
  pokaże tekst, bo czeka na koniec nagrania, które nie gra. W porcie
  kwestia trwa tyle co nagranie i tekst da się przeczytać.
- Po wyjściu klawiszem ESC oryginał zapamiętuje zmiany, ale gra po
  staremu do następnego otwarcia dźwięku. Port stosuje je od razu.

Osobnych wyłączników muzyki, głosów i dymków oryginał nie ma, więc port
też już nie.

### Muzyka

- **Menu**: `PlayMenuMusic("Dane_01.dta", 1)`. Plik ma 25 MB, więc nie jest
  ładowany w całości: `src/audio/music_stream.c` gra z zapętlonego ringu
  256 KB, który `TickMenuMusic` dopełnia co klatkę. Tak idzie każdy osobny
  WAV od 4 MB, o ile jest już w formacie mixera.
- **Komnata**: linie `[sampl]` stojące w sekcji komnaty przed pierwszym
  `[animacja]` albo `[rozmowa]` to nie SFX, tylko tło
  (`FindKomnataBgMusic`). Grają wszystkie naraz, każda zapętlona na swoim
  kanale (maks. 4). Komnata bez takich linii jest cicha.

Menu i komnata wykluczają się nawzajem.

## WAV loading

```c
int mixer_load_wav_loop(const char *name, Uint8 **buf, Uint32 *len,
                        struct MixLoop *loop) {
    // Try DTA archive FIRST — every WAV the scripts name lives there
    if (try_load_wav_from_dta(name, ...))  return 1;
    // Filesystem fallback — dev override (drop a WAV next to binary)
    if (try_load_wav_at(NULL, name, ...))  return 1;
    if (try_load_wav_at(g_data_root, ...)) return 1;
    if (try_load_wav_at("./data", ...))    return 1;
    return 0;
}   // (uproszczone: dalej konwersja do 22050 Hz S16 stereo i punkty pętli)
```

Kolejność istotna na slow storage (SD card na Miyoo): bez DTA-first
każdy SFX robiłby 6 nieudanych `fopen`, zanim trafi do archiwum.

Bufor po konwersji zwalnia `SDL_free`, nie `SDL_FreeWAV`.

## Test coverage

`tests/test_sampl_parser.c` pokrywa:

- Trzy kształty tupli (`(N,)`, `(N,M)`, `(,M)`)
- Random pool (multiple WAV-ów per start frame)
- Tło komnaty (`FindKomnataBgMusic`): ile ścieżek i gdzie się kończą
- Pełny pattern z `wacky.scr` — `Muzik05..09 (95,) (,1) (,25) (,48) (,49) (,61)`
- Edge cases: orphan `[sampl]`, kolejne `[animacja]` bloki, `[komnata]` boundary

`tests/test_mixer.c` uruchamia prawdziwe `audio.c` i `audio/sfx.c` na
sztucznym urządzeniu (`tests/fake_audio.c`): test zapisuje WAV o znanych
próbkach, odpala trigger i sprawdza, co mixer oddaje. Pokrywa zapętlanie,
warunki stopu, podkradanie kanałów, uszkodzone chunki `smpl`, muzykę
komnaty i menu, panoramę oraz opcje SOŁUND. Same przyciski sprawdza
`tests/test_options.c`.

## Referencje w kodzie

- **Parser**: `src/audio/sfx.c::ParseSamplTagsForKomnata`
- **Trigger**: `src/audio/sfx.c::TriggerFrameSfx`
- **Zapętlanie**: `src/audio.c::wav_read_loop`, `wav_scale_loop`
- **Panorama i stop poza ekranem**: `src/audio/sfx.c::PlaceAssetSfx`
- **Opcje dźwięku**: `src/audio.c::AudioApplySettings`, `src/menu/options.c`
- **Per-komnata wiring**: `src/scene/komnata.c::parse_komnata_sampl_tags`
- **Mixer callback**: `src/audio.c::mixer_pull`
- **Device**: `src/platform/sdl/audio_sdl.c`, `src/platform/ps2/audio_ps2.c`
- **Muzyka menu**: `src/audio/music_stream.c::music_stream_refill`
- **Tests**: `tests/test_sampl_parser.c` (parser), `tests/test_mixer.c`
  (odtwarzanie)
