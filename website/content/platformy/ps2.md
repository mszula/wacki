---
title: "PlayStation 2"
weight: 70
params:
  familyKey: "console"
  asset: "wacki-ps2.zip"
  sub: "FreeMcBoot, uLaunchELF albo PCSX2"
  device: "ps2"
  onto: "na PlayStation 2"
  on: "na PlayStation 2"
  tagline: "Tak, Wacki śmigają też na PS2. Możesz grać padem albo myszą USB."
  pitch: "Konsola z FreeMcBoot i uLaunchELF albo PCSX2 na komputerze. Grasz z pada albo myszy USB."
  match: ["ps2", "playstation"]
  steps:
    - title: "Rozpakuj paczkę"
      text: "W środku `wacki-ps2.zip` jest folder `wacki/` z plikiem `wacki-ps2.elf` i podkatalogiem `data/`."
    - title: "Dorzuć pliki gry"
      text: "Skopiuj `Dane_*.dta` z oryginalnej płyty do `wacki/data/`."
    - title: "Przenieś na pendrive"
      text: "Wrzuć cały folder `wacki/` na pendrive sformatowany w FAT32."
    - title: "Uruchom na konsoli"
      text: "W uLaunchELF wybierz `mass:/wacki/wacki-ps2.elf`."
  controls:
    - { action: "Ruch kursora", input: "lewa gałka albo mysz USB" }
    - { action: "Idź, weź, użyj", input: "`✕`" }
    - { action: "Zmień bohatera", input: "`○`" }
    - { action: "Szybki zapis", input: "`R1`" }
    - { action: "Szybki odczyt", input: "`L1`" }
    - { action: "Pytanie o wyjście", input: "`START`" }
  problems:
    - title: "Jak zagrać w PCSX2?"
      text: "Włącz **Ustawienia → Emulacja → Włącz system plików hosta**. Potem **System → Boot ELF** i wskaż `wacki-ps2.elf`. Pliki `Dane_*.dta` muszą leżeć w `data/` obok niego."
    - title: "W PCSX2 widzę czarny ekran"
      text: "Gra nie znajduje plików. Sprawdź system plików hosta i folder `data/`. Możesz też zbudować obraz płyty skryptem `tools/build-ps2-iso.sh` i odpalić go przez **Boot ISO**."
    - title: "Gra się nie uruchamia"
      text: "W PCSX2 komunikaty są w konsoli programu. Dołącz je do [zgłoszenia](https://github.com/mszula/wacki/issues/new/choose) razem z wersją portu i sposobem uruchomienia: konsola czy PCSX2, USB czy ISO."
---

Potrzebujesz konsoli, na której działa FreeMcBoot albo FreeDVDBoot. Obraz rysuje
sprzętowo gsKit, dźwięk idzie przez audsrv, a zapisy lądują na karcie pamięci, z
własną ikoną.
