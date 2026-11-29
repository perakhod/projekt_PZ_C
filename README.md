# LiveSubs

**Napisy na żywo do angielskiej mowy** z dźwięku odtwarzanego na komputerze
(np. filmu na YouTube w przeglądarce), z mikrofonu albo z pliku audio.
Aplikacja konsolowa w C++23. Rozpoznawanie mowy działa **lokalnie, bez
internetu**, strumieniowym modelem NVIDIA FastConformer uruchamianym przez
bibliotekę [sherpa-onnx](https://github.com/k2-fsa/sherpa-onnx). Napisy można
zapisać do pliku SRT, WebVTT albo tekstowego.

```
> livesubs -o film.srt
Model: sherpa-onnx-nemo-streaming-fast-conformer-transducer-en-480ms-int8 (wczytany w 936 ms, 2 wątki, przesunięcie słów 410 ms)
Napisy zapisywane do: film.srt
Źródło: dźwięk komputera: Głośniki (Realtek). Zakończenie: Ctrl+C
[0:02] After early nightfall the yellow lamps would light up here and there the squalid quarter of the brothels
[0:12] God as a direct consequence of the sin which man thus punished had given her a lovely child
the race and descent of mor…                       ← zdanie w trakcie, nadpisywane na bieżąco
```

Projekt na zajęcia z **Programowania zaawansowanego w C++** (PZ C++). Jest
też wstępem do pracy dyplomowej o rozszerzeniu przeglądarki, które klasyfikuje
i filtruje szkodliwe treści: rozpoznawanie mowy pozwala oceniać nie tylko tekst
stron, ale też treści wideo i audio (np. YouTube). Ustawienia modelu
(opóźnienie słów, 0,8 s ciszy na końcu, reguły końca zdania) pochodzą z
pomiarów wykonanych w tej pracy.

## Funkcje

* **trzy źródła dźwięku**: to, co gra komputer (Windows WASAPI loopback,
  domyślnie), mikrofon, plik WAV / MP3 / FLAC (najszybciej, jak się da, albo w
  tempie rzeczywistym, `--realtime`);
* **napisy na ekranie** (`--overlay`): okno u dołu ekranu, na wierzchu
  wszystkich okien (także przeglądarki z filmem na pełnym ekranie), przezroczyste
  dla myszy; najświeższe słowa w 1–4 wierszach, znika po 4 s ciszy;
* **napisy w terminalu** (domyślnie): zdanie w trakcie nadpisywane w jednej
  linii, gotowe zdania z czasem `[m:ss]`; kolory, UTF-8;
* **zapis napisów** na bieżąco (plik jest poprawny także po Ctrl+C): SRT,
  WebVTT, tekst; bloki dzielone jak w telewizji (do 42 znaków w wierszu, 2
  wiersze, 6 s);
* **wybór urządzenia** (`--list-devices`, `--device N`), liczby wątków, długości
  pauzy kończącej zdanie, przesunięcia słów;
* czas napisów zgodny z zegarem także w ciszy (Windows nie przysyła wtedy
  dźwięku z loopback, brakująca cisza jest dopełniana);
* na koniec statystyka: czas dźwięku, liczba zdań, szybkość (RTF) albo
  największe opóźnienie rozpoznawania.

## Wymagania i zależności

| Co | Wersja | Licencja | Skąd |
|---|---|---|---|
| Windows 10 (1903+) / 11, x64 | | | przechwytywanie dźwięku komputera (WASAPI) |
| Visual Studio 2022+ lub Build Tools, MSVC z C++23 | 14.38+ (sprawdzone 14.51) | | |
| CMake, Ninja | 3.25+ | | w Visual Studio |
| [vcpkg](https://github.com/microsoft/vcpkg) | | MIT | zmienna `VCPKG_ROOT` |
| **sherpa-onnx** (C API) + ONNX Runtime | 2.0.3 | Apache-2.0 / MIT | pobierane przez CMake (`cmake/Dependencies.cmake`) |
| **miniaudio** | 0.11.26 | public domain / MIT-0 | pobierane przez CMake |
| **Boost.Program_options**, **Boost.Lockfree** | 1.88 | BSL-1.0 | vcpkg (`vcpkg.json`) |
| **Catch2** (testy) | 3.8.1 | BSL-1.0 | pobierane przez CMake (`tests/CMakeLists.txt`) |
| model NVIDIA FastConformer streaming, 480 ms, int8 | | CC BY 4.0 | `cmake -P cmake/download_model.cmake` (~100 MB) |

Pobrane archiwa są sprawdzane sumą SHA-256. Model można zamienić na k2
Zipformer (Apache-2.0): `cmake -DMODEL=zipformer -P cmake/download_model.cmake`
i `--model models/sherpa-onnx-streaming-zipformer-en-2023-06-26`.

Linux: kod się kompiluje (miniaudio, sherpa-onnx), ale gotową bibliotekę
sherpa-onnx trzeba wskazać (`-DSHERPA_ONNX_ROOT=…`), a dźwięk komputera
przechwytuje się jako mikrofon „Monitor of …” (`--source mic --device N`).

## Budowanie

```bat
set VCPKG_ROOT=C:\sciezka\do\vcpkg
build.bat
```

`build.bat` znajduje Visual Studio, konfiguruje projekt (preset
`windows-release`), kompiluje i uruchamia testy. Ręcznie, w „Developer
Command Prompt for VS”:

```bat
cmake --preset windows-release
cmake --build --preset windows-release
ctest --preset windows-release
cmake -P cmake/download_model.cmake
```

Program: `build\release\livesubs.exe` (biblioteki DLL sherpa-onnx są kopiowane
obok).

## Użycie

```
livesubs [opcje]
```

| Polecenie | Co robi |
|---|---|
| `livesubs` | napisy do dźwięku komputera (np. film w przeglądarce) |
| `livesubs -o film.srt` | to samo i zapis do pliku SubRip |
| `livesubs --overlay` | napisy na ekranie, na filmie (konsola tylko z komunikatami) |
| `livesubs --overlay --font-size 40 --lines 3` | większe litery, trzy wiersze |
| `livesubs --source mic` | mowa z mikrofonu |
| `livesubs -i wyklad.mp3 -o wyklad.vtt` | plik audio → WebVTT (ok. 20× szybciej niż czas rzeczywisty) |
| `livesubs -L` | lista urządzeń; numer wybiera się `--device N` |
| `livesubs --stop-after 60` | zakończ po minucie (zamiast Ctrl+C) |
| `livesubs -h` | pełna lista opcji |

Wszystkie opcje: `livesubs --help`. Model jest szukany w zmiennej
`LIVESUBS_MODEL`, w `models/` w bieżącym katalogu i obok programu; inny
katalog: `--model KATALOG`.

Kody wyjścia: 0 sukces, 2 model, 3 plik napisów, 4 źródło dźwięku, 5 okno
napisów, 64 błędne opcje, 70 nieoczekiwany wyjątek.

## Architektura

```
 wątek audio (miniaudio)        wątek główny
┌───────────────────────┐      ┌──────────────────────────────────────────────┐
│ WASAPI loopback / mik.│      │ SampleSource ──► Recognizer ──► zdarzenia    │
│  → float, mono, 16 kHz├─────►│ (LiveSource /    (sherpa-onnx)  PartialText  │
│  SampleQueue (Boost   │ bez  │  FileSource)                    FinalUtterance│
│  lockfree, bez alok.) │ blok.│                       dispatch(...) ─┬─► Terminal │
└───────────────────────┘      │                                      └─► SubtitleFile│
                               └──────────────────────────────────────────────┘
```

| Plik | Odpowiada za |
|---|---|
| `src/main.cpp` | pętla programu: źródło → rozpoznawanie → odbiorcy, Ctrl+C, statystyka |
| `src/cli.*` | opcje wiersza poleceń (Boost.Program_options), pomoc |
| `src/audio.*`, `src/miniaudio_impl.cpp` | źródła dźwięku (loopback, mikrofon, plik), lista urządzeń |
| `src/sample_queue.hpp` | kolejka próbek między wątkami (Boost.Lockfree) |
| `src/recognizer.*` | obudowa C API sherpa-onnx (RAII), wypowiedzi i ich czas |
| `src/subtitles.*` | słowa → bloki napisów, formaty SRT / WebVTT / tekst, zapis |
| `src/timecode.*` | czas napisów (std::chrono), literał `"…"_tc` |
| `src/text.*` | podział na słowa, wielkie litery, łamanie wierszy (ranges) |
| `src/terminal.*` | wyświetlanie w konsoli |
| `src/overlay.hpp`, `src/overlay_win32.cpp` | napisy na ekranie: okno warstwowe, Direct2D + DirectWrite, własny wątek (`std::jthread`) |
| `src/log.hpp` | komunikaty diagnostyczne |

Decyzje, które wyszły z testów:

* **Pauza nie zeruje strumienia.** Przykłady sherpa-onnx zerują strumień
  (`Reset`) po każdym końcu zdania. To czyści też stan modelu i dźwięk już
  przeczytany z wyprzedzeniem (480 ms), więc słowa zaczęte tuż po pauzie
  ginęły („…connect her parent | for ever with…” → „with…”). Zdanie kończy się
  na pauzie bez zerowania; strumień jest zerowany dopiero po 2 s ciszy.
* **Cisza dopełniana tylko przy prawdziwej ciszy.** WASAPI loopback nie
  przysyła pakietów, gdy nic nie gra. Dopełnianie przy każdej chwilowo
  pustej kolejce wstawiało zera w środek mowy, a model brał je za pauzę.
* **0,8 s ciszy na końcu pliku**: bez niej model z wyprzedzeniem gubi
  ostatnie słowa (w pracy dyplomowej WER 10,9 % zamiast 5,4 %).
* **Przesunięcie słów o 0,41 s**: model wydaje słowo, gdy usłyszy jego
  część; bez korekty napisy spóźniają się (zmierzone w pracy dyplomowej).

## Zagadnienia zaawansowanego C++

| Zagadnienie | Gdzie |
|---|---|
| **Koncepty** | `SampleSource` (`audio.hpp`), `SubtitleFormat` (`subtitles.hpp`), `EventSink` (`main.cpp`), `std::floating_point` w `SampleQueue`, `requires` w `text::join` i `make_handle` |
| **std::expected** | błędy bez wyjątków: `Timecode::parse`, `ModelFiles::find`, `Recognizer::create`, `LiveSource/FileSource::open`, `SubtitleFile::open`, `parse_command_line` |
| **std::variant** | `InputSpec` (loopback / mikrofon / plik), `AnyFormat` (SRT / VTT / tekst), `RecognitionEvent`; `std::visit` z pomocnikiem `overloaded` |
| **std::chrono** | `Timecode` (`hh_mm_ss`, `round`, `floor`), odtwarzanie pliku w tempie rzeczywistym (`sleep_until`), dopełnianie ciszy, `--stop-after`, chowanie napisów na ekranie po ciszy, pomiar opóźnienia i RTF |
| Szablony wariadyczne i wyrażenia złożenia | `log::concat` (`(os << ... << args)`), `dispatch` (`(sinks.handle(e), ...)`), `overloaded` |
| Doskonałe przekazywanie | `log::write/info/…`, `make_handle` |
| Cechy typów i metaprogramowanie | `make_handle` (`std::invoke_result_t`, `std::remove_pointer_t`, `std::is_pointer_v`), `CHandle<T, auto Destroy>`; `static_assert` z `std::is_trivially_copyable_v` w `SampleQueue` |
| Literały | literał użytkownika `"00:01:02,500"_tc` sprawdzany w czasie kompilacji (`consteval`), literały surowe `R"(…)"` w pomocy, `std::chrono_literals` |
| Zakresy i widoki | `text::split_words` (`views::split`, `transform`, `filter`, `ranges::to`), `std::span`, `views::transform(&Word::text)` |
| Porównywanie | `operator<=> = default` w `Timecode`, `Word`, `Cue` |
| Testy jednostkowe | Catch2, `tests/` |
| Biblioteka Boost | Program_options (`cli.cpp`), Lockfree (`sample_queue.hpp`) |

## Testy

38 przypadków testowych (Catch2) w `tests/`:

* `test_timecode` – formatowanie, analiza, literał `_tc` (w tym `static_assert`), porównania;
* `test_text` – słowa, wielkie litery, łamanie wierszy, UTF-8, liczebniki;
* `test_subtitles` – słowa z tokenów BPE, podział na bloki, SRT / VTT / tekst, zapis na bieżąco;
* `test_cli` – opcje, wartości domyślne, komunikaty błędów;
* `test_sample_queue` – kolejność, przepełnienie, producent i konsument w osobnych wątkach;
* `test_handle` – RAII dla uchwytów z C na „udawanej” bibliotece, cechy typów;
* `test_integration` – prawdziwy model na nagraniu z jego archiwum (WER < 25 %;
  pomijany, gdy modelu nie pobrano).

```bat
ctest --preset windows-release
build\release\tests\livesubs_tests.exe "[subtitles]"    rem tylko jedna grupa
```

## Ograniczenia (wersja alfa)

* tylko język angielski (model); bez interpunkcji (model jej nie wydaje),
  wielkie litery dodawane prostą regułą;
* przechwytywanie dźwięku komputera i napisy na ekranie tylko w Windows;
* zdanie kończy się po 0,6 s ciszy; mowa bez pauz jest dzielona co 20 s;
* opóźnienie napisów na żywo ok. 0,5–1 s (model słucha 480 ms do przodu).

## Wykorzystanie AI

Kod, testy, skrypty CMake i ten plik powstały z pomocą asystenta
programistycznego **Claude Code** (model Claude, Anthropic). Asystent
przygotował projekt na podstawie założeń autora i części kodu z jego pracy
dyplomowej (serwer rozpoznawania mowy w Pythonie). Autor określił zakres i
wymagania, przejrzał i uruchomił kod, a wyniki testów sprawdził na własnym
komputerze. Odpowiedzialność za projekt ponosi autor.

## Licencje komponentów

sherpa-onnx: Apache-2.0; ONNX Runtime: MIT; miniaudio: public domain / MIT-0;
Boost: Boost Software License 1.0; Catch2: Boost Software License 1.0; model
NVIDIA FastConformer: CC BY 4.0 (NVIDIA, konwersja ONNX: k2-fsa/sherpa-onnx);
model k2 Zipformer: Apache-2.0. Modele nie są częścią repozytorium, pobiera je
skrypt `cmake/download_model.cmake`.
