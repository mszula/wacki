# Biblioteki innych autorów w paczkach

Kod portu jest na GPL v3 (plik `LICENSE`). Paczki z wydań zawierają też kod
wymieniony niżej, na licencjach jego autorów. Pełne teksty, skopiowane
z plików licencyjnych tych projektów, są w katalogu `licenses/`. Każda paczka
ma ten sam komplet plików, tabele mówią, czego dotyczą.

W binarce gry jest też fragment oryginalnego `WACKI.EXE`, opisany
[na końcu](#dane-z-wackiexe).

## Gra

### macOS, Linux, Windows

| Składnik | Gdzie | Licencja | Tekst |
|---|---|---|---|
| [SDL2](https://libsdl.org) | wlinkowane statycznie. macOS i Linux: 2.30.10 ze źródeł. Windows: pakiet `SDL2` z MSYS2 (od listopada 2026 jest nim `sdl2-compat` razem z SDL3, oba na tej samej licencji) | zlib | `SDL.txt` |
| HIDAPI, część SDL2 | jak wyżej | do wyboru: GPL v3, BSD, oryginalna HIDAPI | `SDL-hidapi.txt` |
| yuv2rgb, część SDL2 | jak wyżej | BSD (3 punkty) | `SDL-yuv2rgb.txt` |
| [mingw-w64](https://www.mingw-w64.org) (kod startowy i pomocniczy) | tylko Windows, wlinkowane statycznie | różne, wymienione w pliku | `mingw-w64-runtime.txt` |
| libgcc z [GCC](https://gcc.gnu.org) | tylko Windows, wlinkowane statycznie | GPL v3 z GCC Runtime Library Exception 3.1 | `LICENSE`, `GCC-runtime-exception.txt` |

### Miyoo i PortMaster

Z kodu jest w paczce tylko silnik. SDL2 i pozostałe biblioteki pochodzą
z urządzenia.

### Android

| Składnik | Gdzie | Licencja | Tekst |
|---|---|---|---|
| SDL2 2.32.8 (z HIDAPI i yuv2rgb, jak wyżej) | `libSDL2.so` i klasy Javy `org.libsdl.app` | zlib | `SDL.txt`, `SDL-hidapi.txt`, `SDL-yuv2rgb.txt` |
| [LLVM libc++](https://libcxx.llvm.org) z Android NDK | `libc++_shared.so` | Apache 2.0 z wyjątkami LLVM | `libcxx-Apache-2.0.txt` |
| AndroidX DocumentFile 1.0.1 i Annotation | klasy Javy `androidx.*` | Apache 2.0 | tekst Apache 2.0 w `libcxx-Apache-2.0.txt` (bez wyjątków LLVM) |

### PlayStation 2

Wszystko jest wlinkowane statycznie w `wacki-ps2.elf`, w wersjach z obrazu
Dockera `ps2dev/ps2dev`.

| Składnik | Co z niego | Licencja | Tekst |
|---|---|---|---|
| [ps2sdk](https://github.com/ps2dev/ps2sdk) | biblioteki EE oraz moduły IOP: iomanX, fileXio, cdfs, audsrv, mcman, mcserv, usbd, ps2mouse, bdm, bdmfs_fatfs, usbmass_bd | Academic Free License 2.0 | `ps2sdk-gsKit-AFL-2.0.txt` |
| [FatFs](http://elm-chan.org/fsw/ff/) (ChaN) | w module bdmfs_fatfs | licencja FatFs (BSD, 1 punkt) | `FatFs.txt` |
| [gsKit](https://github.com/ps2dev/gsKit) | gskit, dmakit, gskit_toolkit | Academic Free License 2.0 | `ps2sdk-gsKit-AFL-2.0.txt` |
| SDL2 2.32.10 (port PS2) | libSDL2 | zlib | `SDL.txt` |
| [ps2_drivers](https://github.com/fjtrujy/ps2_drivers) | libps2_drivers | plik `LICENSE` projektu to GPL v3, jego README podaje GNU Library GPL v2 | `LICENSE` |
| [pthread-embedded](https://github.com/ps2dev/pthread-embedded) | libpthread | plik `LICENSE` projektu to MIT, `COPYING` podaje LGPL 2.1 dla kodu z pthreads-win32 | `pthread-embedded.txt`, `LGPL-2.1.txt` |
| [newlib](https://github.com/ps2dev/newlib) | libc, libm | różne, wymienione w pliku | `newlib.txt` |
| libgcc z GCC | libgcc | GPL v3 z GCC Runtime Library Exception 3.1 | `LICENSE`, `GCC-runtime-exception.txt` |
| [font8x8](https://github.com/dhepper/font8x8) (Daniel Hepper) | czcionka ekranu wyboru trybu wideo | public domain | w README projektu |

## Wacki Assets Explorer

| Składnik | Gdzie | Licencja | Tekst |
|---|---|---|---|
| [Nuklear](https://github.com/Immediate-Mode-UI/Nuklear) 4.13.3, z stb_truetype i stb_rect_pack w środku | wkompilowane | do wyboru: MIT albo public domain | `nuklear.txt`, `stb.txt` |
| [ProggyClean](https://github.com/bluescan/proggyfonts) (Tristan Grimmer), czcionka w Nuklear | wkompilowane | MIT | `ProggyClean.txt` |
| [stb_image_write](https://github.com/nothings/stb) 1.16 | wkompilowane | do wyboru: MIT albo public domain | `stb.txt` |
| [msf_gif](https://github.com/notnullnotvoid/msf_gif) | wkompilowane | do wyboru: MIT albo public domain | `msf_gif.txt` |
| [tinyfiledialogs](https://github.com/native-toolkit/tinyfiledialogs) 2.9.3 | wkompilowane | zlib | `tinyfiledialogs.txt` |
| SDL2 | macOS: dylib z Homebrew w `.app`. Windows: `SDL2.dll` z MSYS2. Linux: brak w paczce, używa systemowego | zlib | `SDL.txt`, `SDL-hidapi.txt`, `SDL-yuv2rgb.txt` |
| mingw-w64 i libgcc | tylko Windows, w `.exe` i dołączonych DLL | jak w tabeli gry | `mingw-w64-runtime.txt`, `LICENSE`, `GCC-runtime-exception.txt` |

## Dane z `WACKI.EXE`

To nie jest biblioteka ani kod portu, tylko część oryginalnej gry z 1998 r.
Binarka silnika na każdej platformie ma w sobie dwie sekcje pliku `WACKI.EXE`:
`.rdata` i `.data`, razem 162 304 bajty, bajt w bajt takie jak w oryginale. Są
w nich skrypty gry i tablice, z których silnik korzysta w trakcie gry, m.in.
listy komnat i etapów oraz nazwy plików z grafiką i dźwiękiem. Kodu maszynowego
(`.text`) i zasobów Windows (`.rsrc`) w binarce nie ma.

Sekcje wycina przy budowaniu `tools/embed-pe-data` z `data/WACKI.EXE`. Ani ten
plik, ani wygenerowany z niego `src/embedded_wacki_pe.c` nie są w repozytorium.
Szczegóły techniczne opisuje `docs/pe-loader.md`.

Prawa do tych danych mają twórcy gry i jej wydawca (Seven Stars Multimedia,
TopWare Interactive Polska). GPL v3 obejmuje kod portu, nie te dane.

Wacki Assets Explorer ich nie zawiera.
