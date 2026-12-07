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
| **sherpa-onnx** (C API) + ONNX Runtime | 2.0.3 | Apache-2.0 / MIT | rozpoznawanie mowy |
| **miniaudio** | 0.11.26 | public domain / MIT-0 | dźwięk komputera, mikrofon, pliki |
| **Boost.Program_options**, **Boost.Lockfree** | 1.88 | BSL-1.0 | opcje wiersza poleceń, kolejka dźwięku między wątkami |
| **Dear ImGui** | 1.92.9b | MIT | wersja okienkowa |
| **Catch2** | 3.8.1 | BSL-1.0 | testy |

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

| Zagadnienie | Gdzie i po co |
|---|---|
| **Koncepty** | `SampleSource` (`audio.hpp`), `SpeechRecognizer`, `EventSink`, `ProgressSink` (`pipeline.hpp`), `WordDecoder` i szablon `TwoPass<SpeechRecognizer, WordDecoder>` (`two_pass.hpp`), `SubtitleFormat` (`subtitles.hpp`) – jedna pętla dla każdego źródła, rozpoznawania i odbiorcy; w testach atrapy |
| **std::expected** | błędy bez wyjątków: `parse_command_line`, `LiveSource/FileSource::open`, `load_models`, `Timecode::parse`, `SubtitleFile::open` |
| **std::variant + std::visit** | źródło (`InputSpec`), zdarzenie (`RecognitionEvent`), format pliku (`AnyFormat`); pomocnik `overloaded` |
| **std::chrono** | `Timecode` (`hh_mm_ss`, `round`), plik w tempie rzeczywistym (`sleep_until`), animacje napisów |
| Szablony wariadyczne, wyrażenia złożenia | `run(…, Sinks&...)` i `(sinks.handle(e), ...)` – tekst do wszystkich odbiorców naraz; `log` |
| Lambdy generyczne, `if constexpr` | `with_source` / `with_passes` (`session.hpp`): jeden kod dla pliku i urządzenia, jednego i dwóch przejść |
| Doskonałe przekazywanie | `make_handle`, `with_passes`, `log::info/…` |
| Cechy typów | `make_handle` / `CHandle<T, auto Destroy>` (`recognizer.hpp`): RAII dla uchwytów z C, typ wyprowadzony z funkcji tworzącej |
| Literał `consteval` | `"00:01:02,500"_tc` (`timecode.hpp`) – zły format to błąd kompilacji |
| Zakresy i widoki | `text::split_words` (`split`, `transform`, `filter`, `to`), `ranges::mismatch` w napisach |
| `operator<=>` | `Timecode`, `Word`, `Cue` |
| Wątki | `std::jthread` + `std::stop_token` (przycisk „Zatrzymaj”, okno napisów) |

## Testy

57 przypadków (Catch2) w `tests/`: czas i literał `_tc`, tekst, napisy i
formaty, opcje, kolejka między wątkami, RAII, układ napisów, pętla programu i
drugie przejście z atrapami modeli, prawdziwy model na nagraniu.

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
