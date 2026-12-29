---
title: "Przeglądarka"
weight: 5
url: "/graj/"
layout: "graj"
description: "Zagraj w Wacki: Kosmiczna rozgrywka z 1998 roku w przeglądarce. Cała gra po polsku i za darmo, na komputerze i na telefonie."
params:
  familyKey: "web"
  pagetitle: "Wacki w przeglądarce: graj bez instalacji"
  sub: "Nic nie instalujesz i nie szukasz plików. Działa też na telefonie."
  device: "browser"
  controls:
    - { action: "Ruch kursora", input: "mysz albo palec" }
    - { action: "Idź, weź, użyj", input: "`LPM` albo dotknięcie" }
    - { action: "Zmień bohatera", input: "`Spacja` `PPM` albo dwa palce" }
    - { action: "Szybki zapis", input: "`F5`" }
    - { action: "Szybki odczyt", input: "`F9`" }
    - { action: "Pełny ekran", input: "`F11` albo przycisk pod grą" }
    - { action: "Wyjście do menu", input: "`Esc`" }
---

## Jak to działa

To ten sam silnik co na innych platformach, skompilowany do WebAssembly. Pliki
`DANE_*.DTA` są pocięte na paczki po 50-500 kB, ułożone w kolejności, w jakiej
potrzebuje ich gra. Strona trzyma w zapasie około 10 MB przed graczem.

Gdy serwer z danymi nie odpowiada, strona prosi o własne pliki: `DANE_*.DTA` albo
obraz płyty (sektory po 2048, 2352 albo 2448 bajtów). Zostają one na Twoim
urządzeniu.

## Coś nie działa?

Komunikaty gry są w konsoli przeglądarki (F12, zakładka *Console*). Dołącz je do
[zgłoszenia](https://github.com/mszula/wacki/issues/new/choose) razem z nazwą i
wersją przeglądarki.
