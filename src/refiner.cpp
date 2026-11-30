#include "refiner.hpp"

#include <format>

#include "audio.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

namespace livesubs {

bool directml_available() {
#ifdef _WIN32
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (n == 0 || n == MAX_PATH) return false;
    return std::filesystem::exists(std::filesystem::path{path}.parent_path() / "DirectML.dll");
#else
    return false;
#endif
}

std::filesystem::path refiner_dir(const std::filesystem::path& models, bool gpu) {
    // fp16 tylko z DirectML: procesor (ONNX Runtime CPU) nie liczy tego modelu
    if (gpu && directml_available() && std::filesystem::exists(models / kRefinerModelGpu / "tokens.txt")) {
        return models / kRefinerModelGpu;
    }
    return models / kRefinerModel;
}

namespace {

inline const SherpaOnnxOfflineRecognizer* create_offline(const SherpaOnnxOfflineRecognizerConfig* cfg) {
    return SherpaOnnxCreateOfflineRecognizer(cfg);
}
inline const SherpaOnnxOfflineStream* create_stream(const SherpaOnnxOfflineRecognizer* r) { return SherpaOnnxCreateOfflineStream(r); }
inline void destroy_stream(const SherpaOnnxOfflineStream* s) { SherpaOnnxDestroyOfflineStream(s); }
inline void destroy_result(const SherpaOnnxOfflineRecognizerResult* r) { SherpaOnnxDestroyOfflineRecognizerResult(r); }

}  // namespace

std::expected<Refiner, std::string> Refiner::create(const ModelFiles& files, int threads, const std::string& provider) {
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
    cfg.model_config.provider = provider.c_str();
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
    const auto stream = make_handle<&create_stream, &destroy_stream>(rec_.get());
    if (!stream) return {};
    SherpaOnnxAcceptWaveformOffline(stream.get(), static_cast<int32_t>(kSampleRate), samples.data(),
                                    static_cast<int32_t>(samples.size()));
    SherpaOnnxDecodeOfflineStream(rec_.get(), stream.get());
    const auto result = CHandle<const SherpaOnnxOfflineRecognizerResult, &destroy_result>{
        SherpaOnnxGetOfflineStreamResult(stream.get())};
    if (!result || !result->timestamps || result->count <= 0) return {};
    const std::vector<std::string> tokens(result->tokens_arr, result->tokens_arr + result->count);
    const std::span<const float> times{result->timestamps, static_cast<std::size_t>(result->count)};
    const auto end = Timecode{offset + std::chrono::round<Millis>(Seconds{static_cast<double>(samples.size()) / kSampleRate})};
    return words_from_tokens(tokens, times, offset, end);
}

}  // namespace livesubs
