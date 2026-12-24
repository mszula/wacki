# Audio pipeline

Trzy źródła audio konkurują o pojedyncze `SDL_AudioDevice`:

1. **Mixer** (`src/audio.c`) — 16 kanałów, mówi do device co ~46 ms callback'iem
2. **Cutscene AVI** (`src/flic.c`) — własny SDL_AudioDevice na czas
   odtwarzania (otwiera + zamyka po zakończeniu, żeby nie kolidować z mixerem)
3. **`[sampl]` triggery** (`src/audio/sfx.c`) — wykorzystują mixer'a do
   gry SFX'ów zsynchronizowanych z klatkami animacji

Ten dokument skupia się głównie na (3) — najmniej oczywistym kawałku
z trzech mocno powiązanych mechanizmów.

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

`TriggerFrameSfx(atlas_name, frame)` wołane raz na klatkę gry, dla
każdego entity którego atlas zaawansował klatkę:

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
| Encja wychodzi w całości poza ekran w poziomie | `ExecEntityScript` → `SetAssetSfxOnScreen` |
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
| 6..15 | SFX pool | `TriggerFrameSfx`, `PlaySfx`, `PlaySfxPanned` |

Gdy pula SFX jest pełna, nowy dźwięk zabiera kanał najstarszemu dźwiękowi
jednorazowemu. Pętli nie zabiera się nigdy, bo jej klatka startu może już
nie wrócić. Każde `mixer_assign` nadaje kanałowi nowy `serial`; linia
`[sampl]` pamięta serial swojego dźwięku i nie ruszy kanału, który w
międzyczasie dostał kto inny.

### Backend compat (mmiyoo / handheld)

Miyoo Mini Plus SDL2 backend wspiera tylko mono S16 z fixed
buffer 1024. Mixer wewnętrznie pracuje stereo (dla pozycyjnego pan),
a w końcówce callback'a downmixuje L+R → mono jeśli `s_dev_chans == 1`:

```c
SDL_OpenAudioDevice(NULL, 0, &want, &s_mix_spec,
    SDL_AUDIO_ALLOW_CHANNELS_CHANGE | SDL_AUDIO_ALLOW_SAMPLES_CHANGE);
s_dev_chans = s_mix_spec.channels;  // 1 na Miyoo, 2 na desktopie
```

```mermaid
flowchart LR
    A[16 mixer channels<br/>stereo internally] --> B[s_mix_tmp<br/>stereo scratch]
    B --> C{s_dev_chans?}
    C -- 1 --> D[Downmix L+R → mono<br/>per frame]
    C -- 2 --> E[SDL_memcpy stereo]
    D --> F[SDL device buffer]
    E --> F
```

### Pozycyjne SFX (T36)

`PlaySfxPanned(wav, gain_l, gain_r)` ustawia `s_mix[ch].gain_l`/`gain_r`
per kanał (0..255, 128 = unity). Wektor pan obliczany przez
`SoundQueueMixForListener(listener_x, listener_y)` w `src/audio/sound_queue.c` —
zwraca packed `(R<<16)|(C<<8)|L`, `ScriptCallSoundPlay` rozkłada to
na `eL = L + C/2`, `eR = R + C/2`.

## WAV loading

```c
int mixer_load_wav(const char *name, Uint8 **buf, Uint32 *len) {
    // Try DTA archive FIRST — every shipped WAV lives there
    if (try_load_wav_from_dta(name, ...))  return 1;
    // Filesystem fallback — dev override (drop a WAV next to binary)
    if (try_load_wav_at(NULL, name, ...))  return 1;
    if (try_load_wav_at(g_data_root, ...)) return 1;
    if (try_load_wav_at("./data", ...))    return 1;
    return 0;
}
```

Kolejność istotna na slow storage (SD card na Miyoo): bez DTA-first
każdy SFX play robił 4-6 nieudanych `fopen` zanim trafił do archiwum
= ~30 ms straconych syscalli per call + flood of "Couldn't open"
printf'ów od SDL_RWops.

## Test coverage

`tests/test_sampl_parser.c` (10 cases) pokrywa:

- Trzy kształty tupli (`(N,)`, `(N,M)`, `(,M)`)
- Random pool (multiple WAV-ów per start frame)
- Pełny pattern z `wacky.scr` — `Muzik05..09 (95,) (,1) (,25) (,48) (,49) (,61)`
- Edge cases: orphan `[sampl]`, kolejne `[animacja]` bloki, `[komnata]` boundary

`tests/test_mixer.c` uruchamia prawdziwe `audio.c` i `audio/sfx.c` na
sztucznym urządzeniu (`tests/fake_audio.c`): test zapisuje WAV o znanych
próbkach, odpala trigger i sprawdza, co mixer oddaje. Pokrywa zapętlanie,
warunki stopu, podkradanie kanałów, uszkodzone chunki `smpl` oraz muzykę
komnaty i menu.

## Referencje w kodzie

- **Parser**: `src/audio/sfx.c::ParseSamplTagsForKomnata`
- **Trigger**: `src/audio/sfx.c::TriggerFrameSfx`
- **Zapętlanie**: `src/audio.c::wav_read_loop`, `wav_scale_loop`
- **Stop poza ekranem**: `src/audio/sfx.c::SetAssetSfxOnScreen`
- **Per-komnata wiring**: `src/scene/komnata.c::parse_komnata_sampl_tags`
- **Mixer callback**: `src/audio.c::mixer_pull`
- **Pozycyjny pan**: `src/audio/sound_queue.c::SoundQueueMixForListener`
- **Tests**: `tests/test_sampl_parser.c` (parser), `tests/test_mixer.c`
  (odtwarzanie)
