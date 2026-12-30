---
title: "Windows"
weight: 10
params:
  familyKey: "pc"
  asset: "wacki-windows-x86_64.zip"
  sub: "Windows 10 i 11, 64-bit"
  device: "monitor"
  onto: "na Windowsa"
  on: "na Windowsie"
  tagline: "Rozpakuj, kliknij dwa razy `wacki.exe` i grasz."
  pitch: "Windows 10 i 11, 64-bit. Rozpakowujesz, dorzucasz pliki z płyty i klikasz dwa razy."
  match: ["windows", "win64", "win32"]
  steps:
    - title: "Rozpakuj paczkę"
      text: "Wrzuć `wacki-windows-x86_64.zip` do dowolnego folderu i rozpakuj."
    - title: "Dorzuć pliki gry"
      text: "Skopiuj `Dane_*.dta` z oryginalnej płyty do podkatalogu `data/` obok `wacki.exe`. Wielkość liter nie ma znaczenia."
    - title: "Uruchom wacki.exe"
      text: "Za pierwszym razem gra zapyta, czy wolisz pełny ekran, czy okno. Wybór zapamięta, a w trakcie zmienisz go klawiszem F11."
  controls:
    - { action: "Idź, weź, użyj", input: "`LPM`" }
    - { action: "Zmień bohatera", input: "`Spacja` `PPM`" }
    - { action: "Szybki zapis i odczyt", input: "`F5` `F9`" }
    - { action: "Pełny ekran", input: "`F11`" }
    - { action: "Pytanie o wyjście", input: "`F12`" }
    - { action: "Menu od razu, bez zapisu", input: "`Esc`" }
  problems:
    - title: "Gra się nie uruchamia"
      text: "Obok `wacki.exe` powstaje plik `wacki.log`. Dołącz go do [zgłoszenia](https://github.com/mszula/wacki/issues/new/choose) razem z wersją portu ze stopki ekranu tytułowego."
    - title: "Gra nie widzi plików Dane_*.dta"
      text: "Szuka po kolei: `WACKI_PATH`, katalog uruchomienia, `./data/`, katalog programu, napędy CD i podłączone dyski. Jak nic nie znajdzie, zapyta Cię o folder."
---

Wymagania: Windows 10 albo 11, 64-bit. Wybór ekranu zapisuje się w pliku
`wacki.cfg` obok gry. Okno możesz rozciągać za róg, obraz trzyma proporcje.
