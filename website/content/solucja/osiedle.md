---
title: "Etap 1: osiedle"
linkTitle: "Osiedle"
weight: 10
description: "Solucja etapu 1 gry Wacki: osiedle. Jak naprawić malucha, uśpić robotnika, wejść na balkon po dętkę i wyłowić obudowę do ACME."
params:
  pagetitle: "Wacki, etap 1: osiedle. Solucja krok po kroku"
  theme: osiedle
  short: "Kioski, klatka i plac zabaw. Szukasz obudowy."
  part: 20
  goal: "Obudowa do ACME i naprawiony maluch."
  pin: { x: 48.7, y: 41.8 }
  says: { who: edek, text: "No i ja bym tu jeszcze czegoś poszukał." }
  pocket:
    - { item: 3, about: "Czerwony, składany. Masz go od początku gry." }
    - { item: 2, about: "Śliska. Banana już ktoś zjadł." }
    - { item: 19, about: "Zwykła gałąź, jeszcze z listkami." }
    - { item: 15, about: "Szara wełna. Trochę gryzie.", open: true }
    - { item: 14, about: "Żółty. Jeszcze nie zwiądł." }
    - { item: 8, about: "Z blond kitką, uśmiechnięta od ucha do ucha." }
    - { item: 16, about: "Drewniana, do bielizny." }
    - { item: 13, about: "Zielona i giętka." }
    - { item: 25, about: "Piwo z pianką. Nikt jeszcze nie upił." }
    - { item: 4, about: "Zwykła agrafka. Uwaga, kłuje." }
    - { item: 10, about: "Granatowa, bez powietrza." }
    - { item: 9, about: "Ciężka i brudzi ręce." }
  chapters:
    - id: rzeczy
      title: Zbierz rzeczy po drodze
      places:
        - where: Maluch
          steps:
            - { who: franc, do: "Kliknij skrzynkę z kwiatami na balkonie. Spadnie mu na głowę.", get: [14] }
            - { who: edek, do: "Kliknij malutki blok z numerem 78 na horyzoncie. Edek tam pójdzie i wróci z rurką.", get: [13] }
        - where: Kioski
          steps:
            - { who: edek, do: "Kliknij banana w śmietniku. Edek go zje i rzuci skórkę." }
            - { who: franc, do: "Podnieś skórkę.", get: [2] }
            - { who: franc, do: "Kliknij po kolei wszystkie trzy kufle. Franc zleje resztki do jednego.", get: [25], warn: "nie rób tego Edkiem. Wypije kufel i masz kontuzję." }
            - { who: franc, do: "Daj pełny kufel robotnikowi pod budką. Wypije i zaśnie.", use: [25] }
            - { who: dowolny, do: "Zabierz robotnikowi agrafkę z kurtki i sznurek z buta.", get: [4, 5] }
            - { who: kieszen, do: "Połącz agrafkę ze sznurkiem.", use: [4, 5], get: [6] }
            - { who: edek, do: "Daj kwiat kioskarce. Będzie patrzeć tylko na Edka.", use: [14] }
            - { who: franc, do: "Od razu kliknij lalkę, która wisi z boku kiosku.", get: [8], warn: "jeśli się spóźnisz, kwiat wróci na balkon przy maluchu i musisz go wziąć jeszcze raz." }
    - id: obudowa
      title: Wyłów obudowę do ACME
      places:
        - where: Plac zabaw
          steps:
            - { who: edek, do: "Odłam gałąź z krzaka.", get: [19] }
            - { who: franc, do: "Wyciągnij drut z tego samego krzaka.", get: [18] }
            - { who: franc, do: "Kliknij dziewczynkę w piaskownicy. Franc zacznie robić miny, a ona się do niego odwróci." }
            - { who: edek, do: "Od razu złów czerwoną rzecz z piaskownicy agrafką na sznurku.", use: [6], get: [20] }
            - { who: franc, do: "Dziewczynka płacze. Daj jej lalkę.", use: [8], warn: "zrób to, zanim wyjdziesz z placu. Inaczej spotkasz jej ojca: kontuzja i tracisz obudowę." }
    - id: detka
      title: Wejdź na balkon po dętkę
      places:
        - where: Klatka schodowa
          steps:
            - { who: franc, do: "Rzuć skórkę od banana pod deskorolkę. Chłopak się przewróci i pójdzie do domu, a deskorolka zostanie.", use: [2] }
            - { who: dowolny, do: "Podnieś cukierek.", get: [7] }
        - where: Maluch
          steps:
            - { who: edek, do: "Podaj gałąź baranowi na balkonie. Zacznie ją żuć.", use: [19] }
            - { who: franc, do: "Od razu kliknij barana. Franc wyciągnie z niego nitkę wełny.", get: [15] }
        - where: Klatka schodowa
          steps:
            - { who: franc, do: "Połóż motek na deskorolce.", use: [15] }
            - { who: edek, do: "Kliknij deskorolkę. Motek poleci do babci na balkonie, a ona zrobi skarpetę do samej ziemi." }
            - { who: franc, do: "Kliknij skarpetę. Franc wejdzie po niej na balkon.", get: [10, 16] }
    - id: kolo
      title: Zrób koło
      places:
        - where: Kioski
          steps:
            - { who: franc, do: "Włóż śpiącemu robotnikowi gumową rurkę do ust.", use: [13] }
            - { who: franc, do: "Załóż mu klamerkę na nos.", use: [16] }
            - { who: franc, do: "Załóż dętkę na koniec rurki. Robotnik chrapie i ją pompuje.", use: [10] }
            - { who: franc, do: "Kliknij napełnioną dętkę i ją zabierz.", get: [11] }
        - where: Plac zabaw
          steps:
            - { who: franc, do: "Rzuć cukierek chłopcu na huśtawce. Pobiegnie za nim.", use: [7] }
            - { who: dowolny, do: "Odetnij oponę scyzorykiem.", use: [3], get: [9] }
            - { who: kieszen, do: "Połącz dętkę z oponą.", use: [11, 9], get: [12] }
    - id: odjazd
      title: Odpal malucha i jedź
      places:
        - where: Maluch
          steps:
            - { who: edek, do: "Załóż koło w maluchu.", use: [12] }
            - { who: franc, do: "Użyj drutu na słupie. Franc spadnie, a przewody zostaną na dole.", use: [18] }
            - { who: edek, do: "Kliknij drzwi malucha. Edek wsiądzie, jeśli masz obudowę do ACME." }
            - { who: franc, do: "Podłącz akumulator drutem. Silnik zapali i ruszacie. Na mapie wybierz, dokąd dalej: kolejność jest dowolna.", use: [18] }
---
