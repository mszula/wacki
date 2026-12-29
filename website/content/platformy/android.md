---
title: "Android"
weight: 40
params:
  familyKey: "mobile"
  asset: "wacki-android.apk"
  sub: "Telefony i tablety, Android 7+"
  device: "phone"
  onto: "na Androida"
  on: "na Androidzie"
  tagline: "Zainstaluj, wskaż folder z plikami gry i grasz."
  pitch: "Telefony i tablety, Android 7 i nowsze. Instalujesz, wskazujesz folder z plikami z płyty i grasz."
  match: ["android", ".apk"]
  steps:
    - title: "Zainstaluj aplikację"
      text: "Pobierz `wacki-android.apk` na telefon i otwórz. Android zapyta o zgodę na instalację z tego źródła, zezwól."
    - title: "Skopiuj pliki gry"
      text: "Wrzuć `Dane_*.dta` z oryginalnej płyty do dowolnego folderu na telefonie."
    - title: "Wskaż folder"
      text: "Przy pierwszym uruchomieniu gra zapyta, gdzie są pliki. Wskazujesz folder tylko raz. Pliki zostają tam, gdzie są, i nie zajmują miejsca drugi raz."
  controls:
    - { action: "Idź, weź, użyj", input: "dotknięcie ekranu" }
    - { action: "Precyzyjny kursor", input: "gałka i duży przycisk" }
    - { action: "Zmień bohatera", input: "mały przycisk" }
    - { action: "Pytanie o wyjście", input: "Wstecz" }
  problems:
    - title: "Nowa wersja nie chce się zainstalować"
      text: "Odinstaluj starą i zainstaluj jeszcze raz. UWAGA: to zwykle kasuje zapisy."
    - title: "Gra się nie uruchamia"
      text: "Opisz to w [zgłoszeniu](https://github.com/mszula/wacki/issues/new/choose): model telefonu, wersja Androida i wersja portu ze stopki ekranu tytułowego. Jeśli masz komputer pod ręką, dołącz też wynik `adb logcat -s wacki`."
---

Wymagania: Android 7.0 albo nowszy. Obraz jest zawsze w poziomie, a przyciski leżą
po bokach, więc niczego nie zasłaniają. Działa też w BlueStacks i podobnych.
