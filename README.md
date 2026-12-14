# LiveSubs

**Napisy na żywo do angielskiej mowy** – z dźwięku komputera (np. filmu na
YouTube), z mikrofonu albo z pliku. Program okienkowy w C++23 dla Windows
(`livesubs-gui.exe`). Rozpoznawanie działa lokalnie, bez internetu, w dwóch przejściach: szybki model
strumieniowy NVIDIA FastConformer wypisuje słowa od razu, a dokładniejszy
Parakeet Ultra co ok. 1 s poprawia zdanie (biblioteka
[sherpa-onnx](https://github.com/k2-fsa/sherpa-onnx)). Napisy można pokazać nad
filmem i zapisać do pliku SRT, WebVTT albo tekstowego.

Projekt na zajęcia z **Programowania zaawansowanego w C++** (PZ C++).

![Okno LiveSubs w trakcie rozpoznawania](docs/okno-napisy.png)

## Uruchomienie bez kompilacji

Z zakładki **Releases**: pobierz `LiveSubs-0.2.0-win-x64.zip`, rozpakuj,
uruchom `pobierz_modele.bat` (raz, ok. 560 MB), potem `livesubs-gui.exe`.
Windows 10/11 x64, nic nie trzeba instalować.

## Budowanie

Potrzebne: Visual Studio 2022+ albo Build Tools z „Programowaniem aplikacji
klasycznych w C++” (MSVC, CMake, Ninja i vcpkg są w zestawie), Git, internet.

```powershell
git clone https://github.com/perakhod/projekt_PZ_C.git
cd projekt_PZ_C
.\build.bat
```

(W PowerShell plik z bieżącego folderu uruchamia się z `.\` na początku; w
wierszu poleceń cmd wystarczy `build.bat`.)

`build.bat` pobiera biblioteki (CMake, vcpkg), kompiluje, za pierwszym razem
pobiera modele i uruchamia testy. Program: `build\release\livesubs-gui.exe`.
`package.bat` tworzy gotową paczkę w `dist\`.

| Biblioteka | Wersja | Licencja | Do czego |
|---|---|---|---|
| **sherpa-onnx** (C API) + ONNX Runtime | 2.0.3 | Apache-2.0 / MIT | samo rozpoznawanie mowy: uruchamia oba modele (szybki FastConformer i dokładny Parakeet) |
| **miniaudio** | 0.11.26 | public domain / MIT-0 | dźwięk: to, co gra komputer (film), mikrofon, pliki WAV / MP3 / FLAC; zamiana na 16 kHz mono dla modelu |
| **Boost.Lockfree** | 1.88 | BSL-1.0 | kolejka bez blokad: dźwięk z karty dźwiękowej trafia do rozpoznawania bez przerw |
| **Dear ImGui** | 1.92.9b | MIT | okno programu: przyciski, przełączniki, tekst |
| **Catch2** | 3.8.1 | BSL-1.0 | testy |

Modele (NVIDIA FastConformer, Parakeet Ultra) to nie biblioteki, tylko pliki
danych; pobiera je `build.bat` (albo `pobierz_modele.bat` w gotowej paczce).

## Użycie

1. **Skąd jest dźwięk?** – dźwięk komputera (np. film w przeglądarce), mikrofon
   albo plik audio (WAV / MP3 / FLAC).
2. **Gdzie pokazać napisy?** – „Nad filmem”: napisy na wierzchu wszystkich
   okien, także na pełnym ekranie. Tekst zawsze widać też w oknie programu.
3. **Dokładnie czy szybko?** – „Najdokładniej” (dwa modele) albo
   „Najszybciej” (tylko model strumieniowy: mniej pracy procesora, więcej błędów).
4. **Rozpocznij** / **Zatrzymaj**.

Plik audio jest rozpoznawany najszybciej, jak się da. Potem **Odtwórz z
napisami** odtwarza go na głośnikach, a napisy (nad filmem i w oknie, z
wyróżnionym bieżącym zdaniem) pojawiają się dokładnie razem ze słowami –
już poprawione przez dokładny model. Pauza, stop i suwak do przewijania.

Gotowy tekst: **Zapisz** (Ctrl+S) jako SRT, WebVTT albo TXT, **Kopiuj** do
schowka. „Ustawienia zaawansowane”: urządzenie dźwięku, model strumieniowy
(480 ms albo szybszy 80 ms – słowa ok. 0,3 s wcześniej), pauza kończąca
zdanie, wątki procesora, wielkość i liczba wierszy napisów. Pomoc w programie:
**F1**; licencje bibliotek i modeli: „O programie”. Plik audio podany przy
uruchomieniu (np. upuszczony na ikonę programu) jest od razu rozpoznawany.

## Porównanie modeli

W programie są trzy szybkie modele strumieniowe do wyboru („Ustawienia
zaawansowane”), które wypisują słowa od razu, i jeden dokładny model,
Parakeet Ultra, który poprawia ich tekst („Najdokładniej”). Każde ustawienie
przeszło przez sześć publicznych zbiorów angielskiej mowy z ręczną
transkrypcją (audiobooki, Parlament Europejski, zebrania, telekonferencje,
różne nagrania; 3,3 h, 30 454 słowa).

| Model | Słowo na ekranie po | Procesor w czasie filmu | Błędne słowa |
|---|---|---|---|
| FastConformer 480 ms | 0,9 s | 18 % | 17,8 % |
| FastConformer 80 ms | 0,6 s | 53 % | 16,6 % |
| Zipformer | 0,8 s | 25 % | 30,0 % |
| **FastConformer 480 ms + Parakeet Ultra (domyślnie)** | **0,9 s, poprawione do 1 s później** | **62 %** | **10,6 %** |

* **Słowo na ekranie po** – ile sekund od początku wypowiedzianego słowa do
  chwili, gdy widać je w napisach (mediana).
* **Procesor w czasie filmu** – jaką część jednego rdzenia zajmuje program,
  gdy napisy idą na żywo (Ryzen 5 7600X ma 12 wątków, więc 62 % jednego
  rdzenia to ok. 5 % całego procesora).
* **Błędne słowa** – odsetek słów rozpoznanych źle, pominiętych albo
  dodanych (WER, średnio na sześciu zbiorach).

Domyślnie: FastConformer 480 ms + Parakeet Ultra – prawie o połowę mniej
błędów przy tej samej szybkości napisów. Zipformer jest do wyboru, ale na
swobodnej rozmowie myli się dwa razy częściej. Sprawdzone i odrzucone także: karta
graficzna (DirectML; na żywo bez widocznej różnicy, a wymagała własnej
kompilacji sherpa-onnx) i strumieniowy Parakeet Unified (wolniejszy niż czas
rzeczywisty). Szczegóły i wyniki dla każdego zbioru:
[eval/results/README.md](eval/results/README.md), skrypt
`eval/asr_benchmark.py` (pomiary wykonano wersją z tagiem v0.2.0, która miała
jeszcze program konsolowy, przez który skrypt podaje nagrania).

## Architektura

Kod w `src/` jest podzielony na moduły według przeznaczenia:

| Moduł | Co robi | Korzysta z |
|---|---|---|
| `audio/` | dźwięk komputera, mikrofon albo plik → próbki 16 kHz mono; kolejka bez blokad (Boost.Lockfree); wzmocnienie cichego dźwięku; odtwarzanie pliku | `subtitles/` |
| `recognition/` | modele mowy (sherpa-onnx), drugie przejście Parakeet, pętla źródło → rozpoznawanie → odbiorcy | `audio/`, `subtitles/` |
| `subtitles/` | słowa z czasem, bloki napisów, zapis SRT / VTT / TXT, kod czasu, obróbka tekstu | – |
| `overlay/` | napisy nad filmem: układ roll-up z karaoke, przezroczyste okno Direct2D | `subtitles/` |
| `gui/` | okno programu (Dear ImGui), sesja rozpoznawania, ustawienia, zapis i kopiowanie tekstu | wszystkie powyższe |

Zależności idą w jedną stronę: `subtitles/` niczego nie potrzebuje, `gui/`
spina całość. Testy (`tests/`) sprawdzają moduły osobno, z atrapami modeli.

Program działa w czterech wątkach:

```
 wątek audio            wątek rozpoznawania                          wątek okna
 dźwięk komputera  ──►  kolejka ──► FastConformer ──► słowa od razu ──► okno programu
 / mikrofon             (Lockfree)       │                         └──► wątek napisów nad filmem
                                         └──► Parakeet Ultra: to samo zdanie jeszcze raz (poprawka)
```

Drugie przejście (`recognition/two_pass.hpp`): co ok. 0,9 s dźwięku Parakeet
słucha zdania od początku do „teraz” i zastępuje jego tekst; najnowsze słowa
dopisuje model strumieniowy. Po pauzie całe zdanie (z przerwą przed nim, więc
wracają też krótkie „yeah”, „okay”) jest rozpoznane jeszcze raz.

## Zagadnienia zaawansowanego C++

| Zagadnienie | Co robi w programie i po co | Gdzie |
|---|---|---|
| **Koncepty** | Główna pętla programu działa z dowolnym źródłem dźwięku (plik, mikrofon, dźwięk komputera), z jednym albo dwoma przejściami rozpoznawania i z dowolnym odbiorcą tekstu (okno, napisy nad filmem). Koncepty opisują, co każdy z nich musi umieć, a kompilator to sprawdza. Dzięki temu w testach zamiast prawdziwego modelu działa prosta atrapa. | `recognition/pipeline.hpp`, `recognition/two_pass.hpp`, `audio/audio.hpp`, `subtitles/subtitles.hpp` |
| **std::expected** | Gdy coś się nie uda (brak pliku, modelu, urządzenia, nieznany format napisów), funkcja zwraca zrozumiały komunikat zamiast rzucać wyjątek; okno pokazuje go użytkownikowi. | `audio/audio.hpp`, `recognition/recognizer.hpp`, `subtitles/subtitles.hpp` |
| **std::variant** | Wartość, która jest jedną z kilku rzeczy: źródło to dźwięk komputera, mikrofon *albo* plik; zdarzenie to zdanie w trakcie *albo* zakończone; format to SRT, VTT *albo* tekst. `std::visit` obsługuje każdą możliwość, a kompilator pilnuje, żeby żadnej nie pominąć. | `audio/audio.hpp`, `recognition/recognizer.hpp`, `subtitles/subtitles.hpp` |
| **Zakresy (ranges)** | Tekst z modelu dzielony na słowa jednym łańcuchem operacji; napisy nad filmem porównują stary i nowy tekst, żeby nie przerysowywać słów, które już stoją. | `subtitles/text.cpp`, `overlay/captions.cpp` |


## Testy

22 testy (Catch2) w `tests/`, po kilka na każdą część programu:

* **czas i tekst** – literał `_tc` sprawdzany przy kompilacji, formatowanie czasu, podział na słowa, wielkie litery;
* **napisy** – słowa z tokenów modelu, długość bloków, zapis SRT / WebVTT / TXT, słowa zgrane z odtwarzaniem pliku;
* **kolejka dźwięku** – kolejność próbek, dwa wątki naraz;
* **wzmocnienie dźwięku komputera** – cicha mowa podniesiona, głośna bez zmian, bez przesterowania po ciszy;
* **RAII** – uchwyt z biblioteki C zwolniony dokładnie raz;
* **napisy nad filmem** – słowa nie przeskakują, pełny wiersz odjeżdża w górę;
* **pętla programu i drugie przejście** – z atrapami modeli: tekst trafia do wszystkich odbiorców, zatrzymanie domyka zdanie, drugi model poprawia zdanie (także na żywo);
* **prawdziwy model** na nagraniu z jego archiwum.

```powershell
.\test.bat
```

Każdy test osobno, z wynikiem (Passed / Failed). Testy buduje `build.bat`.

## Ograniczenia

* tylko angielski i tylko Windows;
* najnowsze słowa (i tryb „Najszybciej”) bez interpunkcji;
* tekst zdania w trakcie może się jeszcze zmienić przy poprawce.

## Wykorzystanie AI

Asystent programistyczny **Claude Code** (Anthropic) był używany częściowo
przy pisaniu kodu oraz do przygotowania testów i interfejsu okienkowego.
Autor określił zakres i wymagania, przejrzał i uruchomił kod, a wyniki testów
sprawdził na własnym komputerze.
