---
title: "Miyoo"
weight: 50
params:
  familyKey: "handheld"
  asset: "wacki-miyoo.zip"
  sub: "Mini i Mini Plus z OnionOS"
  device: "vertical"
  onto: "na Miyoo"
  on: "na Miyoo"
  tagline: "Rozpakuj na kartę, dorzuć pliki gry i gotowe."
  pitch: "Miyoo Mini i Mini Plus z OnionOS. Rozpakowujesz na kartę i dorzucasz pliki z płyty."
  match: ["miyoo", "onion"]
  steps:
    - title: "Rozpakuj na kartę"
      text: "Zawartość `wacki-miyoo.zip` wrzuć do głównego katalogu karty. Folder `Roms/` połączy się z tym, który już tam jest."
    - title: "Dorzuć pliki gry"
      text: "Skopiuj `Dane_*.dta` z oryginalnej płyty do `Roms/PORTS/Games/Wacki/data/`."
    - title: "Uruchom z menu"
      text: "Włóż kartę i wybierz **Ports → Adventure → Wacki Kosmiczna rozgrywka**."
  controls:
    - { action: "Ruch kursora", input: "krzyżak" }
    - { action: "Idź, weź, użyj", input: "`A`" }
    - { action: "Zmień bohatera", input: "`B`" }
    - { action: "Szybki zapis", input: "`R1` `R2`" }
    - { action: "Szybki odczyt", input: "`L1` `L2`" }
    - { action: "Pytanie o wyjście", input: "`START`" }
    - { action: "Wyjście z gry", input: "`MENU`" }
  problems:
    - title: "Kursor jest za szybki albo za wolny"
      text: "Krzyżak przyspiesza, kiedy go trzymasz. Żeby dokładnie wycelować, naciskaj go krótko."
    - title: "Gry nie ma w menu"
      text: "Potrzebujesz OnionOS 4.2 albo nowszego. Fabryczny system Miyoo nie uruchamia portów w ten sposób."
    - title: "Gra się nie uruchamia"
      text: "Na karcie powstaje plik `Roms/PORTS/Games/Wacki/wacki.log`. Dołącz go do [zgłoszenia](https://github.com/mszula/wacki/issues/new/choose) razem z wersją portu i systemu."
---

Port najlepiej sprawdzony jest na Miyoo Mini Plus. Na zwykłym Mini działa ta sama
paczka. Dla Anbernica i innych urządzeń z PortMasterem jest [osobna paczka](/platformy/portmaster).
