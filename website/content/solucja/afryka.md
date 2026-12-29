---
title: "Etap 3: Afryka"
linkTitle: "Afryka"
weight: 30
description: "Solucja etapu 3 gry Wacki: kopalnia diamentów w Afryce. Jak uśpić strażnika, wysadzić szczeliny, oszlifować diamenty i ruszyć osła."
params:
  pagetitle: "Wacki, etap 3: Afryka. Solucja krok po kroku"
  theme: afryka
  short: "Kopalnia. Szukasz zaokrąglonych diamentów."
  part: 82
  goal: "Zaokrąglone diamenty i obudzony osioł."
  pin: { x: 51.3, y: 54.6, below: true }
  says: { who: edek, text: "Spoko, spoko! Zabrałeś stąd już wszystko?" }
  pocket:
    - { item: 84, about: "Na osiedlu takie nie rosną." }
    - { item: 63, about: "Suchy i długi." }
    - { item: 77, about: "Szara i mocna." }
    - { item: 59, about: "Długi i poplątany." }
    - { item: 66, about: "Trzymaj z dala od ognia." }
    - { item: 72, about: "Niebieski i bardzo duży." }
    - { item: 89, about: "Skąd się tu wzięła, nikt nie wie.", open: true }
    - { item: 81, about: "Grube, czarno-pomarańczowe." }
    - { item: 90, about: "Zwykły szklany słoik, pusty." }
    - { item: 79, about: "Czarna torebka. Grzechocze." }
    - { item: 56, about: "Zielona. Też nie działa." }
    - { item: 83, about: "Czerwone kable z urwanymi końcówkami." }
  chapters:
    - id: warsztat
      title: Otwórz warsztat i zbierz rzeczy
      places:
        - where: Przed warsztatem
          steps:
            - { who: franc, do: "Wyłam scyzorykiem kłódkę w drzwiach warsztatu.", use: [3] }
            - { who: edek, do: "Kliknij drzwi. Edek je wykopie." }
            - { who: edek, do: "Zetnij scyzorykiem kij z suchego krzaka.", use: [3], get: [63] }
            - { who: dowolny, do: "Odetnij scyzorykiem zerwany kabel przy zielonej skrzynce.", use: [3], get: [83] }
        - where: Warsztat
          steps:
            - { who: franc, do: "Zbierz trzy słoiki, torebkę z nasionami z dolnej półki, rękawice, taśmę i głowę Lenina.", get: [90, 91, 92, 79, 81, 77, 89], warn: "torebki są trzy. Z dwóch pozostałych rosną marchewki, które gryzą: kontuzja." }
    - id: straznik
      title: Uśpij i zwiąż strażnika
      places:
        - where: Wejście do kopalni
          steps:
            - { who: edek, do: "Zerwij kolorową roślinę z trawy.", get: [84], warn: "nie wchodź jeszcze do kopalni. Dopóki strażnik nie jest związany, trafisz na policję: kontuzja." }
        - where: Wartownia
          steps:
            - { who: edek, do: "Połóż roślinę przed strażnikiem.", use: [84] }
            - { who: edek, do: "Kliknij twarz Franca na panelu, żeby zdjąć mu okulary. Potem użyj ich na roślinie. Dym uśpi strażnika.", use: [62] }
            - { who: dowolny, do: "Zabierz strażnikowi pustą zapalniczkę.", get: [56] }
            - { who: edek, do: "Sklej strażnikowi ręce taśmą.", use: [77] }
            - { who: franc, do: "Wyciągnij mu sznurek z koszuli.", get: [59] }
    - id: dynamit
      title: Przygotuj dynamit i prąd
      places:
        - where: Wartownia
          steps:
            - { who: edek, do: "Kliknij dwa razy ścianę magazynu „STORE”. Najpierw zrobi się dziura, potem Edek wyciągnie dynamit.", get: [66] }
            - { who: kieszen, do: "Potnij sznurek scyzorykiem.", use: [3, 59], get: [61, 60] }
            - { who: kieszen, do: "Połącz lonty z dynamitem. Ładunek wystarczy na cztery wybuchy.", use: [61, 66], get: [67] }
            - { who: kieszen, do: "Przywiąż resztę sznurka do kija.", use: [63, 60], get: [64] }
        - where: Bateria słoneczna
          steps:
            - { who: edek, do: "Napraw przecięty kabel przy skrzynce ze słońcem.", use: [83] }
        - where: Przed warsztatem
          steps:
            - { who: franc, do: "Otwórz zieloną skrzynkę ręką, a potem włącz w niej prąd scyzorykiem.", use: [3], warn: "najpierw kabel, potem prąd. Odwrotnie Edka porazi: kontuzja." }
        - where: Warsztat
          steps:
            - { who: edek, do: "Napełnij zapalniczkę przy beczce „GAS”.", use: [56], get: [57] }
    - id: diamenty
      title: Wydobądź diamenty
      places:
        - where: Kopalnia
          steps:
            - { who: franc, do: "Klikaj słoikiem kapiącą wodę, aż się napełni. Potrzebne są cztery krople. Napełnij tak dwa słoiki, trzeci zostaw pusty.", use: [91, 92], get: [103, 107], warn: "nie rób tego Edkiem, bo wypije wodę." }
            - { who: franc, do: "Włóż ładunek w szczelinę w skale.", use: [67], warn: "nie dawaj ładunku Edkowi. Wybuchnie mu w rękach: kontuzja." }
            - { who: edek, do: "Podpal lont i od razu wyjdźcie obaj z kopalni.", use: [57] }
            - { who: dowolny, do: "Po wybuchu wróć i zbierz zwykłe diamenty i błękitny diament.", get: [68, 72] }
            - { who: obaj, do: "Powtórzcie trzy ostatnie kroki przy pozostałych szczelinach, po jednej naraz. Na koniec macie cztery porcje zwykłych diamentów i pięć błękitnych.", warn: "ładunek w prawej szczelinie nie wybucha od razu. Nie wchodź sprawdzać, tylko przejdź na wartownię i wróć." }
    - id: szlif
      title: Oszlifuj diamenty
      places:
        - where: Warsztat
          steps:
            - { who: franc, do: "Połóż na prasie wszystkie cztery porcje zwykłych diamentów.", use: [68] }
            - { who: franc, do: "Kliknij dźwignię prasy dwa razy: w dół i w górę. Zostanie pył." }
            - { who: franc, do: "Postaw za prasą pusty słoik.", use: [90] }
            - { who: edek, do: "Kliknij pył. Edek zdmuchnie go do słoika.", warn: "bez słoika Edek wciągnie pył nosem: kontuzja." }
            - { who: franc, do: "Zabierz słoik.", get: [93] }
            - { who: franc, do: "Otwórz klapę szlifierki scyzorykiem.", use: [3] }
            - { who: franc, do: "Włóż do środka wszystkie pięć błękitnych diamentów i wsyp pył ze słoika.", use: [72, 93] }
            - { who: franc, do: "Kliknij klapę ręką, a potem dobij ją głową Lenina.", use: [89] }
            - { who: franc, do: "Kliknij dźwignię szlifierki i poczekaj, aż maszyna skończy." }
            - { who: franc, do: "Otwórz klapę scyzorykiem.", use: [3] }
            - { who: franc, do: "Wyjmij diamenty w rękawicach.", use: [81], get: [82], warn: "nie gołą ręką, bo parzą: kontuzja." }
    - id: osiol
      title: Obudź osła i jedź
      places:
        - where: Przed warsztatem
          steps:
            - { who: franc, do: "Posiej nasiona na grządce.", use: [79] }
            - { who: franc, do: "Podlej grządkę wodą z pierwszego słoika.", use: [103] }
            - { who: edek, do: "Zdejmij Francowi okulary na panelu i użyj ich na grządce. Marchewka od razu urośnie.", use: [62] }
            - { who: edek, do: "Wyrwij marchewkę.", get: [58] }
            - { who: kieszen, do: "Przywiąż marchewkę do kija ze sznurkiem.", use: [58, 64], get: [65] }
        - where: Bateria słoneczna
          steps:
            - { who: dowolny, do: "Kliknij śpiącego osła. Obaj na niego wsiądą." }
            - { who: franc, do: "Wylej na osła wodę z drugiego słoika. Słoik musi być pełny.", use: [107] }
            - { who: edek, do: "Podstaw osłu marchewkę na kiju. Osioł ruszy i macie ten etap z głowy.", use: [65], warn: "bez zaokrąglonych diamentów osioł Was zrzuci." }
---
