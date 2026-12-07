#include "recognizer.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <format>
#include <ranges>

#include "audio.hpp"
#include "text.hpp"

#include <windows.h>

namespace livesubs {

namespace {

namespace fs = std::filesystem;

/** Plik pasujący do wzorca nazwa*.onnx w katalogu; wersja int8 ma pierwszeństwo. */
std::optional<fs::path> find_onnx(const fs::path& dir, std::string_view stem) {
    std::vector<fs::path> found;
    for (const auto& entry : fs::directory_iterator(dir)) {
        const auto name = entry.path().filename().string();
        if (entry.is_regular_file() && name.starts_with(stem) && name.ends_with(".onnx")) found.push_back(entry.path());
    }
    if (found.empty()) return std::nullopt;
    std::ranges::sort(found, std::ranges::greater{}, [](const fs::path& p) {
        return p.filename().string().contains("int8");  // int8 przed float
    });
    return found.front();
}

inline const SherpaOnnxOnlineRecognizer* create_recognizer(const SherpaOnnxOnlineRecognizerConfig* cfg) {
    return SherpaOnnxCreateOnlineRecognizer(cfg);
}
inline const SherpaOnnxOnlineStream* create_stream(const SherpaOnnxOnlineRecognizer* rec) {
    return SherpaOnnxCreateOnlineStream(rec);
}

inline void destroy_result(const SherpaOnnxOnlineRecognizerResult* r) { SherpaOnnxDestroyOnlineRecognizerResult(r); }

constexpr float kTailSilence = 0.8f;
/** Zerowanie strumienia: po tylu sekundach bez nowych słów albo przy tylu tokenach. */
constexpr Millis kResetSilence{2000};
constexpr std::size_t kResetTokens = 3000;

}  // namespace

std::expected<ModelFiles, std::string> ModelFiles::find(const fs::path& dir) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) {
        return std::unexpected(std::format(
            "nie ma katalogu modelu '{}'. Pobierz modele: pobierz_modele.bat (gotowa paczka) albo cmake -P cmake/download_model.cmake (źródła) "
            "albo wskaż katalog opcją --model", dir.string()));
    }
    ModelFiles m;
    const auto encoder = find_onnx(dir, "encoder");
    const auto decoder = find_onnx(dir, "decoder");
    const auto joiner = find_onnx(dir, "joiner");
    if (!encoder || !decoder || !joiner || !fs::exists(dir / "tokens.txt")) {
        return std::unexpected(std::format(
            "w '{}' brakuje plików modelu transducer (encoder*.onnx, decoder*.onnx, joiner*.onnx, tokens.txt)",
            dir.string()));
    }
    m.encoder = *encoder;
    m.decoder = *decoder;
    m.joiner = *joiner;
    m.tokens = dir / "tokens.txt";
    m.name = fs::absolute(dir).filename().string();
    return m;
}

fs::path default_model_dir() {
    if (const char* env = std::getenv("LIVESUBS_MODEL"); env && *env) return env;
    fs::path exe_dir = fs::current_path();
    wchar_t buf[MAX_PATH];
    if (const auto n = GetModuleFileNameW(nullptr, buf, MAX_PATH); n > 0 && n < MAX_PATH) exe_dir = fs::path{buf}.parent_path();
    for (const auto& base : {fs::current_path(), exe_dir, exe_dir / "..", exe_dir / ".." / ".."}) {
        const auto candidate = base / "models" / kDefaultModel;
        std::error_code ec;
        if (fs::exists(candidate / "tokens.txt", ec)) return fs::weakly_canonical(candidate, ec);
    }
    return fs::path{"models"} / kDefaultModel;
}

Millis default_onset(std::string_view model_name) {
    const bool fastconformer = model_name.contains("fast-conformer") || model_name.contains("fastconformer");
    if (fastconformer && model_name.contains("-80ms")) return Millis{375};
    if (fastconformer) return Millis{410};
    if (model_name.contains("zipformer")) return Millis{350};
    return Millis{0};
}

std::string FinalUtterance::text() const {
    return text::join(words | std::views::transform(&Word::text), " ");
}

std::optional<double> json_number(std::string_view json, std::string_view key) {
    const auto quoted = std::format("\"{}\"", key);
    auto pos = json.find(quoted);
    if (pos == std::string_view::npos) return std::nullopt;
    pos = json.find(':', pos + quoted.size());
    if (pos == std::string_view::npos) return std::nullopt;
    ++pos;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) ++pos;
    double value = 0;
    const auto [end, ec] = std::from_chars(json.data() + pos, json.data() + json.size(), value);
    if (ec != std::errc{}) return std::nullopt;
    return value;
}

Recognizer::Recognizer(RecognizerHandle rec, StreamHandle stream, Millis onset, Millis max_utterance)
    : rec_{std::move(rec)}, stream_{std::move(stream)}, onset_{onset}, max_utterance_{max_utterance} {}

std::expected<Recognizer, std::string> Recognizer::create(const RecognizerOptions& options) {
    // napisy z konfiguracji muszą żyć do końca tworzenia rozpoznawania
    const auto encoder = options.model.encoder.string();
    const auto decoder = options.model.decoder.string();
    const auto joiner = options.model.joiner.string();
    const auto tokens = options.model.tokens.string();

    SherpaOnnxOnlineRecognizerConfig cfg{};
    cfg.feat_config.sample_rate = static_cast<int32_t>(kSampleRate);
    cfg.feat_config.feature_dim = 80;
    cfg.model_config.transducer.encoder = encoder.c_str();
    cfg.model_config.transducer.decoder = decoder.c_str();
    cfg.model_config.transducer.joiner = joiner.c_str();
    cfg.model_config.tokens = tokens.c_str();
    cfg.model_config.num_threads = options.threads;
    cfg.model_config.provider = "cpu";
    cfg.decoding_method = "greedy_search";
    cfg.max_active_paths = 4;
    cfg.enable_endpoint = 1;
    // koniec wypowiedzi: `pause` s ciszy po słowach. Najdłuższą wypowiedź pilnuje
    // collect() (reguła 3 biblioteki po przekroczeniu zgłaszałaby koniec przy
    // każdym kawałku dźwięku, bo strumień nie jest zerowany na pauzach)
    cfg.rule1_min_trailing_silence = 2.4f;
    cfg.rule2_min_trailing_silence = options.pause;
    cfg.rule3_min_utterance_length = 1e6f;

    auto rec = make_handle<&create_recognizer, &detail::destroy_recognizer>(&cfg);
    if (!rec) {
        return std::unexpected(std::format("sherpa-onnx nie wczytał modelu z '{}' (uszkodzone pliki?)",
                                           options.model.encoder.parent_path().string()));
    }
    auto stream = make_handle<&create_stream, &detail::destroy_stream>(rec.get());
    if (!stream) return std::unexpected(std::string{"nie można utworzyć strumienia rozpoznawania"});
    return Recognizer{std::move(rec), std::move(stream), options.onset,
                      std::chrono::round<Millis>(Seconds{options.max_utterance})};
}

void Recognizer::accept(std::span<const float> samples) {
    if (samples.empty()) return;
    SherpaOnnxOnlineStreamAcceptWaveform(stream_.get(), static_cast<int32_t>(kSampleRate), samples.data(),
                                         static_cast<int32_t>(samples.size()));
    samples_ += samples.size();
}

Timecode Recognizer::audio_time() const {
    return Timecode::from_seconds(static_cast<double>(samples_) / kSampleRate);
}

std::vector<RecognitionEvent> Recognizer::poll() {
    std::vector<RecognitionEvent> out;
    collect(out, false);
    return out;
}

std::vector<RecognitionEvent> Recognizer::finish() {
    const std::vector<float> silence(static_cast<std::size_t>(kTailSilence * kSampleRate), 0.0f);
    accept(silence);
    SherpaOnnxOnlineStreamInputFinished(stream_.get());
    std::vector<RecognitionEvent> out;
    collect(out, true);
    return out;
}

void Recognizer::collect(std::vector<RecognitionEvent>& out, bool final) {
    while (SherpaOnnxIsOnlineStreamReady(rec_.get(), stream_.get())) {
        SherpaOnnxDecodeOnlineStream(rec_.get(), stream_.get());
    }
    const bool endpoint = final || SherpaOnnxOnlineStreamIsEndpoint(rec_.get(), stream_.get()) != 0;

    const auto* r = SherpaOnnxGetOnlineStreamResult(rec_.get(), stream_.get());
    const auto result = CHandle<const SherpaOnnxOnlineRecognizerResult, &destroy_result>{r};
    const auto count = (r && r->timestamps) ? static_cast<std::size_t>(r->count) : std::size_t{0};
    if (count < emitted_) emitted_ = 0;  // strumień wyzerowany
    if (count != last_count_) {
        last_count_ = count;
        last_change_ = audio_time();
    }

    // słowa od ostatniej wydanej wypowiedzi; czasy tokenów liczone od początku
    // odcinka strumienia (start_time), przesunięte o opóźnienie modelu
    std::vector<Word> words;
    if (count > emitted_) {
        const double start = r->json ? json_number(r->json, "start_time").value_or(0.0) : 0.0;
        const std::vector<std::string> tokens(r->tokens_arr + emitted_, r->tokens_arr + count);
        const std::span<const float> times{r->timestamps + emitted_, count - emitted_};
        words = words_from_tokens(tokens, times, std::chrono::round<Millis>(Seconds{start}) - onset_, audio_time());
    }
    const bool too_long = !words.empty() && words.back().end - words.front().start > max_utterance_;

    if ((endpoint || too_long) && !words.empty()) {
        out.emplace_back(FinalUtterance{std::move(words)});
        emitted_ = count;
        last_partial_.clear();
    } else if (!words.empty()) {
        auto partial = FinalUtterance{words}.text();
        if (partial != last_partial_) {
            last_partial_ = partial;
            out.emplace_back(PartialText{std::move(partial), std::move(words)});
        }
    }

    // Strumień jest zerowany tylko w długiej ciszy, gdy wszystko wydano: zerowanie
    // na każdej pauzie (jak w przykładach sherpa-onnx) czyści też stan modelu i
    // dźwięk już przeczytany z wyprzedzeniem, więc słowa zaczęte tuż po pauzie
    // ginęły ("connect her parent | for ever with" -> "with").
    if (!final && emitted_ == count && count > 0 &&
        (audio_time() - last_change_ > kResetSilence || count > kResetTokens)) {
        SherpaOnnxOnlineStreamReset(rec_.get(), stream_.get());
        emitted_ = last_count_ = 0;
    }
}


// ── drugie przejście ─────────────────────────────────────────────────────────

namespace {

inline const SherpaOnnxOfflineRecognizer* create_offline(const SherpaOnnxOfflineRecognizerConfig* cfg) {
    return SherpaOnnxCreateOfflineRecognizer(cfg);
}
inline const SherpaOnnxOfflineStream* create_offline_stream(const SherpaOnnxOfflineRecognizer* r) { return SherpaOnnxCreateOfflineStream(r); }
inline void destroy_offline_stream(const SherpaOnnxOfflineStream* s) { SherpaOnnxDestroyOfflineStream(s); }
inline void destroy_offline_result(const SherpaOnnxOfflineRecognizerResult* r) { SherpaOnnxDestroyOfflineRecognizerResult(r); }

}  // namespace

std::expected<Refiner, std::string> Refiner::create(const ModelFiles& files, int threads) {
    const auto encoder = files.encoder.string();
    const auto decoder = files.decoder.string();
    const auto joiner = files.joiner.string();
    const auto tokens = files.tokens.string();

    SherpaOnnxOfflineRecognizerConfig cfg{};
    cfg.feat_config.sample_rate = static_cast<int32_t>(kSampleRate);
    cfg.feat_config.feature_dim = 80;
    cfg.model_config.transducer.encoder = encoder.c_str();
    cfg.model_config.transducer.decoder = decoder.c_str();
    cfg.model_config.transducer.joiner = joiner.c_str();
    cfg.model_config.tokens = tokens.c_str();
    cfg.model_config.num_threads = threads;
    cfg.model_config.provider = "cpu";
    cfg.model_config.model_type = "nemo_transducer";
    cfg.decoding_method = "greedy_search";

    auto rec = make_handle<&create_offline, &detail::destroy_offline>(&cfg);
    if (!rec) {
        return std::unexpected(std::format("sherpa-onnx nie wczytał modelu drugiego przejścia z '{}'",
                                           files.encoder.parent_path().string()));
    }
    return Refiner{std::move(rec)};
}

std::vector<Word> Refiner::decode(std::span<const float> samples, Millis offset) const {
    if (samples.size() < kSampleRate / 10) return {};
    const auto stream = make_handle<&create_offline_stream, &destroy_offline_stream>(rec_.get());
    if (!stream) return {};
    SherpaOnnxAcceptWaveformOffline(stream.get(), static_cast<int32_t>(kSampleRate), samples.data(),
                                    static_cast<int32_t>(samples.size()));
    SherpaOnnxDecodeOfflineStream(rec_.get(), stream.get());
    const auto result = CHandle<const SherpaOnnxOfflineRecognizerResult, &destroy_offline_result>{
        SherpaOnnxGetOfflineStreamResult(stream.get())};
    if (!result || !result->timestamps || result->count <= 0) return {};
    const std::vector<std::string> tokens(result->tokens_arr, result->tokens_arr + result->count);
    const std::span<const float> times{result->timestamps, static_cast<std::size_t>(result->count)};
    const auto end = Timecode{offset + std::chrono::round<Millis>(Seconds{static_cast<double>(samples.size()) / kSampleRate})};
    return words_from_tokens(tokens, times, offset, end);
}

// ── oba modele ───────────────────────────────────────────────────────────────

std::expected<Models, std::string> load_models(const ModelOptions& o) {
    auto files = ModelFiles::find(o.model_dir);
    if (!files) return std::unexpected(files.error());
    const auto onset = o.onset.value_or(default_onset(files->name));
    auto first = Recognizer::create({*files, o.threads, o.pause, 20.0f, onset});
    if (!first) return std::unexpected(first.error());
    Models m{std::move(*first), std::nullopt, files->name, {}, onset, {}};
    if (!o.refine) return m;

    const auto dir = o.refine_dir.value_or(o.model_dir.parent_path() / kRefinerModel);
    auto rf = ModelFiles::find(dir);
    if (!rf) {
        m.note = std::format("bez drugiego przejścia (więcej błędów): brak modelu {}; pobierz: pobierz_modele.bat "
                             "(gotowa paczka) albo cmake -DMODEL=parakeet -P cmake/download_model.cmake", dir.string());
        return m;
    }
    auto second = Refiner::create(*rf, o.threads);
    if (!second) return std::unexpected(second.error());
    m.second.emplace(std::move(*second));
    m.second_name = rf->name;
    return m;
}

}  // namespace livesubs
