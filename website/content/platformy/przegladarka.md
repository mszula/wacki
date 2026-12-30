---
title: "Przeglądarka"
weight: 5
url: "/graj/"
layout: "graj"
params:
  icon: "🌐"
  familyKey: "web"
  cta: "Graj"
  sub: "Bez instalacji · komputer i telefon"
  pagetitle: "Wacki w przeglądarce — graj bez instalacji"
  tagline: "Klikasz i grasz, od razu w tej karcie."
  controls:
    - { action: "Ruch kursora", input: "mysz albo palec" }
    - { action: "Kliknięcie (idź / akcja)", input: "LPM albo dotknięcie" }
    - { action: "Przełącz postać", input: "Spacja / PPM albo dotknięcie dwoma palcami" }
    - { action: "Quick-save / quick-load", input: "F5 / F9" }
    - { action: "Pełny ekran", input: "F11 albo przycisk w rogu" }
    - { action: "Pytanie o wyjście do menu", input: "Esc" }
---

## Jak zacząć

Kliknij **Graj** na górze strony. Nic nie instalujesz i nie szukasz żadnych
plików: gra pobiera je sama w trakcie, kawałek po kawałku.

Do pierwszej lokacji pobiera się około 20 MB, a cała gra ze wszystkimi filmami ma
około 250 MB, więc na telefonie lepiej graj przez Wi-Fi. Co raz się pobrało,
zostaje w przeglądarce i drugi raz się nie pobiera.

## Na telefonie

Obróć telefon poziomo i włącz pełny ekran przyciskiem w rogu. Jeśli wolisz stałą
aplikację, jest [wersja na Androida](/platformy/android.html) z przyciskami na
ekranie.

## Skąd są pliki gry

Udostępniamy je tutaj za zgodą autora pomysłu i scenariusza gry. Prawa do niej
nadal należą do jej twórców.

<!--tech-->

## Jak to działa

To ten sam silnik co na innych platformach, skompilowany do WebAssembly. Pliki
`DANE_*.DTA` są pocięte na paczki po 50–500 kB, ułożone w kolejności, w jakiej
potrzebuje ich gra. Strona trzyma w zapasie około 10 MB przed graczem.

Gdy serwer z danymi nie odpowiada, strona prosi o własne pliki: `DANE_*.DTA` albo
obraz płyty (sektory po 2048, 2352 albo 2448 bajtów). Zostają one na Twoim
urządzeniu.

## Coś nie działa?

Komunikaty gry są w konsoli przeglądarki (F12, zakładka *Console*). Do zgłoszenia
błędu dołącz je razem z nazwą i wersją przeglądarki.
