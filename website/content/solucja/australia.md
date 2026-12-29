---
title: "Etap 4: Australia"
linkTitle: "Australia"
weight: 40
description: "Solucja etapu 4 gry Wacki: Australia. Jak przejść obok rekina, uwarzyć napój powiększający, wyłowić metalową małżę i odlecieć w kotle."
params:
  pagetitle: "Wacki, etap 4: Australia. Solucja krok po kroku"
  theme: australia
  short: "Plaża, rybak i kram. Szukasz metalowej małży."
  part: 115
  goal: "Metalowa małża i kocioł, którym odlecicie."
  pin: { x: 70.6, y: 57.9 }
  says: { who: franc, text: "Jeszcze chyba nie wszystko tu zrobiliśmy, człowieku." }
  pocket:
    - { item: 110, about: "Śpi i nic go nie budzi." }
    - { item: 109, about: "Duże, w plamki. Lepiej nie wąchać." }
    - { item: 112, about: "Kolejny kamień." }
    - { item: 114, about: "Ostry na brzegach, uważaj na palce." }
    - { item: 122, about: "Stalowy, ciężki." }
    - { item: 139, about: "Pożółkła, zapisana od góry do dołu." }
    - { item: 137, about: "Tekturowe, trochę rozdarte. Etykiety brak." }
    - { item: 117, about: "Gliniane, z uchem." }
    - { item: 141, about: "Błyszczy. Na środku ma jedynkę." }
    - { item: 131, about: "Głowa, ogon i same ości." }
    - { item: 136, about: "Pomarańczowa, w ciemnych okularach. Serio.", open: true }
    - { item: 133, about: "Sąsiedzi by się nie ucieszyli." }
  chapters:
    - id: rekin
      title: Przejdź na drugi brzeg
      places:
        - where: Lądowisko
          steps:
            - { who: dowolny, do: "Podnieś robala spod drzewa i śpiącego zwierzaka.", get: [111, 110] }
            - { who: dowolny, do: "Połóż zwierzaka pod gniazdem.", use: [110], warn: "bez niego jajo się rozbije: kontuzja." }
            - { who: franc, do: "Kliknij lianę trzy razy. Jajo spadnie na zwierzaka i będzie całe." }
            - { who: edek, do: "Weź jajo.", get: [109] }
        - where: Lewy brzeg
          steps:
            - { who: dowolny, do: "Podnieś kamień.", get: [112] }
            - { who: edek, do: "Przywiąż kamień do środkowej liany.", use: [112], warn: "tylko do środkowej. Z bocznych kamień wróci i Was uderzy: kontuzja." }
            - { who: franc, do: "Kliknij środkową lianę. Zaczepi się o drugi brzeg." }
            - { who: obaj, do: "Przejdźcie po lianie. Franc sam rzuci rekinowi śmierdzące jajo i rekin już nie wróci.", use: [109] }
    - id: napoj
      title: Uwarz napój powiększający
      places:
        - where: Wioska
          steps:
            - { who: dowolny, do: "Zbierz kawałek lusterka, drugiego robala i nadpalone polano.", get: [114, 113, 116] }
        - where: Chata
          steps:
            - { who: franc, do: "Zbierz naczynie, klucz, miech i tekturowe pudełko z proszkiem.", get: [117, 122, 120, 137], warn: "nie bierz niebieskiej skrzynki. Po niej kocioł wybucha." }
            - { who: franc, do: "Odkręć kran kluczem.", use: [122] }
            - { who: franc, do: "Napełnij naczynie wodą z kranu.", use: [117], get: [118] }
            - { who: edek, do: "Zaświeć lusterkiem na pająka w oknie. Spali się i zostawi pajęczynę.", use: [114] }
            - { who: edek, do: "Weź pajęczynę.", get: [123] }
            - { who: franc, do: "Wrzuć do kotła te sześć rzeczy. Kolejność jest dowolna.", use: [111, 113, 118, 116, 123, 137], warn: "jeśli jednej zabraknie, kocioł wybuchnie: kontuzja." }
            - { who: franc, do: "Podgrzej kocioł lusterkiem.", use: [114] }
            - { who: franc, do: "Nabierz napoju pustym naczyniem. Wystarczy na wszystko.", use: [117], get: [119] }
    - id: przystan
      title: Zdobądź wędkę
      places:
        - where: Wioska
          steps:
            - { who: edek, do: "Dmuchnij miechem w czaszkę nad drzwiami. Wypadnie z niej moneta.", use: [120], get: [141] }
            - { who: franc, do: "Zapłać strażnikowi przy tabliczce „KASA”. Wpuści Was do kramu.", use: [141] }
        - where: Kram
          steps:
            - { who: dowolny, do: "Weź gałąź. Reszty na razie nie ruszaj, bo sprzedawczyni bije.", get: [132] }
        - where: Przystań
          steps:
            - { who: franc, do: "Włóż gałąź do wiadra. Złapie się jej krab.", use: [132], get: [135] }
            - { who: edek, do: "Uszczypnij rybaka krabem. Wskoczy do wody i odpłynie.", use: [135] }
            - { who: franc, do: "Weź wędkę, którą zostawił.", get: [124] }
            - { who: franc, do: "Kliknij korbę dźwigu. Dostaniesz szkielet ryby, a dźwig zacznie iskrzyć.", get: [131] }
    - id: magnes
      title: Zrób wielki magnes i petardy
      places:
        - where: Kram
          steps:
            - { who: edek, do: "Owiń sprzedawczynię żyłką z wędki.", use: [124], get: [125] }
            - { who: franc, do: "Teraz możesz brać. Weź podkowę i żyłkę.", get: [127, 140] }
            - { who: edek, do: "Rozetnij skrzynię szkieletem ryby i zabierz petardy.", use: [131], get: [133] }
            - { who: kieszen, do: "Załóż nową żyłkę na wędkę.", use: [125, 140], get: [124] }
            - { who: kieszen, do: "Powiększ podkowę napojem.", use: [119, 127], get: [128] }
            - { who: kieszen, do: "Powiększ petardy napojem.", use: [119, 133], get: [134] }
        - where: Przystań
          steps:
            - { who: edek, do: "Przyłóż wielką podkowę do iskrzącego dźwigu. Zrobi się z niej magnes.", use: [128], get: [130] }
    - id: malza
      title: Wyłów małżę
      places:
        - where: Lewy brzeg
          steps:
            - { who: franc, do: "Najpierw złów rybę zwykłą wędką.", use: [124], get: [136] }
            - { who: kieszen, do: "Załóż magnes na wędkę.", use: [124, 130], get: [126] }
            - { who: franc, do: "Wyłów wędką z magnesem to, co błyszczy w wodzie.", use: [126], get: [115] }
    - id: kociol
      title: Odlećcie w kotle
      places:
        - where: Wioska
          steps:
            - { who: franc, do: "Połóż rybę przed chatą.", use: [136] }
            - { who: dowolny, do: "Kliknij tancerzy przy kotle. Poślizgną się na rybie, a Wy uciekniecie do kramu.", warn: "bez ryby Was złapią: kontuzja." }
            - { who: franc, do: "Wróćcie do wioski. Włóż wielkie petardy pod kocioł.", use: [134] }
            - { who: edek, do: "Podpal lont lusterkiem.", use: [114] }
            - { who: dowolny, do: "Od razu kliknij kocioł. Wskoczycie do środka i odlecicie.", warn: "jeśli się spóźnisz, kocioł odleci bez Was: kontuzja." }
---
