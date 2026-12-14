// Test integracyjny: prawdziwy model na nagraniach dołączonych do jego archiwum
// (test_wavs/ i trans.txt). Pomijany, gdy modelu nie pobrano
// (cmake -P cmake/download_model.cmake) i nie ustawiono LIVESUBS_MODEL.
#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#include "audio/audio.hpp"
#include "recognition/recognizer.hpp"
#include "subtitles/text.hpp"

using namespace livesubs;
namespace fs = std::filesystem;

namespace {

fs::path model_dir() {
    if (const char* env = std::getenv("LIVESUBS_MODEL"); env && *env) return env;
    return fs::path{LIVESUBS_SOURCE_DIR} / "models" / "sherpa-onnx-nemo-streaming-fast-conformer-transducer-en-480ms-int8";
}

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

/** Odległość edycyjna na słowach (do WER). */
std::size_t edit_distance(const std::vector<std::string>& a, const std::vector<std::string>& b) {
    std::vector<std::size_t> prev(b.size() + 1), cur(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j) prev[j] = j;
    for (std::size_t i = 1; i <= a.size(); ++i) {
        cur[0] = i;
        for (std::size_t j = 1; j <= b.size(); ++j) {
            cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1)});
        }
        std::swap(prev, cur);
    }
    return prev[b.size()];
}

}  // namespace

// rozpoznanie nagrań testowych modelu
TEST_CASE("recognises the model's test recordings", "[integration]") {
    const auto dir = model_dir();
    if (!fs::exists(dir / "tokens.txt") || !fs::exists(dir / "test_wavs" / "trans.txt")) {
        SKIP("brak modelu w " << dir.string());
    }
    auto files = ModelFiles::find(dir);
    REQUIRE(files.has_value());
    auto recognizer = Recognizer::create({*files, 2, 0.6f, 20.0f, default_onset(files->name)});
    REQUIRE(recognizer.has_value());

    // trans.txt: "<nazwa pliku> <tekst>" w kolejnych wierszach
    std::ifstream trans{dir / "test_wavs" / "trans.txt"};
    std::string first_line;
    std::getline(trans, first_line);
    const auto space = first_line.find(' ');
    REQUIRE(space != std::string::npos);
    const auto wav = dir / "test_wavs" / first_line.substr(0, space);
    const auto reference = text::split_words(lower(first_line.substr(space + 1)));

    auto source = FileSource::open({wav, false});
    REQUIRE(source.has_value());
    std::vector<float> buf(kSampleRate / 10);
    std::vector<std::string> hyp;
    auto take = [&](const std::vector<RecognitionEvent>& events) {
        for (const auto& e : events) {
            if (const auto* f = std::get_if<FinalUtterance>(&e)) {
                for (const auto& w : f->words) {
                    hyp.push_back(lower(w.text));
                    CHECK(w.start <= w.end);
                }
            }
        }
    };
    while (!source->finished()) {
        const auto n = source->read(buf);
        recognizer->accept(std::span{buf}.first(n));
        take(recognizer->poll());
    }
    take(recognizer->finish());

    // znaki interpunkcyjne i wielkość liter w transkrypcji nie są błędem
    auto clean = [](std::vector<std::string> words) {
        for (auto& w : words) std::erase_if(w, [](char c) { return !std::isalnum(static_cast<unsigned char>(c)) && c != '\''; });
        std::erase_if(words, [](const std::string& w) { return w.empty(); });
        return words;
    };
    const auto ref = clean(reference);
    const auto out = clean(hyp);
    const double wer = static_cast<double>(edit_distance(ref, out)) / static_cast<double>(ref.size());
    INFO("wzorzec:  " << text::join(ref, " "));
    INFO("wynik:    " << text::join(out, " "));
    CHECK(wer < 0.25);
    CHECK(recognizer->audio_time().seconds() > source->duration().count());  // + 0,8 s ciszy na końcu
}
