# Budowanie ze źródeł

Każdy build wymaga `WACKI.EXE` z oryginalnej płyty w katalogu `data/`.
Narzędzie `tools/embed-pe-data` wycina z niego dwie sekcje (`.rdata` +
`.data`) i zaszywa je w binarce portu; bez tego pliku build nie ruszy.
Katalogu `data/` nie ma w repozytorium, trzeba go założyć (`mkdir -p data`
w przykładach niżej).

Wyniki lądują w `dist/`. Buildy na Miyoo i PS2 zaczynają od skasowania całego
`dist/`, więc wcześniejsze paczki najpierw stamtąd zabierz.

---

## PC (macOS / Linux / Windows)

Projekt buduje się standardowym `make`.

Wymagania:

- kompilator C (gcc lub clang)
- biblioteka SDL2 z plikami nagłówkowymi
- `WACKI.EXE` w `data/` (patrz wyżej)

Instalacja SDL2:

| System              | Polecenie                                          |
|---------------------|----------------------------------------------------|
| macOS (Homebrew)    | `brew install sdl2`                                |
| Debian / Ubuntu     | `sudo apt install libsdl2-dev`                     |
| Fedora              | `sudo dnf install SDL2-devel`                      |
| Arch                | `sudo pacman -S sdl2`                              |
| Windows (MSYS2)     | `pacman -S mingw-w64-x86_64-{gcc,SDL2} make`       |

W Homebrew, MSYS2, Archu i Fedorze pod nazwą SDL2 kryje się już
[`sdl2-compat`](https://github.com/libsdl-org/sdl2-compat), czyli API SDL2
zrobione na SDL3 (stan na grudzień 2026). Nagłówki i `sdl2-config` są na swoim
miejscu, więc zwykły build wygląda jak dawniej. Gotowa binarka potrzebuje
wtedy też SDL3, które menedżer pakietów doinstaluje sam. Różnica wychodzi
dopiero przy linkowaniu statycznym (niżej).

Budowanie:

```bash
mkdir -p data
cp /sciezka/do/plyty/WACKI.EXE data/
cp /sciezka/do/plyty/Dane_*.dta data/

make all
./dist/wacki
```

Wynikowa binarka trafia do `dist/wacki` (lub `dist\wacki.exe` na
Windowsie).

Po każdej zmianie w kodzie, także w nagłówkach, wystarczy samo `make`:
Makefile przebuduje, co trzeba. `make clean` jest potrzebne przy zmianie
samych opcji, np. gdy po zwykłym buildzie robisz statyczny.

Dla artefaktu releasowego bez zależności od `libSDL2` / `SDL2.dll`
linkuj SDL2 statycznie:

```bash
make all STATIC_SDL2=1
```

Potrzebna jest do tego statyczna biblioteka SDL2:

- **MSYS2** ma ją w pakiecie, razem z SDL3 w środku. Tak powstaje wydanie na
  Windowsa.
- **Homebrew** jej nie ma, bo `sdl2-compat` nie buduje się statycznie na
  macOS, i linkowanie kończy się błędem `Undefined symbols`. Trzeba zbudować
  ze źródeł właściwe SDL2 i wskazać jego `sdl2-config`:
  ```bash
  make all STATIC_SDL2=1 SDL2_CFG=/sciezka/do/sdl2/bin/sdl2-config
  ```
  CI robi tak na macOS i Linuksie, z SDL2 2.30.10. Gotowe polecenia są w
  [`build.yml`](.github/workflows/build.yml), w kroku „Build static SDL2 from
  source".
- Na **Linuksie** zależy to od dystrybucji.

---

## Handheld — Miyoo Mini Plus (OnionOS)

Build cross-kompilowany dla Miyoo Mini Plus odbywa się w kontenerze
Docker (wymagany Docker Desktop lub `docker.io`):

```bash
mkdir -p data
cp /sciezka/do/plyty/WACKI.EXE data/

make miyoo
./tools/pack-miyoo.sh
```

Wynik: `dist/wacki-miyoo.zip` zawierający gotową strukturę OnionOS
Ports do przeniesienia na kartę pamięci urządzenia.

Toolchain pobiera się automatycznie jako obraz Docker
(`bqcuongas/sdl2-miyoo`); na hoście wystarczy `make`, `docker`
i `WACKI.EXE` w `data/`.

---

## Handheld — Anbernic i PortMaster

Cross-build dla aarch64 + armhf odbywa się w kontenerze Docker z Debianem
bullseye, dzięki czemu binarkom wystarcza glibc 2.31 i SDL2 2.0.14. Kontener
jest amd64 i ma kompilatory skrośne, emulacja ARM nie jest potrzebna:

```bash
mkdir -p data
cp /sciezka/do/plyty/WACKI.EXE data/

./tools/build-portmaster.sh        # buduje obie architektury
./tools/pack-portmaster.sh         # składa paczkę
```

Pojedynczą architekturę zbudujesz przez `./tools/build-portmaster.sh
aarch64` lub `armhf`.

Wynik: `dist/Wacki.zip` — gotowa paczka PortMaster (skrypt startowy,
`port.json`, obie binarki, miejsce na dane). Nazwa `Wacki.zip` jest tym, czego
oczekuje „Install from zip" PortMastera; w wydaniach na GitHubie ten sam plik
jest publikowany jako **`wacki-portmaster.zip`** (CI woła
`./tools/pack-portmaster.sh dist/wacki-portmaster.zip`). SDL2 jest linkowane
dynamicznie: binarka korzysta z biblioteki dostarczanej przez
PortMaster w czasie uruchomienia (właściwy sterownik wyświetlania
per-urządzenie).

## Konsola — PlayStation 2

Cross-build przez obraz Docker **ps2dev** (toolchain
`mips64r5900el-ps2-elf` + SDL2-PS2). Na hoście wystarczy `docker`:

```bash
mkdir -p data
cp /sciezka/do/plyty/WACKI.EXE data/

./tools/build-ps2.sh        # buduje dist/wacki-ps2.elf
./tools/pack-ps2.sh         # składa dist/wacki-ps2.zip (ELF + README)
```

Wynik: `dist/wacki-ps2.zip` — bootowalny ELF z instrukcją uruchomienia
(`uLaunchELF` na sprzęcie z FreeMcBoot/FreeDVDBoot, albo „Boot ELF"
w PCSX2). `WACKI_STRIP=1 ./tools/build-ps2.sh` usuwa symbole do wydania;
domyślnie zostają (przydatne do debugowania przez PINE/PCSX2).

Tryb wideo (PAL / NTSC / 480p) wybiera się **w runtime** — ekranem wyboru
przy starcie ELF-a (domyślnie NTSC). Bootowalny obraz ISO z danymi w środku —
do PCSX2 bez konfiguracji HostFS — składa `./tools/build-ps2-iso.sh`; do tego
w `data/` muszą leżeć także pliki `Dane_*.dta`.

---

## Przeglądarka

Potrzebny jest [Emscripten](https://emscripten.org) 5.x (`brew install
emscripten`) i Node.js. SDL2 i kompilator TypeScriptu pobierają się same przy
pierwszym buildzie:

```bash
mkdir -p data
cp /sciezka/do/plyty/WACKI.EXE data/

./tools/pack-web.sh                    # buduje i składa dist/web/
python3 -m http.server -d dist/web     # http://localhost:8000
```

Wynik: `dist/web/`, czyli zwykłe pliki statyczne dla dowolnego hostingu, także
bez nagłówków COOP/COEP. Z `file://` strona nie ruszy. **Danych gry
(`DANE_*.DTA`) w niej nie ma**: strona projektu pobiera je z osobnego serwera,
którego adres stoi w `game.json` (pole `data`). Ten serwer odpowiada tylko jej,
więc strona uruchomiona u Ciebie poprosi o pliki z płyty albo jej obraz (`.bin`,
`.iso`). Zostają one na Twoim komputerze.

Ta sama gra jest podstroną strony projektu, [`/graj/`](https://mszula.github.io/wacki/graj/).
Hugo bierze ją z `dist/web`, więc najpierw buduj grę, potem stronę:

```bash
./tools/pack-web.sh
hugo server -s website                 # http://localhost:1313/wacki/graj/
```

Bez `dist/web` strona też się zbuduje, tylko gra się na niej nie wczyta. Na
GitHubie robi to `pages.yml`, po każdej zmianie strony albo silnika na `master`.

### Dane dla wersji przeglądarkowej

```bash
./tools/pack-web-data.py data dist/web-data --first tools/web-data/order.txt
```

Z kompletu plików `DANE_*.DTA` powstaje ok. 1400 paczek (250 MB) i spis
`data.json`, dla dowolnego hostingu plików statycznych. `order.txt` mówi, w jakiej
kolejności gra ich potrzebuje, pokój po pokoju. Serwer musi odpowiadać nagłówkiem
`Access-Control-Allow-Origin` z adresem strony z grą. Paczki mają nazwy z sumy
kontrolnej, więc mogą leżeć w cache bez końca, `data.json` nie. Ustawienia dla
Cloudflare i polecenie wdrożenia są w `tools/web-data/`.

Żeby wypróbować je u siebie, połóż wynik w `dist/web/` i wpisz w
`dist/web/game.json` `"data": "data.json"`.

Jeśli Emscripten narzeka na wersję Pythona, wskaż nowszą przez
`EMSDK_PYTHON=/sciezka/do/python3`.

---

## Android

Build w **Android Studio** (Gradle + CMake/NDK + SDL2). Inaczej niż pozostałe
targety Android nie buduje się przez `make` — projekt żyje w katalogu
`android/` (jego `app/jni/CMakeLists.txt` jest odpowiednikiem `mk/<target>.mk`).

```bash
# źródła SDL2 (submoduł, jednorazowo)
git submodule update --init --recursive

mkdir -p data
cp /sciezka/do/plyty/WACKI.EXE data/
make                              # generuje src/embedded_wacki_pe.c (wszywany blob)

# otwórz katalog android/ w Android Studio → Sync → Run,
# albo z linii poleceń (po wygenerowaniu wrappera):
cd android && ./gradlew assembleDebug
# APK: android/app/build/outputs/apk/debug/app-debug.apk
```

Android Studio dociągnie SDK 34 + NDK + CMake przy pierwszym „Sync".
APK jest małe — **danych gry (`DANE_*.DTA`) nie ma w paczce**. Przy pierwszym
uruchomieniu launcher prosi o wskazanie folderu z plikami `.DTA` (przez Storage
Access Framework); gra **czyta je wprost z tego folderu** (przez `content://`
fd), bez kopiowania. Sterowanie dotykiem: dotknięcie = klik/chodzenie, mały
przycisk po prawej albo Tab = zmiana postaci, Wstecz = pytanie o wyjście.
Szczegóły i rozwiązywanie problemów: [`android/README.md`](android/README.md).
