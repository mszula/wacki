---
title: "Etap 2: USA"
linkTitle: "USA"
weight: 20
description: "Solucja etapu 2 gry Wacki: baza wojskowa w USA. Jak przejść obok wartownika, zdobyć przepustki, kod do komory i atomową baterię."
params:
  pagetitle: "Wacki, etap 2: USA. Solucja krok po kroku"
  theme: usa
  short: "Baza wojskowa na pustyni. Szukasz atomowej baterii."
  part: 30
  goal: "Atomowa bateria i plecak odrzutowy."
  pin: { x: 26, y: 42.7 }
  says: { who: franc, text: "Mm-mm, ja stąd nie idę. Muszę jeszcze coś wziąć." }
  pocket:
    - { item: 34, about: "Ktoś już ją żuł. Fuj." }
    - { item: 33, about: "Pognieciony. Gumy w środku nie ma." }
    - { item: 26, about: "Zielony, z czterema dziurkami." }
    - { item: 108, about: "Metalowa. Czymś się nią kręci, tylko czym?" }
    - { item: 38, about: "Zwykły kamień, mieści się w dłoni." }
    - { item: 37, about: "Zielony. Z daleka wygląda jak trąbka." }
    - { item: 27, about: "Blaszane, puste." }
    - { item: 36, about: "Lepiej na nią nie nadepnąć." }
    - { item: 44, about: "Z czyimś zdjęciem. Na pewno nie Twoim." }
    - { item: 29, about: "Wygląda jak kubek, a waży swoje." }
    - { item: 31, about: "Pomarańczowa. Pstrykasz i nic." }
    - { item: 40, about: "Ma pasy i dyszę. Instrukcji brak.", open: true }
  chapters:
    - id: brama
      title: Zrób sobie zdjęcia
      places:
        - where: Kabina foto
          steps:
            - { who: dowolny, do: "Podnieś zżutą gumę spod kabiny.", get: [34] }
            - { who: edek, do: "Kliknij kosz dwa razy. Za każdym razem Edek coś z niego wyciągnie.", get: [33, 31] }
            - { who: kieszen, do: "Zawiń zżutą gumę w papierek. Będzie jak nowa.", use: [34, 33], get: [35] }
        - where: Brama
          steps:
            - { who: franc, do: "Daj gumę wartownikowi. Zajmie się żuciem, a Franc weźmie mu guzik.", use: [35], get: [26] }
            - { who: franc, do: "Zabierz korbę spod bramy.", get: [108] }
        - where: Kabina foto
          steps:
            - { who: obaj, do: "Kliknij kabinę. Usiądą w niej obaj." }
            - { who: franc, do: "Wrzuć guzik do otworu na monety.", use: [26], get: [41, 42] }
    - id: przepustka
      title: Zdobądź pierwszą przepustkę i lejek
      places:
        - where: Podwórze
          steps:
            - { who: dowolny, do: "Weź wiadro.", get: [27] }
            - { who: dowolny, do: "Podważ scyzorykiem luźny kamień w stopniu.", use: [3], get: [38] }
        - where: Zaplecze laboratorium
          steps:
            - { who: edek, do: "Rzuć kamieniem w przepustkę, która wisi w oknie. Spadnie na ziemię.", use: [38] }
            - { who: dowolny, do: "Podnieś przepustkę i kamień.", get: [44, 38] }
            - { who: edek, do: "Rzuć kamieniem w antenę satelitarną i podnieś lejek, który z niej spadnie.", use: [38], get: [37] }
    - id: prad
      title: Włącz prąd w magazynie
      places:
        - where: Magazyn
          steps:
            - { who: edek, do: "Włóż korbę do agregatu.", use: [108] }
        - where: Stacja paliw
          steps:
            - { who: franc, do: "Nalej benzyny do wiadra z dystrybutora „GAS”, tego z czerwonym wężem.", use: [27], get: [28] }
            - { who: kieszen, do: "Napełnij zapalniczkę z wiadra. Benzyny w wiadrze nie ubędzie.", use: [31, 28], get: [32], warn: "nie używaj zapalniczki przy dystrybutorach. Stacja wybuchnie: kontuzja." }
        - where: Magazyn
          steps:
            - { who: franc, do: "Przyłóż lejek do wlewu agregatu. Franc będzie go trzymał.", use: [37] }
            - { who: edek, do: "Wlej benzynę do lejka.", use: [28] }
            - { who: franc, do: "Kliknij korbę trzy razy. Za trzecim razem zapali się światło." }
            - { who: edek, do: "Zdejmij z półek plecak odrzutowy i minę.", get: [40, 36] }
            - { who: dowolny, do: "Przyłóż przepustkę do iskrzącego miejsca. Rozmagnesuje się i właśnie taka jest potrzebna.", use: [44], get: [54] }
        - where: Stacja paliw
          steps:
            - { who: franc, do: "Zatankuj plecak z dystrybutora „GAZ”, tego z niebieskim wężem.", use: [40] }
    - id: laboratorium
      title: Wejdź do laboratorium
      places:
        - where: Zaplecze laboratorium
          steps:
            - { who: franc, do: "Połóż minę na trasie naukowca. Naukowiec wyleci w powietrze, a Ty podnieś jego przepustkę.", use: [36], get: [45] }
            - { who: kieszen, do: "Odklej scyzorykiem zdjęcie z rozmagnesowanej przepustki.", use: [3, 54], get: [48] }
            - { who: kieszen, do: "Wklej w nią zdjęcie Franca.", use: [48, 42], get: [53] }
            - { who: kieszen, do: "Odklej zdjęcie z drugiej przepustki.", use: [3, 45], get: [47] }
            - { who: kieszen, do: "Wklej w nią zdjęcie Edka.", use: [47, 41], get: [50] }
        - where: Podwórze
          steps:
            - { who: obaj, do: "Wejdźcie do domu z napisem „NUCLEAR LAB”. Wpuszczą Was, jeśli macie obie przepustki ze swoimi zdjęciami." }
        - where: Korytarz laboratorium
          steps:
            - { who: edek, do: "Kliknij recepcjonistkę. Edek ją zagada." }
            - { who: franc, do: "Od razu weź z biurka kubek z ołówkami. To ołowiany pojemnik.", get: [29], warn: "najpierw Edek, potem Franc. Inaczej recepcjonistka wyciągnie rewolwer." }
            - { who: edek, do: "Wejdź do „WOMEN”. Edek przeczyta na ścianie kod: 2587. Bez tego terminal nie zadziała." }
            - { who: franc, do: "Otwórz okrągłe stalowe drzwi rozmagnesowaną przepustką i wejdźcie do środka.", use: [53] }
    - id: bateria
      title: Zrób atomową baterię
      note: "Tu liczy się kolejność. Na początku obie dźwignie są do góry. Po każdym kliknięciu poczekaj, aż chwytak się zatrzyma. Pomyłka to wybuch i kontuzja: ustaw wtedy obie dźwignie do góry i zacznij ten rozdział od nowa."
      places:
        - where: Komora atomowa
          steps:
            - { who: edek, do: "Włóż ołowiany pojemnik do lewego otworu z przodu maszyny.", use: [29] }
            - { who: edek, do: "Kliknij lewą dźwignię trzy razy: poziomo, w dół, poziomo. Chwytak złapie pojemnik i go podniesie." }
            - { who: franc, do: "Kliknij niebieski terminal obok maszyny. Franc sam wpisze kod i pojawi się atom." }
            - { who: franc, do: "Kliknij prawą dźwignię dwa razy: poziomo, w dół. Drugi chwytak wrzuci atom do pojemnika." }
            - { who: edek, do: "Kliknij lewą dźwignię trzy razy: do góry, poziomo, w dół." }
            - { who: edek, do: "Kliknij pustą ręką otwór, w którym jest pojemnik. Bateria gotowa.", get: [30] }
    - id: odlot
      title: Odlećcie plecakiem
      places:
        - where: Podwórze
          steps:
            - { who: franc, do: "Załóż plecak Edkowi.", use: [40] }
            - { who: franc, do: "Kliknij Edka. Franc przypnie się do niego." }
            - { who: franc, do: "Od razu odpal plecak zapalniczką z gazem.", use: [32], warn: "bez atomowej baterii nie polecicie." }
---
