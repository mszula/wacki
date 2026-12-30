---
title: "Linux"
weight: 30
params:
  familyKey: "pc"
  asset: "wacki-linux-x86_64.tar.gz"
  sub: "x86_64, także Steam Deck"
  device: "deck"
  onto: "na Linuksa"
  on: "na Linuksie"
  tagline: "Rozpakuj, odpal `./wacki` i grasz. SDL2 jest już w środku."
  pitch: "Dystrybucje x86_64 i Steam Deck. Rozpakowujesz, dorzucasz pliki z płyty i odpalasz `./wacki`."
  match: ["linux"]
  steps:
    - title: "Rozpakuj paczkę"
      text: "Rozpakuj `wacki-linux-x86_64.tar.gz` w dowolnym katalogu."
    - title: "Dorzuć pliki gry"
      text: "Skopiuj `Dane_*.dta` z oryginalnej płyty do podkatalogu `data/` obok programu. Wielkość liter nie ma znaczenia."
    - title: "Uruchom ./wacki"
      text: "Za pierwszym razem gra zapyta, czy wolisz pełny ekran, czy okno. Wybór zapamięta w `wacki.cfg`."
  controls:
    - { action: "Idź, weź, użyj", input: "`LPM`" }
    - { action: "Zmień bohatera", input: "`Spacja` `PPM`" }
    - { action: "Szybki zapis i odczyt", input: "`F5` `F9`" }
    - { action: "Pełny ekran", input: "`F11`" }
    - { action: "Pytanie o wyjście", input: "`F12`" }
    - { action: "Menu od razu, bez zapisu", input: "`Esc`" }
  problems:
    - title: "Brakuje wersji GLIBC"
      text: "Paczka powstaje na aktualnym Ubuntu LTS. Na starszej dystrybucji [zbuduj grę ze źródeł](https://github.com/mszula/wacki/blob/master/BUILDING.md)."
    - title: "Jak uruchomić na Steam Decku?"
      text: "W trybie pulpitu rozpakuj paczkę, dorzuć pliki gry i odpal `./wacki`. Potem możesz dodać ją do biblioteki jako grę spoza Steama i grać z pada."
    - title: "Gra się nie uruchamia"
      text: "Komunikaty lecą do terminala, z którego ją odpalasz. Dołącz je do [zgłoszenia](https://github.com/mszula/wacki/issues/new/choose) razem z wersją portu ze stopki ekranu tytułowego."
---

Wymagania: Linux x86_64 z glibc nie starszym niż w aktualnym Ubuntu LTS. SDL2 jest
wlinkowane na stałe, więc nic nie doinstalowujesz.

| Opcja | Co robi |
|---|---|
| `--scale N` | okno powiększone N razy (gra liczy obraz w 640×480) |
| `--scaler nearest`, `linear` albo `best` | sposób skalowania |
| `--fullscreen` albo `-f` | start na pełnym ekranie |
| `--start-stage N` | start od mapy z odblokowanym etapem N, bez menu i intra |
| `WACKI_PATH=...` | ścieżka do katalogu z plikami gry |
