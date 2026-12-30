---
title: "Anbernic i PortMaster"
weight: 60
params:
  familyKey: "handheld"
  asset: "wacki-portmaster.zip"
  sub: "Anbernic, Powkiddy, TrimUI, RGB30 i dziesiątki innych"
  device: "horizontal"
  onto: "na PortMastera"
  on: "na Anbernicu i PortMasterze"
  tagline: "Jedna paczka na Anbernica, Powkiddy, TrimUI i całą resztę."
  pitch: "Anbernic, Powkiddy, TrimUI, RGB30 i dziesiątki innych. Jedna paczka dla PortMastera."
  match: ["portmaster"]
  steps:
    - title: "Wgraj paczkę przez PortMaster"
      text: "Wybierz „Install from zip” i wskaż `wacki-portmaster.zip`. Możesz też wrzucić ją do folderu `autoinstall` PortMastera."
    - title: "Dorzuć pliki gry"
      text: "Skopiuj `Dane_*.dta` z oryginalnej płyty do `/roms/ports/Wacki/data/`."
    - title: "Uruchom z menu"
      text: "Wybierz **Ports → Wacki**."
  controls:
    - { action: "Ruch kursora", input: "gałka albo krzyżak" }
    - { action: "Idź, weź, użyj", input: "dolny przycisk" }
    - { action: "Zmień bohatera", input: "prawy przycisk" }
    - { action: "Szybki zapis", input: "`R1`" }
    - { action: "Szybki odczyt", input: "`L1`" }
    - { action: "Pytanie o wyjście", input: "`START`" }
    - { action: "Wyjście z gry", input: "`START` `SELECT`" }
  problems:
    - title: "Przyciski działają na odwrót"
      text: "Na Anbernicu litery A i B są zamienione względem Xboxa. Kieruj się miejscem: dolny klika, prawy zmienia bohatera."
    - title: "Nie mam PortMastera"
      text: "Fabryczny system Anbernica zwykle go nie ma. Jest za to w muOS, ROCKNIX, Knulli, ArkOS, JELOS i Batocerze."
    - title: "Gra się nie uruchamia"
      text: "Na karcie powstaje plik `ports/Wacki/log.txt`. Dołącz go do [zgłoszenia](https://github.com/mszula/wacki/issues/new/choose) razem z wersją portu, modelem urządzenia i systemem."
---

W jednej paczce są dwa programy:

- **aarch64**: Anbernic RG35XX Plus, H, SP i 2024, RG34XX, RG40XX, RG28XX, RG CubeXX, RG353x, RG503 i RG552, a także Powkiddy, TrimUI, RGB30 i Miyoo Flip
- **armhf**: Anbernic RG351 i oryginalny RG35XX przez Koriki albo Batocerę
