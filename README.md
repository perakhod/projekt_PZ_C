# LiveSubs

**Napisy na żywo do angielskiej mowy** z dźwięku odtwarzanego na komputerze
(np. filmu na YouTube w przeglądarce), z mikrofonu albo z pliku audio.
Program w C++23 w dwóch wersjach: **okienkowej** (`livesubs-gui.exe`) i
**konsolowej** (`livesubs.exe`). Rozpoznawanie mowy działa **lokalnie, bez
internetu**, w dwóch przejściach: strumieniowy model
NVIDIA FastConformer pokazuje słowa na bieżąco, a dokładniejszy model Parakeet
Ultra co ok. 1 s rozpoznaje zdanie jeszcze raz i poprawia tekst na ekranie.
Oba modele uruchamia biblioteka [sherpa-onnx](https://github.com/k2-fsa/sherpa-onnx),
drugi może liczyć karta graficzna (DirectML).
Napisy można zapisać do pliku SRT, WebVTT albo tekstowego.

```
> livesubs -o film.srt
Model: sherpa-onnx-nemo-streaming-fast-conformer-transducer-en-480ms-int8 (wczytany w 936 ms, 2 wątki, przesunięcie słów 410 ms)
Drugie przejście: sherpa-onnx-nemo-parakeet-tdt-0.6b-ultra-int8 (wczytany w 1310 ms)
Napisy zapisywane do: film.srt
Źródło: dźwięk komputera: Głośniki (Realtek). Zakończenie: Ctrl+C
[0:02] After early nightfall, the yellow lamps would light up here and there the squalid quarter of the brothels.
[0:12] God, as a direct consequence of the sin which man thus punished, had given her a lovely child.
The race and descent of mor…                       ← zdanie w trakcie, poprawiane na bieżąco
```

Projekt na zajęcia z **Programowania zaawansowanego w C++** (PZ C++). Jest
też wstępem do pracy dyplomowej o rozszerzeniu przeglądarki, które klasyfikuje
i filtruje szkodliwe treści: rozpoznawanie mowy pozwala oceniać nie tylko tekst
stron, ale też treści wideo i audio (np. YouTube). Ustawienia modelu
(opóźnienie słów, 0,8 s ciszy na końcu, reguły końca zdania) pochodzą z
pomiarów wykonanych w tej pracy.

## Gotowy program (bez kompilacji)

W zakładce **Releases** repozytorium jest paczka
`LiveSubs-0.2.0-win-x64.zip` (ok. 10 MB; wersja z kartą graficzną:
`…-win-x64-gpu.zip`). Nie wymaga Visual Studio ani instalacji:

1. rozpakuj folder;
2. uruchom `pobierz_modele.bat` (raz; modele ok. 700 MB do `models\`);
3. uruchom `livesubs-gui.exe`.

Paczka zawiera programy, potrzebne biblioteki DLL (ustalone z tabel importów),
bibliotekę uruchomieniową Visual C++, instrukcję `CZYTAJ.txt` i licencje
bibliotek. Tworzy ją `package.bat` (zob. „Budowanie”).

## Wersja okienkowa

![Okno LiveSubs przed rozpoczęciem](docs/okno.png)

`livesubs-gui.exe` (albo przeciągnij plik audio na ikonę programu: zostanie
od razu rozpoznany). Po lewej trzy proste kroki zamiast listy ustawień:

1. **Skąd jest dźwięk?** – duże karty: dźwięk komputera (film na YouTube,
   rozmowa), mikrofon, plik audio (z przełącznikiem „w tempie odtwarzania”);
2. **Gdzie pokazać napisy?** – przełącznik „Nad filmem, na całym ekranie”;
3. **Dokładnie czy szybko?** – „Najdokładniej” (drugie przejście, Parakeet)
   albo „Najszybciej”; w wersji z kartą graficzną przełącznik „Licz na karcie
   graficznej”.

Szczegóły (urządzenie, model strumieniowy, pauza, wątki, wielkość napisów)
są schowane w **Ustawieniach zaawansowanych**. Duży przycisk
**Rozpocznij / Zatrzymaj** jest zawsze widoczny na dole. Program pamięta
ustawienia między uruchomieniami (`%APPDATA%\LiveSubs\settings.ini`).

![Okno LiveSubs w trakcie rozpoznawania](docs/okno-napisy.png)

Po prawej tekst jak w dokumencie: duże litery, czas z boku, zdanie w trakcie
(„teraz”) z najnowszymi słowami wyróżnionymi na żółto jak w karaoke,
wskaźnik „Słucham”, przyciski **Zapisz** (SRT / WebVTT / TXT, Ctrl+S),
**Kopiuj**, **Wyczyść**. Pusty ekran podpowiada, co zrobić. Na dole pasek
stanu (stan, ile dźwięku rozpoznano, opóźnienie, postęp pliku). Pomoc:
**Pomoc** (F1) i **O programie** (wersja, biblioteki, licencje), podpowiedzi
„(?)”.

Rozpoznawanie działa w osobnym wątku, więc okno nie zamarza. Interfejs: Dear
ImGui na Direct3D 11, własna kolorystyka, czcionki Segoe UI i ikony Segoe MDL2
Assets (czcionki systemu Windows). Zrzuty okna do dokumentacji robi sam
program: `LIVESUBS_SCREENSHOT=plik.bmp` (i `LIVESUBS_SCREENSHOT_AFTER=sekundy`)
zapisuje klatkę i kończy, bez zajmowania ekranu.

## Funkcje

* **dwa przejścia** (domyślnie, gdy jest model Parakeet): szybki model
  strumieniowy wypisuje słowa od razu, dokładniejszy Parakeet Ultra poprawia
  zdanie w trakcie co ok. 1 s i całe zdanie po pauzie – prawie o połowę mniej
  błędów, interpunkcja i wielkie litery (zob. „Dokładność: drugie
  przejście”); `--no-refine` wyłącza;
* **karta graficzna** (`--gpu`, wersja z `build_gpu.bat`): drugie przejście
  na GPU przez DirectML (AMD, NVIDIA, Intel) – 2× szybciej, mniej pracy
  procesora podczas filmu;
* **trzy źródła dźwięku**: to, co gra komputer (Windows WASAPI loopback,
  domyślnie), mikrofon, plik WAV / MP3 / FLAC (najszybciej, jak się da, albo w
  tempie rzeczywistym, `--realtime`);
* **napisy na ekranie** (`--overlay`): okno u dołu ekranu, na wierzchu
  wszystkich okien (także przeglądarki z filmem na pełnym ekranie), przezroczyste
  dla myszy; układ jak w napisach na żywo w telewizji: tekst od stałej lewej
  krawędzi, słowo raz postawione nie przeskakuje, pełny wiersz płynnie
  odjeżdża w górę, najnowsze słowa wyróżnione na żółto i gasnące do bieli
  (karaoke); białe litery z cieniem, tło tylko pod tekstem (płynnie rośnie
  i maleje z tekstem); po 4 s ciszy napisy łagodnie gasną;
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
| **Dear ImGui** (wersja okienkowa) | 1.92.9b | MIT | pobierane przez CMake |
| **Catch2** (testy) | 3.8.1 | BSL-1.0 | pobierane przez CMake (`tests/CMakeLists.txt`) |
| model NVIDIA FastConformer streaming, 480 ms, int8 | | CC BY 4.0 | `cmake -P cmake/download_model.cmake` (~100 MB) |
| model Parakeet Ultra, int8 (drugie przejście; Moondream, dotrenowany NVIDIA Parakeet TDT 0.6B v3) | | CC BY 4.0 | `cmake -DMODEL=parakeet -P cmake/download_model.cmake` (~490 MB) |
| (karta graficzna) model NVIDIA Parakeet TDT 0.6B v2, fp16 | | CC BY 4.0 | `cmake -DMODEL=parakeet-gpu -P cmake/download_model.cmake` (~1,1 GB; robi to `build_gpu.bat`) |
| (karta graficzna) sherpa-onnx z DirectML, ONNX Runtime DirectML 1.14.1, DirectML 1.15 | 2.0.3 | Apache-2.0 / MIT / licencja Microsoft DirectML | budowane ze źródeł przez `build_gpu.bat` |
| (opcjonalnie) model strumieniowy 80 ms – szybszy | | CC BY 4.0 | `cmake -DMODEL=fast -P cmake/download_model.cmake` |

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
cmake -DMODEL=parakeet -P cmake/download_model.cmake
```

Programy: `build\release\livesubs-gui.exe` (okno) i `build\release\livesubs.exe`
(konsola); biblioteki DLL sherpa-onnx są kopiowane obok.

### Karta graficzna

```bat
build_gpu.bat
```

Gotowe wydania sherpa-onnx dla Windows liczą tylko na procesorze, więc
`build_gpu.bat` raz buduje sherpa-onnx 2.0.3 ze źródeł z DirectML (ok. 10
min, do `build\sherpa-onnx-dml`), potem LiveSubs w `build\gpu` i pobiera
model fp16. Wtedy `build\gpu\livesubs.exe --gpu` albo w oknie „Karta
graficzna (DirectML)”. Bez tej wersji `--gpu` tylko ostrzega i liczy procesor.

W PowerShell program z bieżącego katalogu uruchamia się z `.\` na początku:
`.\build\release\livesubs.exe -h`.

### Gotowa paczka

```bat
package.bat
```

tworzy `dist\LiveSubs-<wersja>-win-x64.zip` (oraz `…-gpu.zip`, jeśli jest
`build\gpu`) przez `cmake/package.cmake`: programy, biblioteki DLL ustalone
przez `file(GET_RUNTIME_DEPENDENCIES)` (tylko te, których programy naprawdę
używają), biblioteka uruchomieniowa Visual C++ z Visual Studio, skrypt
`packaging/pobierz_modele.bat`, `CZYTAJ.txt` i licencje z
`packaging/licenses/`. `package.bat modele` pakuje też modele:
`LiveSubs-models.zip` (FastConformer + Parakeet Ultra) i
`LiveSubs-models-gpu.zip` (Parakeet v2 fp16). Modele są w osobnym zip, bo
wydania sherpa-onnx mają tylko `.tar.bz2`, a `tar` wbudowany w Windows nie
rozpakowuje bzip2 (sprawdzone: bsdtar 3.8.4 bez bz2lib); zip rozpakowuje.
`pobierz_modele.bat` pobiera je z `releases/latest` tego repozytorium
(`curl.exe`, `tar.exe` – oba są w Windows 10 1803+). Licencja modeli (CC BY
4.0) pozwala je rozpowszechniać z podaniem autorów
(`packaging/LICENCJE_MODELI.txt`, w paczce: `models\LICENCJE_MODELI.txt`).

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
| `livesubs --fast` | szybszy model (80 ms): słowa ok. 0,25 s wcześniej |
| `livesubs --no-refine` | bez drugiego przejścia: ok. 4× mniej pracy procesora, ale dwa razy więcej błędów |
| `livesubs --gpu` | drugie przejście na karcie graficznej (wersja z `build_gpu.bat`) |
| `livesubs --stop-after 60` | zakończ po minucie (zamiast Ctrl+C) |
| `livesubs -h` | pełna lista opcji |

Wszystkie opcje: `livesubs --help`. Model jest szukany w zmiennej
`LIVESUBS_MODEL`, w `models/` w bieżącym katalogu i obok programu; inny
katalog: `--model KATALOG`. Model drugiego przejścia jest szukany obok
(`models/sherpa-onnx-nemo-parakeet-tdt-0.6b-ultra-int8`, z `--gpu`
`…-v2-fp16`), inny: `--refine-model KATALOG`; gdy go nie ma, program działa w
jednym przejściu i o tym ostrzega.

Kody wyjścia: 0 sukces, 2 model, 3 plik napisów, 4 źródło dźwięku, 5 okno
napisów, 64 błędne opcje, 70 nieoczekiwany wyjątek.

## Szybkość: który model

Opóźnienie napisów wynika głównie z tego, że model strumieniowy „słucha do
przodu”, zanim zdecyduje o słowie; samo liczenie trwa milisekundy. Dlatego
szybszy jest model z krótszym wyprzedzeniem, a nie szybszy komputer. Pomiar
(mowa syntetyczna z dokładnym początkiem każdego słowa; WER na LibriSpeech i
AMI jak w pracy dyplomowej):

| | Słowo na ekranie po jego początku (mediana / 90 %) | WER: czytany tekst / rozmowa (AMI) | Procesor (RTF) |
|---|---|---|---|
| FastConformer 480 ms (domyślny) | 0,90 s / 1,14 s | 4,8 % / 39,6 % | 0,04 |
| **FastConformer 80 ms** (`--fast`) | **0,66 s / 0,78 s** | 5,6 % / **35,0 %** | 0,11 |

Wersja 80 ms pokazuje słowa ok. 0,24 s wcześniej i na swobodnej rozmowie myli
się nawet rzadziej; na wyraźnie czytanym tekście trochę częściej. Przesunięcie
czasu słów zmierzono dla obu (0,41 i 0,375 s). W oknie programu model wybiera
się z listy w sekcji „Model rozpoznawania”.

## Eksperymenty: który model jest lepszy

Sześć konfiguracji porównano na sześciu publicznych zbiorach angielskiej mowy z
ręczną transkrypcją (po 300 wypowiedzi: audiobooki LibriSpeech clean i other,
Parlament Europejski VoxPopuli, zebrania AMI, telekonferencje Earnings-22,
różne nagrania People's Speech; razem 3,3 h i 30 454 słowa). Dźwięk szedł do
programu tą samą drogą co z filmu. Skrypt: `eval/asr_benchmark.py`
(`fetch`, `run`, `speed`, `report`), pełne wyniki: [eval/results/README.md](eval/results/README.md).

| Konfiguracja | Średni WER (6 zbiorów) | Zebrania AMI | Telekonferencje | Szybkość (× czas rzeczywisty) |
|---|---|---|---|---|
| FastConformer 480 ms, jedno przejście | 17,8 % | 26,4 % | 20,4 % | 23× |
| FastConformer 80 ms (`--fast`), jedno przejście | 16,6 % | 23,8 % | 20,0 % | 9× |
| k2 Zipformer, jedno przejście | 30,0 % | 45,6 % | 51,3 % | 27× |
| FastConformer + Parakeet TDT 0.6B v2 | 11,4 % | 15,2 % | 13,2 % | 7× |
| **FastConformer + Parakeet Ultra (domyślnie)** | **10,6 %** | **13,0 %** | **12,2 %** | 7× |
| FastConformer + Parakeet v2 fp16, karta graficzna (`--gpu`) | 11,2 % | 13,9 % | 13,4 % | 16× |

![Dokładność i szybkość konfiguracji](eval/results/wer_szybkosc.png)

Wnioski (z nich wynikają ustawienia domyślne):

* **Drugie przejście opłaca się najbardziej**: średnio 17,8 → 10,6 % błędnych
  słów (o 40 % mniej), na zebraniach 26,4 → 13,0 %. Kosztuje ok. 3× więcej
  pracy procesora, ale wciąż 7× szybciej niż czas rzeczywisty, więc na żywo
  jest zapas.
* **Parakeet Ultra zamiast v2**: lepszy średnio (10,6 vs 11,4 %) i na 5 z 6
  zbiorów; v2 wygrywa tylko na LibriSpeech other (3,9 vs 4,8 %).
* **Karta graficzna**: v2 fp16 przez DirectML jest 2,3× szybszy niż Ultra na
  procesorze (16× vs 7×) przy prawie tej samej dokładności (11,2 %).
* **Model strumieniowy**: wersja 80 ms myli się trochę rzadziej i pokazuje
  słowa ok. 0,24 s wcześniej, ale liczy 2,6× dłużej; Zipformer jest
  najszybszy i dobry na czytanym tekście (LibriSpeech clean 4,4 %), ale na
  swobodnej rozmowie myli się dwa razy częściej (AMI 45,6 %) – odrzucony.
  Domyślnie FastConformer 480 ms: szybki, a jego błędy i tak poprawia drugie
  przejście.

Szybkość: osobny przebieg na AMI, gdy komputer nic innego nie liczył (Ryzen 5
7600X, 2 wątki; Radeon RX 7900 GRE). WER po normalizacji Whisper (jak w Open
ASR Leaderboard). Na zbiorach niczego nie strojono.

## Dokładność: drugie przejście

Model strumieniowy musi decydować o słowie, słysząc tylko 0,48 s do przodu,
więc na swobodnej rozmowie gubi i myli słowa. Dlatego, tak jak w serwerze
pracy dyplomowej, mowa jest rozpoznawana drugi raz, w całości, modelem
nie-strumieniowym (`src/two_pass.hpp`, `src/refiner.*`):

* **zakończone zdanie**: fragment od końca poprzedniego zdania (przerwa do
  10 s) do końca zdania, z zapasem 1 s i 0,3 s ciszy na brzegach – dzięki temu
  wracają też krótkie wtrącenia („yeah”, „okay”), których model strumieniowy
  nie usłyszał wcale; do zdania należą słowa o środku przed końcem zdania +
  0,4 s, to samo słowo nie jest wydawane dwa razy, a gdy drugi model nic nie
  rozpozna, zostaje tekst pierwszego przejścia;
* **zdanie w trakcie** (na żywo): co ok. 0,9 s dźwięku drugi model słucha
  zdania od początku do „teraz”; na ekranie stoi jego tekst, a słowa zaczęte
  później (oraz w ostatnich 0,15 s, bo słowo może być urwane) dopisuje model
  strumieniowy według czasu słów – bez powtórzeń, choć model strumieniowy
  spóźnia się ok. 0,9 s; gdy dekodowanie trwa długo, odstęp rośnie (co
  najmniej 4× czas dekodowania), więc wolny komputer nie zostaje w tyle.

Pomiar (WER = odsetek błędnych słów, normalizacja Whisper; nagrania spoza
zbiorów, na których cokolwiek strojono; modele porównane na tych samych
nagraniach, bez zmiany ustawień):

| Drugie przejście | Zebrania AMI, 300 wypowiedzi (18 min) | Rozmowa SBCSAE (3 min) | Pominięte słowa (AMI) |
|---|---|---|---|
| brak (tylko FastConformer) | 26,4 % | 8,2 % | 402 |
| Parakeet TDT 0.6B v2, int8, tylko czas zdania | 20,0 % | 5,1 % | 320 |
| Parakeet TDT 0.6B v2, int8, z przerwą przed zdaniem | 15,2 % | 4,5 % | 153 |
| NVIDIA Parakeet Unified 0.6B (nie-strumieniowy), int8 | 15,6 % | 6,3 % | 196 |
| **Parakeet Ultra, int8** (domyślny) | **13,0 %** | **4,1 %** | 128 |
| Parakeet TDT 0.6B v2, fp16, karta graficzna (`--gpu`) | 13,8 % | 4,4 % | 143 |

Szybkość i obciążenie (Ryzen 5 7600X, Radeon RX 7900 GRE):

| | Plik: czas pracy (AMI 18 min) | Na żywo: procesor (% jednego rdzenia) | Na żywo: największe opóźnienie |
|---|---|---|---|
| jedno przejście | 46 s | 16 % | 0,0 s |
| Parakeet Ultra na procesorze | 140 s | 71 % | 0,5 s |
| Parakeet v2 fp16 na karcie (`--gpu`) | 73 s | 40 % | 0,1 s |

Sprawdzone i odrzucone:

* **strumieniowy NVIDIA Parakeet Unified 0.6B** (560 ms) zamiast FastConformer
  w pierwszym przejściu: tekst prawie bez błędów, ale sherpa-onnx dla każdego
  kroku 0,56 s liczy od nowa ok. 6,7 s kontekstu – 2× wolniej niż czas
  rzeczywisty na procesorze, 1,5× na karcie; na żywo się nie nadaje;
* **int8 na karcie graficznej**: DirectML nie przyspiesza modeli int8 (czas
  jak na procesorze), dlatego na kartę osobny model fp16;
* **nowszy ONNX Runtime (1.22) z DirectML**: bez zysku (13,3 zamiast 12,7 s);
  karta przyspiesza głównie enkoder, a dekoder transducera to setki małych
  wywołań, w których DirectML traci na narzucie; podobnie więcej wątków
  procesora (4 zamiast 2: tylko 18 % szybciej, 6: wolniej).

Strumieniowy FastConformer zostaje zawsze na procesorze: jest mały (RTF
0,04), a na DirectML nie wydaje żadnych słów.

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
| `src/pipeline.hpp` | pętla wspólna dla obu wersji: źródło → rozpoznawanie → odbiorcy; koncepty |
| `src/main.cpp` | wersja konsolowa: opcje, Ctrl+C, statystyka |
| `src/gui/gui_main.cpp` | wersja okienkowa: okno Win32, Direct3D 11, czcionka, pętla klatek |
| `src/gui/app.*` | interfejs (ustawienia, tekst, pasek stanu, pomoc, „O programie”) |
| `src/gui/engine.*` | rozpoznawanie w osobnym wątku, stan dla okna |
| `src/gui/dialogs.*` | okna wyboru pliku i katalogu Windows |
| `src/cli.*` | opcje wiersza poleceń (Boost.Program_options), pomoc |
| `src/audio.*`, `src/miniaudio_impl.cpp` | źródła dźwięku (loopback, mikrofon, plik), lista urządzeń |
| `src/sample_queue.hpp` | kolejka próbek między wątkami (Boost.Lockfree) |
| `src/recognizer.*` | obudowa C API sherpa-onnx (RAII), wypowiedzi i ich czas |
| `src/refiner.*` | drugie przejście: model nie-strumieniowy Parakeet (offline C API sherpa-onnx), procesor albo DirectML |
| `src/two_pass.hpp` | `TwoPass<First, Second>`: historia dźwięku, wybór słów zdania, zastępowanie zdań, poprawianie zdania w trakcie |
| `src/subtitles.*` | słowa → bloki napisów, formaty SRT / WebVTT / tekst, zapis |
| `src/timecode.*` | czas napisów (std::chrono), literał `"…"_tc` |
| `src/text.*` | podział na słowa, wielkie litery, łamanie wierszy (ranges) |
| `src/captions.*` | układ napisów na żywo (roll-up, karaoke), niezależny od systemu |
| `src/terminal.*` | wyświetlanie w konsoli |
| `src/overlay.hpp`, `src/overlay_win32.cpp` | napisy na ekranie: okno warstwowe, Direct2D + DirectWrite, własny wątek (`std::jthread`) |
| `src/log.hpp` | komunikaty diagnostyczne |
| `eval/asr_benchmark.py` | porównanie modeli na publicznych zbiorach (WER, szybkość); wyniki w `eval/results/` |
| `cmake/package.cmake`, `package.bat`, `packaging/` | gotowa paczka do pobrania |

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
| **Koncepty** | `SampleSource` (`audio.hpp`), `SpeechRecognizer`, `EventSink`, `ProgressSink` (`pipeline.hpp`; atrapy w `test_pipeline.cpp` spełniają te same koncepty), `WordDecoder` i szablon klasy `TwoPass<SpeechRecognizer First, WordDecoder Second>`, który sam spełnia `SpeechRecognizer` (`two_pass.hpp`), `SubtitleFormat` (`subtitles.hpp`), `std::predicate`, `std::floating_point` w `SampleQueue`, `if constexpr (ProgressSink<…>)` w `report()`, `requires` w `text::join` i `make_handle` |
| **std::expected** | błędy bez wyjątków: `Timecode::parse`, `ModelFiles::find`, `Recognizer::create`, `LiveSource/FileSource::open`, `SubtitleFile::open`, `parse_command_line` |
| **std::variant** | `InputSpec` (loopback / mikrofon / plik), `AnyFormat` (SRT / VTT / tekst), `RecognitionEvent`; `std::visit` z pomocnikiem `overloaded` |
| **std::chrono** | `Timecode` (`hh_mm_ss`, `round`, `floor`), odtwarzanie pliku w tempie rzeczywistym (`sleep_until`), dopełnianie ciszy, `--stop-after`, chowanie napisów na ekranie po ciszy, pomiar opóźnienia i RTF |
| Szablony wariadyczne i wyrażenia złożenia | `log::concat` (`(os << ... << args)`), `dispatch` (`(sinks.handle(e), ...)`), `report`, `overloaded`, `run(…, Sinks&...)` |
| Doskonałe przekazywanie | `log::write/info/…`, `make_handle`, warunek zatrzymania w `run()`, `Engine::read(F&&)` |
| Wątki (dodatkowo) | `std::jthread` + `std::stop_token` (przycisk Stop, okno napisów), `std::stop_callback`, `std::promise` (błąd z wątku okna) |
| Cechy typów i metaprogramowanie | `make_handle` (`std::invoke_result_t`, `std::remove_pointer_t`, `std::is_pointer_v`), `CHandle<T, auto Destroy>`; `static_assert` z `std::is_trivially_copyable_v` w `SampleQueue` |
| Literały | literał użytkownika `"00:01:02,500"_tc` sprawdzany w czasie kompilacji (`consteval`), literały surowe `R"(…)"` w pomocy, `std::chrono_literals` |
| Zakresy i widoki | `text::split_words` (`views::split`, `transform`, `filter`, `ranges::to`), `std::span`, `views::transform(&Word::text)` |
| Porównywanie | `operator<=> = default` w `Timecode`, `Word`, `Cue` |
| Testy jednostkowe | Catch2, `tests/` |
| Biblioteka Boost | Program_options (`cli.cpp`), Lockfree (`sample_queue.hpp`) |

## Testy

57 przypadków testowych (Catch2) w `tests/`:

* `test_timecode` – formatowanie, analiza, literał `_tc` (w tym `static_assert`), porównania;
* `test_text` – słowa, wielkie litery, łamanie wierszy, UTF-8, liczebniki;
* `test_subtitles` – słowa z tokenów BPE, podział na bloki, SRT / VTT / tekst, zapis na bieżąco;
* `test_cli` – opcje, wartości domyślne, komunikaty błędów;
* `test_sample_queue` – kolejność, przepełnienie, producent i konsument w osobnych wątkach;
* `test_handle` – RAII dla uchwytów z C na „udawanej” bibliotece, cechy typów;
* `test_captions` – układ napisów: słowa nie przeskakują, przewijanie wierszy,
  poprawione słowo nie mruga, nowe zdanie od nowego wiersza, karaoke;
* `test_pipeline` – pętla programu z atrapami źródła i rozpoznawania: zdarzenia do
  wszystkich odbiorców, postęp tylko do chętnych, zatrzymanie domyka zdanie;
* `test_two_pass` – drugie przejście z atrapami obu modeli: wybór słów zdania
  bez powtórzeń, historia dźwięku, zastępowanie zdań, słowo z przerwy przed
  zdaniem, pusty wynik zostawia tekst pierwszego przejścia, poprawianie
  zdania w trakcie i dopisywanie tylko nowszych słów strumieniowych;
* `test_integration` – prawdziwy model na nagraniu z jego archiwum (WER < 25 %;
  pomijany, gdy modelu nie pobrano).

```bat
ctest --preset windows-release
build\release\tests\livesubs_tests.exe "[subtitles]"    rem tylko jedna grupa
```

## Ograniczenia (wersja alfa)

* tylko język angielski (model strumieniowy); interpunkcja i wielkie litery
  tylko w tekście drugiego przejścia (najnowsze słowa i tryb `--no-refine`:
  wielkie litery prostą regułą, bez interpunkcji);
* tekst zdania w trakcie może się jeszcze zmienić przy kolejnej poprawce;
* karta graficzna tylko w Windows (DirectML) i tylko w wersji zbudowanej
  przez `build_gpu.bat`;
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
Dear ImGui: MIT (okno oparte na przykładzie `example_win32_directx11`);
Boost: Boost Software License 1.0; Catch2: Boost Software License 1.0; model
NVIDIA FastConformer i NVIDIA Parakeet TDT 0.6B v2: CC BY 4.0 (NVIDIA,
konwersja ONNX: k2-fsa/sherpa-onnx); Parakeet Ultra: CC BY 4.0 (Moondream,
na bazie NVIDIA Parakeet TDT 0.6B v3; konwersja ONNX: k2-fsa/sherpa-onnx);
DirectML (wersja z kartą graficzną): licencja Microsoft;
model k2 Zipformer: Apache-2.0. Modele nie są częścią repozytorium, pobiera je
skrypt `cmake/download_model.cmake`.
