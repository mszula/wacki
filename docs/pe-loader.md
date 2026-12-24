# PE loader — embedowanie `WACKI.EXE` jako passive image

Najbardziej nietypowy trick w porcie. Oryginalna binarka `WACKI.EXE`
nie tylko zawierała kod x86 — przechowywała też **tablice danych
runtime'u**: tabele skryptów, palety, nazwy assetów, listy komnat,
parametry stage'y. Cała ta wiedza siedziała w sekcjach `.rdata` i
`.data` PE32.

Port nie wykonuje x86 (nie ma sensu — chcemy cross-platform), ale
musi dosięgnąć tych tablic. Rozwiązanie: w czasie buildu wyciągamy
`.rdata` + `.data` z `WACKI.EXE` i embedujemy je jako tablicę bajtów
w binarce engine'u. Runtime resolver mapuje oryginalne VA (`0x00400000+`)
na nasz blob — engine "wierzy" że jest stara binarka, tylko o jej
sekcji kodu zapomniano.

## Diagram

```mermaid
flowchart TB
    A[data/WACKI.EXE<br/>302 KB PE32] --> B[tools/embed-pe-data<br/>build-time]
    B --> C[Parse PE header<br/>find .rdata + .data sections]
    C --> D["src/embedded_wacki_pe.c<br/>blob + const PeSlice slices"]
    D --> E[Linked into wacki binary]

    F[Runtime engine] --> G[xlat_binary_ptr 0x00428220]
    G --> H[PeLoaderRead<br/>VA → blob offset]
    H --> I{VA w slice'ie?}
    I -- "tak, w danych z pliku" --> J[blob + offset]
    I -- "tak, w ogonie BSS" --> L[strona zer]
    I -- nie --> K["NULL + log<br/>(raz na uruchomienie)"]
```

## Layout `src/embedded_wacki_pe.c`

Wygenerowany — gitignored. Zawiera dwie tablice:

```c
const uint32_t g_wacki_pe_image_base = 0x00400000u;

const PeSlice g_wacki_pe_slices[] = {
    /*            va_start     va_end       blob_off     raw_size */
    { /* .rdata */ 0x00422000u, 0x00422f88u, 0x00000000u, 0x00001000u },
    { /* .data  */ 0x00423000u, 0x0047acb4u, 0x00001000u, 0x00026a00u },
};
const int g_wacki_pe_slice_count = 2;   // w pliku: sizeof / sizeof

unsigned char g_wacki_pe_blob[] = { 0x90, 0x20, 0x40, 0x00, ... };  // ~158 KB
const unsigned int g_wacki_pe_blob_len = 162304u;
```

`.data` jest w pamięci większa niż w pliku: bajty kończą się na VA
`0x00449A00`, a dalej, do `0x0047ACB4`, jest BSS, czyli zera.

Trzy sekcje pominięte:
- `.text` — kod x86 (nie wykonujemy)
- `.idata` — Import Address Table (Win32 API — nie istnieje na macOS/Linux/handheld)
- `.rsrc` — Win32 resources (ikona, version info — nie używane)

Co ważne: `g_wacki_pe_blob[]` **nie jest `const`** w przeciwieństwie do
`g_wacki_pe_slices[]`. Engine pisze do niej przez `SET_TAGGED_FIELD`
(op 0x27 w głównym VM) — poprawia bytecode aktora w miejscu, tak jak robił
to oryginał, gdy siedział on w zapisywalnej sekcji `.data`.

## Build-time tool — `tools/embed-pe-data.c`

```mermaid
flowchart LR
    A[Read WACKI.EXE] --> B[Parse DOS header]
    B --> C[Parse PE header]
    C --> D[Enumerate sections]
    D --> E{name in<br/>.rdata, .data?}
    E -- tak --> F[Append section bytes<br/>to output blob]
    E -- nie --> G[Skip]
    F --> H[Emit C source<br/>PeSlice struct + blob]
```

Output: `src/embedded_wacki_pe.c`, linkowany do `dist/wacki` jak każde inne
źródło.

## Runtime resolver — `xlat_binary_ptr` / `PeLoaderRead`

```c
const void *xlat_binary_ptr(uint32_t addr) {       // src/binary_data.c
    return addr ? PeLoaderRead(addr) : NULL;
}

static const void *embedded_read(uint32_t va) {    // src/pe_loader.c
    for (int i = 0; i < g_wacki_pe_slice_count; ++i) {
        const PeSlice *s = &g_wacki_pe_slices[i];
        if (va < s->va_start || va >= s->va_end) continue;
        uint32_t off = va - s->va_start;
        if (off < s->raw_size) return &g_wacki_pe_blob[s->blob_off + off];
        return s_bss_zero_page;                    // ogon BSS: 16 KB zer
    }
    // VA z .text / .idata / .rsrc → jeden LOG_INFO na uruchomienie
    return NULL;
}
```

Strona zer jest potrzebna, bo oryginał miał w BSS swoje zmienne globalne, a
niektóre skrypty i verb table wskazują na nie wprost. Każde VA z ogona BSS
dostaje tę samą stronę. Dla adresu spoza slice'ów resolver zwraca `NULL` i to
wołający musi go sprawdzić; log mówi developer'owi, że engine sięgnął do
sekcji, której nie embedujemy.

`PeLoaderInit` / `PeLoaderInitFromMemory` umieją też wczytać cały PE z pliku
albo z bufora i taki obraz ma wtedy pierwszeństwo przed slice'ami. Engine ich
nie używa, są dla testów i narzędzi.

Test pokrycia jest w
`tests/test_pe_loader.c` + `tests/test_pe_loader_lifecycle.c` +
`tests/test_pe_loader_malformed.c`.

## Co siedzi w tych sekcjach

Typowe adresy `0x004xxxxx` które engine resolves:

| Range | Co |
|---|---|
| `0x00422000`-`0x00422F88` | `.rdata` — stałe zmiennoprzecinkowe i tablice runtime'u C; port z nich nie korzysta |
| `0x00423000`-`0x00449A00` | `.data` — skrypty, tabele komnat i stage'y, verb table, bytecode encji, nazwy assetów |
| `0x00449A00`-`0x0047ACB4` | BSS — zmienne oryginalnego engine'u; port trzyma swoje w C, tu czyta zera |

Konkretne przykłady używane w naszym kodzie:

| VA | Co trzyma |
|---|---|
| `0x00442FA8` | Tablica 5 wskaźników na deskryptory stage'y, zakończona zerem (`STAGE_PTR_TABLE_VA` w `src/scene/stage.c`) |
| `0x00428220` | Deskryptor stage 1: tabela komnat, verb table, animacje bohaterów, nazwy atlasów, komnata startowa, filmy |
| `0x00428088` | Tabela komnat stage 1, po 14 bajtów na komnatę: nazwa, flagi, enter script, drugi skrypt |
| `0x004271E8` | Enter script pierwszej komnaty stage 1 |
| `0x004251C8` | Bytecode wejścia bohatera (`ACTOR_ENTRY_SCRIPT_VA` w `src/scene/play_loop.c`) |

## Dlaczego to ważne dla cross-platform

```mermaid
flowchart LR
    A[Original WACKI.EXE] -- pozostawione --> B[.text x86 code]
    A -- embedowane --> C[.rdata]
    A -- embedowane --> D[.data]
    A -- pominięte --> E[.idata Win32 imports]
    A -- pominięte --> F[.rsrc resources]

    G[Port wacki binary] -- ma w sobie --> C
    G -- ma w sobie --> D
    G -- nie ma --> B
    G -- nie potrzebuje --> E
    G -- nie potrzebuje --> F
```

Bez tej sztuczki port musiałby albo:
- **Replikować** wszystkie tabele danych ręcznie jako stałe w C — setki KB
  ręcznie przepisanego stuff'u, fragile, łatwo o pomyłkę
- **Pamiętać** o `WACKI.EXE` jako runtime dependency — psuje cross-platform
  bo musimy go shipować z każdym artefaktem
- **Wykonywać** oryginalny x86 code via JIT/emulator — to porzucamy
  cross-platform na ARM, no thanks

Embed slice tablicowy to złoty środek: zero runtime deps, zero
emulacji, działa na ARM tak samo jak na x86_64, a engine wierzy że
ma "swoje" sekcje danych.

## Build-time dependency

`data/WACKI.EXE` musi istnieć w czasie buildu. Plik prywatny (copyright
oryginału) — nie commitowany. W CI ściągany z prywatnego URL'a z secret
`WACKI_EXE_URL`. Sam plik nie ląduje w żadnym artefakcie release, ale jego
`.rdata` i `.data` są, bajt w bajt, w każdej zbudowanej binarce.

Testy nie potrzebują tego pliku: linkują `tests/embedded_wacki_pe_stub.c`.

Makefile gen rule:

```
$(EMBEDDED_PE_SRC): $(EMBEDDED_PE_BIN) $(EMBED_PE_TOOL)
	$(EMBED_PE_TOOL) $(EMBEDDED_PE_BIN) $(EMBEDDED_PE_SRC)
```

`embed-pe-data` jest buildowany przez `HOSTCC` (nie cross-compiler) bo
musi się wykonać na build machine — odtwarza C source który potem
idzie do cross-compile path.

## Referencje w kodzie

- **Embed tool**: `tools/embed-pe-data.c`
- **Generated file**: `src/embedded_wacki_pe.c` (gitignored)
- **Runtime resolver**: `src/binary_data.c::xlat_binary_ptr`,
  `src/pe_loader.c::PeLoaderRead`
- **Slice struct**: `include/wacki/embedded_exe.h`
- **Tests**: `tests/test_pe_loader.c`, `_lifecycle.c`, `_malformed.c`,
  `tests/test_binary_data.c`
