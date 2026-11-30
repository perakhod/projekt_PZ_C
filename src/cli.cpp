#include "cli.hpp"

#include <format>
#include <sstream>

#include <boost/program_options.hpp>

#include "version.hpp"

namespace livesubs {

namespace po = boost::program_options;

namespace {

po::options_description describe_options() {
    po::options_description general{"Opcje"};
    general.add_options()
        ("help,h", "pokaż tę pomoc i zakończ")
        ("version,V", "pokaż wersję i zakończ")
        ("list-devices,L", "wypisz urządzenia audio (numery dla --device) i zakończ")
        ("source,s", po::value<std::string>()->default_value("loopback"),
            "skąd dźwięk: loopback (to, co gra komputer), mic (mikrofon), file (plik; zob. --input)")
        ("input,i", po::value<std::string>(), "plik audio WAV / MP3 / FLAC (ustawia --source file)")
        ("device,d", po::value<int>(), "numer urządzenia z --list-devices (domyślnie urządzenie domyślne)")
        ("realtime,r", "plik odtwarzaj w tempie rzeczywistym (domyślnie: najszybciej, jak się da)")
        ("model,m", po::value<std::string>(),
            "katalog modelu sherpa-onnx (domyślnie: zmienna LIVESUBS_MODEL albo models/ obok programu)")
        ("fast,F", "szybszy model (wyprzedzenie 80 ms): słowa ok. 0,25 s wcześniej; "
                   "pobranie: cmake -DMODEL=fast -P cmake/download_model.cmake")
        ("no-refine", "bez drugiego przejścia (Parakeet): mniej procesora, ale więcej błędów")
        ("refine-model", po::value<std::string>(), "katalog modelu drugiego przejścia (domyślnie models/ obok "
                                                   "modelu strumieniowego; pobranie: cmake -DMODEL=parakeet -P cmake/download_model.cmake)")
        ("output,o", po::value<std::string>(), "zapisz napisy do pliku (.srt, .vtt lub .txt)")
        ("format,f", po::value<std::string>(), "format pliku: srt, vtt, txt (domyślnie z rozszerzenia)")
        ("threads,t", po::value<int>()->default_value(2), "wątki procesora dla rozpoznawania (1–16)")
        ("gpu,G", "licz na karcie graficznej (DirectML: AMD, NVIDIA, Intel); wymaga sherpa-onnx "
                  "zbudowanego z DirectML (zob. README), inaczej liczy procesor")
        ("pause,p", po::value<double>()->default_value(0.6, "0.6"), "cisza w sekundach kończąca zdanie (0,2–5)")
        ("onset", po::value<int>(), "o ile ms przesunąć słowa wcześniej (domyślnie wartość zmierzona dla modelu)")
        ("max-chars", po::value<int>()->default_value(42), "najwięcej znaków w wierszu napisu (20–80)")
        ("stop-after", po::value<int>(), "zakończ po tylu sekundach (zamiast Ctrl+C)")
        ("overlay,O", "napisy na ekranie (u dołu, na wierzchu wszystkich okien) zamiast w konsoli")
        ("font-size", po::value<int>()->default_value(32), "wielkość liter napisów na ekranie w px (16–96)")
        ("lines", po::value<int>()->default_value(2), "wiersze napisów na ekranie (1–4)")
        ("no-color", "bez kolorów w terminalu")
        ("no-timestamps", "bez czasu przed zdaniami w terminalu")
        ("no-partial", "nie pokazuj zdania w trakcie, tylko gotowe")
        ("verbose,v", "więcej komunikatów diagnostycznych");
    return general;
}

constexpr std::string_view kExamples = R"(Przykłady:
  livesubs                                napisy do dźwięku komputera (np. filmu w przeglądarce)
  livesubs -o film.srt                    to samo i zapis do pliku SubRip
  livesubs --overlay                      napisy na ekranie, na wierzchu filmu (nie w konsoli)
  livesubs --source mic                   napisy do mowy z mikrofonu
  livesubs -i wyklad.mp3 -o wyklad.vtt    plik audio -> napisy WebVTT
  livesubs -L                             lista urządzeń (numery dla --device)

Rozpoznawanie działa lokalnie (bez internetu), model: angielski, strumieniowy.
Zakończenie: Ctrl+C (napisy zapisane do tej pory zostają w pliku).)";

template <typename T>
std::expected<T, std::string> in_range(const po::variables_map& vm, const char* name, T lo, T hi) {
    const auto v = vm[name].as<T>();
    if (v < lo || v > hi) return std::unexpected(std::format("--{}: wartość {} poza zakresem {}–{}", name, v, lo, hi));
    return v;
}

}  // namespace

std::string help_text() {
    std::ostringstream os;
    os << kProjectName << ' ' << kVersion
       << " – napisy na żywo do angielskiej mowy z dźwięku komputera, mikrofonu lub pliku\n\n"
       << "Użycie: livesubs [opcje]\n\n"
       << describe_options() << '\n'
       << kExamples << '\n';
    return os.str();
}

std::expected<Command, std::string> parse_command_line(std::span<const std::string> args) {
    // variables_map dziedziczy po std::map eksportowanej z DLL Boost zbudowanej
    // przed C++20: zamiast contains() (brak w DLL) używane jest count()
    po::variables_map vm;
    try {
        const std::vector<std::string> list(args.begin(), args.end());
        po::store(po::command_line_parser(list).options(describe_options()).run(), vm);
        po::notify(vm);
    } catch (const po::error& e) {
        return std::unexpected(std::format("{} (zob. --help)", e.what()));
    }

    Command cmd;
    if ((vm.count("help") > 0)) { cmd.action = Action::help; return cmd; }
    if ((vm.count("version") > 0)) { cmd.action = Action::version; return cmd; }
    if ((vm.count("list-devices") > 0)) { cmd.action = Action::list_devices; return cmd; }

    auto& o = cmd.options;
    std::optional<std::size_t> device;
    if ((vm.count("device") > 0)) {
        const auto d = vm["device"].as<int>();
        if (d < 0) return std::unexpected(std::string{"--device: numer nie może być ujemny"});
        device = static_cast<std::size_t>(d);
    }
    auto source = vm["source"].as<std::string>();
    if ((vm.count("input") > 0)) {
        if (!vm["source"].defaulted() && source != "file") {
            return std::unexpected(std::format("--input podaje plik, a --source to '{}'", source));
        }
        source = "file";
    }
    if (source == "loopback") {
        o.input = LoopbackInput{device};
    } else if (source == "mic") {
        o.input = MicrophoneInput{device};
    } else if (source == "file") {
        if (!(vm.count("input") > 0)) return std::unexpected(std::string{"--source file wymaga --input PLIK"});
        o.input = FileInput{vm["input"].as<std::string>(), (vm.count("realtime") > 0)};
    } else {
        return std::unexpected(std::format("--source: nieznane źródło '{}' (loopback, mic, file)", source));
    }

    if ((vm.count("model") > 0)) o.model_dir = vm["model"].as<std::string>();
    if ((vm.count("output") > 0)) o.output = vm["output"].as<std::string>();
    if ((vm.count("format") > 0)) {
        o.format = vm["format"].as<std::string>();
        if (auto f = format_from_name(*o.format); !f) return std::unexpected(f.error());
    }
    if (o.output && !o.format) {
        if (auto f = format_from_path(*o.output); !f) return std::unexpected(f.error());
    }

    const auto threads = in_range(vm, "threads", 1, 16);
    if (!threads) return std::unexpected(threads.error());
    o.threads = *threads;
    const auto pause = in_range(vm, "pause", 0.2, 5.0);
    if (!pause) return std::unexpected(pause.error());
    o.pause = *pause;
    const auto chars = in_range(vm, "max-chars", 20, 80);
    if (!chars) return std::unexpected(chars.error());
    o.limits.max_line_chars = static_cast<std::size_t>(*chars);
    if ((vm.count("onset") > 0)) {
        const auto onset = in_range(vm, "onset", -2000, 2000);
        if (!onset) return std::unexpected(onset.error());
        o.onset_ms = *onset;
    }

    const auto font = in_range(vm, "font-size", 16, 96);
    if (!font) return std::unexpected(font.error());
    o.font_px = *font;
    const auto lines = in_range(vm, "lines", 1, 4);
    if (!lines) return std::unexpected(lines.error());
    o.overlay_lines = *lines;
    o.overlay = vm.count("overlay") > 0;
    o.fast = vm.count("fast") > 0;
    o.gpu = vm.count("gpu") > 0;
    o.refine = vm.count("no-refine") == 0;
    if (vm.count("refine-model") > 0) o.refine_model = vm["refine-model"].as<std::string>();
    if (o.fast && o.model_dir) return std::unexpected(std::string{"--fast wybiera model sam; nie łącz z --model"});

    if (vm.count("stop-after") > 0) {
        const auto sec = in_range(vm, "stop-after", 1, 24 * 3600);
        if (!sec) return std::unexpected(sec.error());
        o.stop_after = std::chrono::seconds{*sec};
    }

    o.color = !(vm.count("no-color") > 0);
    o.timestamps = !(vm.count("no-timestamps") > 0);
    o.partial = !(vm.count("no-partial") > 0);
    o.verbose = (vm.count("verbose") > 0);
    return cmd;
}

}  // namespace livesubs
