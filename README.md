# LiveSubs

**Napisy na żywo do angielskiej mowy** – z dźwięku komputera (np. filmu na
YouTube), z mikrofonu albo z pliku. Program w C++23 dla Windows, w wersji
**okienkowej** (`livesubs-gui.exe`) i **konsolowej** (`livesubs.exe`).
Rozpoznawanie działa lokalnie, bez internetu, w dwóch przejściach: szybki model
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
pobiera modele i uruchamia testy. Programy: `build\release\livesubs-gui.exe` i
`build\release\livesubs.exe`. `package.bat` tworzy gotową paczkę w `dist\`.

| Biblioteka | Wersja | Licencja | Do czego |
|---|---|---|---|
| **sherpa-onnx** (C API) + ONNX Runtime | 2.0.3 | Apache-2.0 / MIT | samo rozpoznawanie mowy: uruchamia oba modele (szybki FastConformer i dokładny Parakeet) |
| **miniaudio** | 0.11.26 | public domain / MIT-0 | dźwięk: to, co gra komputer (film), mikrofon, pliki WAV / MP3 / FLAC; zamiana na 16 kHz mono dla modelu |
| **Boost.Program_options** | 1.88 | BSL-1.0 | opcje wiersza poleceń i pomoc `-h` |
| **Boost.Lockfree** | 1.88 | BSL-1.0 | kolejka bez blokad: dźwięk z karty dźwiękowej trafia do rozpoznawania bez przerw |
| **Dear ImGui** | 1.92.9b | MIT | okno programu: przyciski, przełączniki, tekst |
| **Catch2** | 3.8.1 | BSL-1.0 | testy |

Modele (NVIDIA FastConformer, Parakeet Ultra) to nie biblioteki, tylko pliki
danych; pobiera je `build.bat` (albo `pobierz_modele.bat` w gotowej paczce).

## Użycie

Wersja okienkowa: wybierz, skąd jest dźwięk, czy pokazywać napisy nad
filmem i „Najdokładniej” albo „Najszybciej”, potem **Rozpocznij**. Pomoc: F1.

Wersja konsolowa (`livesubs -h` – wszystkie opcje):

| Polecenie | Co robi |
|---|---|
| `livesubs` | napisy do dźwięku komputera (np. film w przeglądarce) |
| `livesubs --overlay` | napisy nad filmem, na wierzchu wszystkich okien |
| `livesubs -o film.srt` | zapis napisów do pliku (SRT, VTT, TXT – z rozszerzenia) |
| `livesubs --source mic` | mowa z mikrofonu |
| `livesubs -i wyklad.mp3 -o wyklad.vtt` | plik audio → napisy |
| `livesubs -L`, `--device N` | lista urządzeń, wybór urządzenia |
| `livesubs --fast` | szybszy model strumieniowy (słowa ok. 0,3 s wcześniej) |
| `livesubs --no-refine` | bez drugiego przejścia: mniej pracy procesora, więcej błędów |

## Porównanie modeli

Każda konfiguracja przeszła przez sześć publicznych zbiorów angielskiej mowy z
ręczną transkrypcją (audiobooki, Parlament Europejski, zebrania,
telekonferencje, różne nagrania; 3,3 h, 30 454 słowa).

| Model | Słowo na ekranie po | Procesor w czasie filmu | Błędne słowa |
|---|---|---|---|
| FastConformer 480 ms | 0,9 s | 18 % | 17,8 % |
| FastConformer 80 ms (`--fast`) | 0,6 s | 53 % | 16,6 % |
| k2 Zipformer | 0,8 s | 25 % | 30,0 % |
| FastConformer + Parakeet v2 | 0,9 s, poprawione do 1 s później | 63 % | 11,4 % |
| **FastConformer + Parakeet Ultra (domyślnie)** | **0,9 s, poprawione do 1 s później** | **62 %** | **10,6 %** |

* **Słowo na ekranie po** – ile sekund od początku wypowiedzianego słowa do
  chwili, gdy widać je w napisach (mediana).
* **Procesor w czasie filmu** – jaką część jednego rdzenia zajmuje program,
  gdy napisy idą na żywo (Ryzen 5 7600X ma 12 wątków, więc 62 % jednego
  rdzenia to ok. 5 % całego procesora).
* **Błędne słowa** – odsetek słów rozpoznanych źle, pominiętych albo
  dodanych (WER, średnio na sześciu zbiorach).

Domyślnie: FastConformer 480 ms + Parakeet Ultra – prawie o połowę mniej
błędów przy tej samej szybkości napisów. Zipformer odrzucony: na swobodnej
rozmowie myli się dwa razy częściej. Sprawdzone i odrzucone także: karta
graficzna (DirectML; na żywo bez widocznej różnicy, a wymagała własnej
kompilacji sherpa-onnx) i strumieniowy Parakeet Unified (wolniejszy niż czas
rzeczywisty). Szczegóły i wyniki dla każdego zbioru:
[eval/results/README.md](eval/results/README.md), skrypt
`eval/asr_benchmark.py`.

## Jak to działa

```
 wątek audio (miniaudio)            wątek rozpoznawania
 loopback / mikrofon / plik  ──►  SampleQueue  ──►  FastConformer ──► tekst na żywo
 (16 kHz, mono)              (Boost.Lockfree)             │
                                                          └─► Parakeet Ultra: zdanie jeszcze raz
                                                               ──► terminal / okno / napisy nad filmem / plik
```

Drugie przejście (`two_pass.hpp`): co ok. 0,9 s dźwięku Parakeet słucha
zdania od początku do „teraz” i zastępuje jego tekst; najnowsze słowa dopisuje
model strumieniowy. Po pauzie całe zdanie (z przerwą przed nim, więc wracają
też krótkie „yeah”, „okay”) jest rozpoznane jeszcze raz.

| Plik | Odpowiada za |
|---|---|
| `src/main.cpp`, `src/cli.*`, `src/terminal.*` | wersja konsolowa, opcje (Boost.Program_options), wyświetlanie w konsoli |
| `src/gui/` | wersja okienkowa: okno (Dear ImGui, Direct3D 11), rozpoznawanie w osobnym wątku |
| `src/pipeline.hpp`, `src/session.hpp` | wspólne: pętla źródło → rozpoznawanie → odbiorcy, jedno albo dwa przejścia |
| `src/audio.*`, `src/sample_queue.hpp` | źródła dźwięku, kolejka bez blokad (Boost.Lockfree) |
| `src/recognizer.*`, `src/two_pass.hpp` | rozpoznawanie (sherpa-onnx, RAII), drugie przejście |
| `src/subtitles.*`, `src/timecode.*`, `src/text.*` | napisy SRT / VTT / TXT, czas, tekst |
| `src/captions.*`, `src/overlay*` | napisy nad filmem: układ roll-up z karaoke, okno Direct2D |

## Zagadnienia zaawansowanego C++

| Zagadnienie | Co robi w programie i po co | Gdzie |
|---|---|---|
| **Koncepty** | Główna pętla programu działa z dowolnym źródłem dźwięku (plik, mikrofon, dźwięk komputera), z jednym albo dwoma przejściami rozpoznawania i z dowolnym odbiorcą tekstu (konsola, okno, napisy nad filmem, plik). Koncepty opisują, co każdy z nich musi umieć, a kompilator to sprawdza. Dzięki temu w testach zamiast prawdziwego modelu działa prosta atrapa. | `pipeline.hpp`, `audio.hpp`, `two_pass.hpp`, `subtitles.hpp` |
| **std::expected** | Gdy coś się nie uda (brak pliku, modelu, urządzenia, zła opcja), funkcja zwraca zrozumiały komunikat zamiast rzucać wyjątek; program pokazuje go użytkownikowi. | `cli.hpp`, `audio.hpp`, `recognizer.hpp` |
| **std::variant** | Wartość, która jest jedną z kilku rzeczy: źródło to dźwięk komputera, mikrofon *albo* plik; zdarzenie to zdanie w trakcie *albo* zakończone; format to SRT, VTT *albo* tekst. `std::visit` obsługuje każdą możliwość, a kompilator pilnuje, żeby żadnej nie pominąć. | `audio.hpp`, `recognizer.hpp`, `subtitles.hpp` |
| **std::chrono** | Czas napisów `00:01:02,500`, odtwarzanie pliku w tempie mowy, animacje napisów nad filmem. Jednostki (ms, s) pilnuje kompilator, więc nie da się ich pomylić. | `timecode.*`, `audio.cpp`, `overlay_win32.cpp` |
| **Szablony wariadyczne i wyrażenia złożenia** | Jedna funkcja przyjmuje dowolną liczbę odbiorców i wysyła tekst wszystkim naraz – np. na ekran i do pliku jednocześnie. Tak samo `log::info(…)` skleja komunikat z dowolnych części. | `pipeline.hpp`, `log.hpp` |
| **Lambdy generyczne i `if constexpr`** | Ten sam kod obsługuje plik i urządzenie, jedno i dwa przejścia; różnice (pasek postępu tylko dla pliku, ostrzeżenie o zgubionym dźwięku tylko dla urządzenia) wybiera kompilator. | `session.hpp`, `main.cpp`, `gui/engine.cpp` |
| **Doskonałe przekazywanie** | Argumenty przechodzą przez funkcje pomocnicze bez zbędnych kopii. | `recognizer.hpp`, `session.hpp`, `log.hpp` |
| **Cechy typów (RAII dla biblioteki w C)** | sherpa-onnx ma interfejs w C: każdą rzecz trzeba ręcznie zwolnić. `make_handle` sam rozpoznaje typ z funkcji tworzącej i pakuje go w `unique_ptr`, który zwalnia zasób automatycznie – bez wycieków. | `recognizer.hpp` |
| **Literał `consteval`** | Czas można zapisać w kodzie jako `"00:01:02,500"_tc`; błędny zapis to błąd kompilacji, a nie programu. | `timecode.hpp` |
| **Zakresy (ranges)** | Tekst z modelu dzielony na słowa jednym łańcuchem operacji; napisy nad filmem porównują stary i nowy tekst, żeby nie przerysowywać słów, które już stoją. | `text.cpp`, `captions.cpp` |
| **`operator<=>`** | Porównywanie czasu, słów i bloków napisów jedną linijką. | `timecode.hpp`, `subtitles.hpp` |
| **Wątki** | Rozpoznawanie działa w osobnym wątku, więc okno nie zamarza; przycisk „Zatrzymaj” kończy je bezpiecznie (`std::jthread`, `std::stop_token`). | `gui/engine.cpp`, `overlay_win32.cpp` |

## Testy

21 testów (Catch2) w `tests/`, po kilka na każdą część programu:

* **czas i tekst** – literał `_tc` sprawdzany przy kompilacji, formatowanie czasu, podział na słowa, wielkie litery;
* **napisy** – słowa z tokenów modelu, długość bloków, zapis SRT / WebVTT / TXT;
* **opcje** – wartości domyślne, czytelny błąd przy złej opcji;
* **kolejka dźwięku** – kolejność próbek, dwa wątki naraz;
* **RAII** – uchwyt z biblioteki C zwolniony dokładnie raz;
* **napisy nad filmem** – słowa nie przeskakują, pełny wiersz odjeżdża w górę;
* **pętla programu i drugie przejście** – z atrapami modeli: tekst trafia do wszystkich odbiorców, zatrzymanie domyka zdanie, drugi model poprawia zdanie (także na żywo);
* **prawdziwy model** na nagraniu z jego archiwum.

```bat
ctest --preset windows-release
```

## Ograniczenia

* tylko angielski i tylko Windows;
* najnowsze słowa (i tryb `--no-refine`) bez interpunkcji;
* tekst zdania w trakcie może się jeszcze zmienić przy poprawce.

## Wykorzystanie AI

Kod, testy, skrypty CMake i ten plik powstały z pomocą asystenta
programistycznego **Claude Code** (Anthropic). Autor określił zakres i
wymagania, przejrzał i uruchomił kod, a wyniki testów sprawdził na własnym
komputerze. Odpowiedzialność za projekt ponosi autor.

## Licencje

Biblioteki: zob. tabela w „Budowanie” (Dear ImGui: okno oparte na przykładzie
`example_win32_directx11`). Modele: NVIDIA FastConformer i Parakeet TDT 0.6B v2
– CC BY 4.0 (NVIDIA), Parakeet Ultra – CC BY 4.0 (Moondream, na bazie NVIDIA
Parakeet v3), k2 Zipformer – Apache-2.0; konwersja ONNX: k2-fsa/sherpa-onnx.
Modele nie są częścią repozytorium.
