---
title: "macOS"
weight: 20
params:
  familyKey: "pc"
  asset: "wacki-macos-arm64.tar.gz"
  sub: "Apple Silicon, M1 i nowsze"
  device: "laptop"
  onto: "na macOS"
  on: "na macOS"
  tagline: "Połóż pliki gry obok `Wacki.app`, odblokuj ją raz i grasz."
  pitch: "Maki z Apple Silicon, M1 i nowsze. Rozpakowujesz, dorzucasz pliki z płyty i raz odblokowujesz aplikację."
  match: ["macos", "darwin", "osx"]
  steps:
    - title: "Rozpakuj paczkę"
      text: "Kliknij dwa razy `wacki-macos-arm64.tar.gz` w Finderze."
    - title: "Dorzuć pliki gry"
      text: "Folder `data/` z plikami `Dane_*.dta` połóż obok `Wacki.app`. Wielkość liter nie ma znaczenia."
    - title: "Odblokuj aplikację, tylko raz"
      text: "Otwórz `Wacki.app`. macOS ją zablokuje, bo nie jest podpisana certyfikatem Apple (kosztuje 99 $ rocznie, a port jest darmowy). Kliknij **Gotowe**, wejdź w **Ustawienia systemowe → Prywatność i bezpieczeństwo**, przewiń na dół i wybierz **Otwórz mimo to**."
    - title: "Graj"
      text: "Od teraz `Wacki.app` otwiera się zwykłym dwuklikiem."
  controls:
    - { action: "Idź, weź, użyj", input: "`LPM`" }
    - { action: "Zmień bohatera", input: "`Spacja` `PPM`" }
    - { action: "Szybki zapis i odczyt", input: "`F5` `F9`" }
    - { action: "Pełny ekran", input: "`F11`" }
    - { action: "Pytanie o wyjście", input: "`F12`" }
    - { action: "Menu od razu, bez zapisu", input: "`Esc`" }
  problems:
    - title: "Nie widzę przycisku „Otwórz mimo to”"
      text: |
        Pojawia się dopiero po próbie otwarcia aplikacji. Jeśli wolisz Terminal, w folderze z grą wystarczy jedna komenda:

        ```
        xattr -dr com.apple.quarantine Wacki.app
        ```

        Na macOS 14 i starszych działa też prawy klik na `Wacki.app` i **Otwórz**.
    - title: "Gra nie widzi plików Dane_*.dta"
      text: "Sprawdź, czy folder `data/` leży obok `Wacki.app`. Możesz też schować go w środku: prawy klik na aplikacji, **Pokaż zawartość pakietu** i `Contents/Resources/data/`."
    - title: "Gra się nie uruchamia"
      text: "Uruchom z Terminala `Wacki.app/Contents/MacOS/Wacki`, wtedy zobaczysz komunikaty. Dołącz je do [zgłoszenia](https://github.com/mszula/wacki/issues/new/choose) razem z wersją portu ze stopki ekranu tytułowego."
---

Wymagania: Mac z procesorem Apple Silicon (M1 albo nowszy). Na Maku z Intelem
zagrasz [w przeglądarce](/platformy/przegladarka).
