#include "app.hpp"

#include <algorithm>
#include <format>
#include <fstream>

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include "captions.hpp"
#include "dialogs.hpp"
#include "recognizer.hpp"
#include "refiner.hpp"
#include "text.hpp"
#include "version.hpp"

namespace livesubs::gui {

namespace {

const ImVec4 kGray{0.62f, 0.64f, 0.70f, 1.0f};
const ImVec4 kGreen{0.36f, 0.80f, 0.45f, 1.0f};
const ImVec4 kYellow{0.95f, 0.78f, 0.30f, 1.0f};
const ImVec4 kRed{0.95f, 0.40f, 0.40f, 1.0f};
const ImVec4 kBlue{0.45f, 0.65f, 1.0f, 1.0f};
const ImVec4 kLive{0.80f, 0.82f, 0.88f, 1.0f};       // zdanie w trakcie
const ImVec4 kHighlight{1.0f, 0.84f, 0.28f, 1.0f};  // najnowsze słowa (karaoke)

/** Znak „(?)” z podpowiedzią: pomoc dostępna wprost w oknie. */
void help_marker(const char* text) {
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

/** Punkt listy z zawijaniem wierszy (BulletText nie zawija). */
void bullet(const char* text) {
    ImGui::Bullet();
    ImGui::SameLine();
    ImGui::TextWrapped("%s", text);
}

/**
 * Zdanie w trakcie słowo po słowie: najnowsze słowa żółte, w ciągu 0,7 s
 * gasną do koloru zdania w trakcie (karaoke); wiersze zawijane ręcznie, bo
 * każde słowo ma własny kolor.
 */
void karaoke_line(const std::vector<CaptionWord>& words) {
    const auto now = SteadyClock::now();
    const float space = ImGui::CalcTextSize(" ").x;
    const float avail = ImGui::GetContentRegionAvail().x;
    float x = 0.0f;
    for (std::size_t i = 0; i < words.size(); ++i) {
        const float w = ImGui::CalcTextSize(words[i].text.c_str()).x;
        if (i > 0) {
            if (x + space + w <= avail) {
                ImGui::SameLine(0.0f, space);
                x += space;
            } else {
                x = 0.0f;  // nowy wiersz
            }
        }
        const float h = highlight(words[i].appeared, now);
        const ImVec4 c{kLive.x + (kHighlight.x - kLive.x) * h, kLive.y + (kHighlight.y - kLive.y) * h,
                       kLive.z + (kHighlight.z - kLive.z) * h, 1.0f};
        ImGui::TextColored(c, "%s", words[i].text.c_str());
        x += w;
    }
}

ImVec4 state_color(EngineState s) {
    switch (s) {
        case EngineState::idle: return kGray;
        case EngineState::loading:
        case EngineState::finishing: return kYellow;
        case EngineState::running: return kGreen;
        case EngineState::finished: return kBlue;
        case EngineState::failed: return kRed;
    }
    return kGray;
}

}  // namespace

App::App(HWND hwnd, float scale, std::optional<std::filesystem::path> start_file) : hwnd_{hwnd}, scale_{scale} {
    model_dir_ = default_model_dir().string();
    find_models();
    refresh_devices();
    if (start_file) {
        source_ = 2;
        file_path_ = start_file->string();
        realtime_ = true;  // jak odtwarzanie: tekst pojawia się w tempie mowy
        autostart_ = true;
    }
}

void App::refresh_devices() {
    devices_error_.clear();
    if (auto p = list_devices(DeviceKind::playback)) playback_ = std::move(*p); else devices_error_ = p.error();
    if (auto c = list_devices(DeviceKind::capture)) capture_ = std::move(*c); else devices_error_ = c.error();
    device_ = -1;
}

std::string model_label(std::string_view dir_name) {
    if (dir_name.contains("fast-conformer") && dir_name.contains("-80ms")) return "FastConformer 80 ms – szybszy";
    if (dir_name.contains("fast-conformer") && dir_name.contains("-480ms")) return "FastConformer 480 ms – domyślny";
    if (dir_name.contains("fast-conformer") && dir_name.contains("-1040ms")) return "FastConformer 1040 ms – wolniejszy";
    if (dir_name.contains("zipformer")) return "Zipformer";
    return std::string{dir_name};
}

void App::find_models() {
    models_.clear();
    std::error_code ec;
    const auto root = std::filesystem::path{model_dir_}.parent_path();
    for (const auto& entry : std::filesystem::directory_iterator(root, ec)) {
        // tylko modele strumieniowe; Parakeet (drugie przejście) nie na tę listę
        const auto name = entry.path().filename().string();
        if (!name.contains("streaming") || name.contains("non-streaming")) continue;
        if (entry.is_directory(ec) && std::filesystem::exists(entry.path() / "tokens.txt", ec)) {
            models_.emplace_back(model_label(entry.path().filename().string()), entry.path().string());
        }
    }
    // domyślny pierwszy, potem szybszy, potem reszta
    std::ranges::sort(models_, {}, [](const auto& m) {
        return m.first.contains("domyślny") ? 0 : m.first.contains("szybszy") ? 1 : 2;
    });
}

void App::check_model() {
    if (model_checked_ == model_dir_) return;  // sprawdzane tylko po zmianie ścieżki, nie co klatkę
    model_checked_ = model_dir_;
    const auto found = ModelFiles::find(model_dir_);
    model_status_ = found ? std::string{} : found.error();
}

// ── klatka ───────────────────────────────────────────────────────────────────

void App::frame() {
    if (ImGui::Shortcut(ImGuiKey_F1, ImGuiInputFlags_RouteGlobal)) show_help_ = true;
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S, ImGuiInputFlags_RouteGlobal)) save_subtitles();

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    constexpr ImGuiWindowFlags kMain = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                       ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar |
                                       ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("LiveSubs", nullptr, kMain);
    menu_bar();

    const float status_h = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
    ImGui::BeginChild("settings", ImVec2(390.0f * scale_, -status_h), ImGuiChildFlags_Borders);
    settings_panel();
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("transcript", ImVec2(0, -status_h), ImGuiChildFlags_Borders);
    transcript_panel();
    ImGui::EndChild();
    status_bar();
    ImGui::End();

    help_window();
    about_window();

    if (autostart_) {  // po pierwszej klatce: okno już widać
        autostart_ = false;
        check_model();
        if (model_status_.empty()) start();
    }
}

void App::menu_bar() {
    if (!ImGui::BeginMenuBar()) return;
    if (ImGui::BeginMenu("Plik")) {
        if (ImGui::MenuItem("Zapisz napisy…", "Ctrl+S")) save_subtitles();
        if (ImGui::MenuItem("Kopiuj cały tekst")) copy_text();
        if (ImGui::MenuItem("Wyczyść tekst")) engine_.clear();
        ImGui::Separator();
        if (ImGui::MenuItem("Zakończ", "Alt+F4")) PostMessageW(hwnd_, WM_CLOSE, 0, 0);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Pomoc")) {
        if (ImGui::MenuItem("Jak używać", "F1")) show_help_ = true;
        if (ImGui::MenuItem("O programie")) show_about_ = true;
        ImGui::EndMenu();
    }
    ImGui::EndMenuBar();
}

void App::settings_panel() {
    const bool busy = engine_.busy();
    ImGui::BeginDisabled(busy);  // ustawień nie zmienia się w trakcie

    ImGui::SeparatorText("Źródło dźwięku");
    ImGui::RadioButton("Dźwięk komputera", &source_, 0);
    help_marker("To, co gra komputer: film w przeglądarce (np. YouTube), odtwarzacz, rozmowa wideo. "
                "Przechwytywane bez kabli i mikrofonu (Windows WASAPI loopback).");
    ImGui::RadioButton("Mikrofon", &source_, 1);
    ImGui::RadioButton("Plik audio", &source_, 2);
    help_marker("WAV, MP3 albo FLAC. Domyślnie rozpoznawany najszybciej, jak się da (ok. 20× szybciej niż "
                "czas trwania); z opcją „w tempie odtwarzania” tak, jakby był odtwarzany.");

    const float button_w = ImGui::CalcTextSize("Wybierz…").x + ImGui::GetStyle().FramePadding.x * 2;
    if (source_ < 2) {
        const auto& list = source_ == 0 ? playback_ : capture_;
        if (device_ >= static_cast<int>(list.size())) device_ = -1;
        const std::string preview = device_ < 0 ? "Urządzenie domyślne" : list[static_cast<std::size_t>(device_)].name;
        ImGui::SetNextItemWidth(-button_w - ImGui::GetStyle().ItemSpacing.x);
        if (ImGui::BeginCombo("##device", preview.c_str())) {
            if (ImGui::Selectable("Urządzenie domyślne", device_ < 0)) device_ = -1;
            for (const auto& d : list) {
                const auto label = std::format("{}{}##{}", d.name, d.is_default ? "  (domyślne)" : "", d.index);
                if (ImGui::Selectable(label.c_str(), device_ == static_cast<int>(d.index))) device_ = static_cast<int>(d.index);
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Odśwież", ImVec2(button_w, 0))) refresh_devices();
        if (!devices_error_.empty()) ImGui::TextColored(kRed, "%s", devices_error_.c_str());
    } else {
        ImGui::SetNextItemWidth(-button_w - ImGui::GetStyle().ItemSpacing.x);
        ImGui::InputTextWithHint("##file", "ścieżka do pliku", &file_path_);
        ImGui::SameLine();
        if (ImGui::Button("Wybierz…", ImVec2(button_w, 0))) {
            if (const auto p = choose_audio_file(hwnd_)) file_path_ = p->string();
        }
        ImGui::Checkbox("W tempie odtwarzania", &realtime_);
    }

    ImGui::SeparatorText("Model rozpoznawania");
    ImGui::SetNextItemWidth(-button_w - ImGui::GetStyle().ItemSpacing.x);
    const auto current = model_label(std::filesystem::path{model_dir_}.filename().string());
    if (ImGui::BeginCombo("##model", current.c_str())) {
        for (const auto& [label, path] : models_) {
            if (ImGui::Selectable(label.c_str(), path == model_dir_)) model_dir_ = path;
            ImGui::SetItemTooltip("%s", path.c_str());
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button("Inny…", ImVec2(button_w, 0))) {
        if (const auto p = choose_folder(hwnd_, model_dir_)) {
            model_dir_ = p->string();
            find_models();
        }
    }
    help_marker("Domyślny (480 ms): dokładniejszy na wyraźnie czytanym tekście. Szybszy (80 ms): słowa pojawiają "
                "się ok. 0,25 s wcześniej, na swobodnej rozmowie myli się nawet rzadziej, ale zużywa więcej "
                "procesora. Pobranie szybszego: cmake -DMODEL=fast -P cmake/download_model.cmake");
    check_model();
    if (model_status_.empty()) {
        ImGui::TextColored(kGreen, "Model gotowy (angielski, strumieniowy)");
    } else {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(kRed, "%s", model_status_.c_str());
        ImGui::PopTextWrapPos();
    }

    ImGui::SeparatorText("Rozpoznawanie");
    refine_available_ = std::filesystem::exists(std::filesystem::path{model_dir_}.parent_path() / kRefinerModel / "tokens.txt");
    ImGui::BeginDisabled(!refine_available_);
    bool refine = refine_ && refine_available_;
    if (ImGui::Checkbox("Dokładniejsze napisy (Parakeet)", &refine)) refine_ = refine;
    ImGui::EndDisabled();
    help_marker("Drugie przejście jak w pracy dyplomowej: mowa jest rozpoznawana jeszcze raz dokładniejszym "
                "modelem Parakeet Ultra (NVIDIA Parakeet dotrenowany przez Moondream). Zdanie w trakcie jest "
                "poprawiane co ok. 1 s, zakończone – w całości po pauzie; najnowsze słowa dopisuje szybki model. "
                "Błędów prawie o połowę mniej (zebrania AMI: 13 zamiast 26 %), z interpunkcją i wielkimi literami. "
                "Model ok. 490 MB: cmake -DMODEL=parakeet -P cmake/download_model.cmake");
    if (!refine_available_) ImGui::TextColored(kYellow, "Brak modelu Parakeet (zob. „?”)");
    ImGui::BeginDisabled(!refine_available_ || !gpu_available_);
    bool gpu = gpu_ && gpu_available_;
    if (ImGui::Checkbox("Karta graficzna (DirectML)", &gpu)) gpu_ = gpu;
    ImGui::EndDisabled();
    help_marker(gpu_available_
                    ? "Drugie przejście (Parakeet) liczone na karcie graficznej: procesor zostaje wolny dla filmu, "
                      "poprawki pojawiają się szybciej. Działa z kartami AMD, NVIDIA i Intel (DirectML)."
                    : "Ta wersja programu jest zbudowana z sherpa-onnx bez DirectML, więc liczy tylko procesor. "
                      "Wersję z kartą graficzną buduje się według README (sekcja „Karta graficzna”).");
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.55f);
    ImGui::SliderFloat("Pauza kończąca zdanie", &pause_, 0.2f, 2.0f, "%.1f s");
    help_marker("Po tylu sekundach ciszy zdanie uznaje się za zakończone. Krócej: zdania szybciej się "
                "zamykają, ale częściej są dzielone w połowie.");
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.55f);
    ImGui::SliderInt("Wątki procesora", &threads_, 1, 8);
    help_marker("Zwykle wystarczą 2. Więcej pomaga tylko na wolnym komputerze.");

    ImGui::SeparatorText("Napisy na ekranie");
    ImGui::Checkbox("Pokazuj napisy na ekranie", &overlay_);
    help_marker("Pasek z napisami u dołu ekranu, nad wszystkimi oknami (także nad filmem na pełnym ekranie). "
                "Mysz przechodzi przez niego, więc film obsługuje się normalnie.");
    ImGui::BeginDisabled(!overlay_);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.55f);
    ImGui::SliderInt("Wielkość liter", &font_px_, 16, 96, "%d px");
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.55f);
    ImGui::SliderInt("Wiersze", &lines_, 1, 4);
    ImGui::EndDisabled();

    ImGui::EndDisabled();

    ImGui::Dummy(ImVec2(0, ImGui::GetStyle().ItemSpacing.y * 2));
    const ImVec2 big{-FLT_MIN, ImGui::GetFrameHeight() * 1.8f};
    const auto state = engine_.read([](const EngineView& v) { return v.state; });
    if (!busy) {
        ImGui::BeginDisabled(!model_status_.empty());
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.52f, 0.30f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.62f, 0.36f, 1.0f));
        if (ImGui::Button("Start", big)) start();
        ImGui::PopStyleColor(2);
        ImGui::EndDisabled();
    } else {
        ImGui::BeginDisabled(state == EngineState::finishing);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.60f, 0.22f, 0.22f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.72f, 0.28f, 0.28f, 1.0f));
        if (ImGui::Button("Stop", big)) engine_.request_stop();
        ImGui::PopStyleColor(2);
        ImGui::EndDisabled();
    }
}

void App::transcript_panel() {
    if (ImGui::Button("Zapisz napisy…")) save_subtitles();
    ImGui::SameLine();
    if (ImGui::Button("Kopiuj tekst")) copy_text();
    ImGui::SameLine();
    if (ImGui::Button("Wyczyść")) {
        engine_.clear();
        notice_.clear();
    }
    if (!notice_.empty()) {
        ImGui::SameLine();
        ImGui::TextColored(kGray, "%s", notice_.c_str());
    }
    ImGui::Separator();

    ImGui::BeginChild("lines");
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.3f);  // tekst większy niż reszta okna
    const auto version = engine_.read([&](const EngineView& v) {
        if (v.lines.empty() && v.partial.empty()) {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(kGray, "Wybierz źródło dźwięku i naciśnij Start. Rozpoznany tekst pojawi się tutaj: "
                                      "szary – zdanie w trakcie, biały – zdanie zakończone.");
            ImGui::PopTextWrapPos();
        }
        for (const auto& line : v.lines) {
            ImGui::TextColored(kBlue, "%s", line.words.front().start.clock().c_str());
            ImGui::SameLine();
            ImGui::TextWrapped("%s", line.text.c_str());
        }
        if (v.partial != live_text_) {
            live_text_ = v.partial;
            update_words(live_words_, live_text_, SteadyClock::now());
        }
        if (!live_words_.empty()) karaoke_line(live_words_);
        return v.version;
    });
    // nowy tekst: przewiń na dół, jeśli użytkownik nie przewinął w górę
    if (version != seen_version_) {
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 60.0f * scale_) ImGui::SetScrollHereY(1.0f);
        seen_version_ = version;
    }
    ImGui::PopFont();
    ImGui::EndChild();
}

void App::status_bar() {
    engine_.read([&](const EngineView& v) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float r = ImGui::GetFontSize() * 0.3f;
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + r, p.y + ImGui::GetFrameHeight() * 0.5f), r,
                                                    ImGui::GetColorU32(state_color(v.state)));
        ImGui::Dummy(ImVec2(r * 2, ImGui::GetFrameHeight()));
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        const char* idle = "Gotowy. Wybierz źródło i naciśnij Start (pomoc: F1)";
        ImGui::TextUnformatted(v.state == EngineState::idle ? idle : v.message.c_str());
        if (v.state == EngineState::running || v.state == EngineState::finishing) {
            ImGui::SameLine();
            auto info = std::format("·  {}  ·  {} dźwięku", v.source_name, v.audio.clock());
            if (!v.duration) info += std::format("  ·  opóźnienie {:.1f} s", v.lag.count());
            ImGui::TextColored(kGray, "%s", info.c_str());
            if (v.duration && v.duration->count() > 0) {
                ImGui::SameLine();
                const auto fraction = static_cast<float>(v.audio.seconds() / v.duration->count());
                ImGui::ProgressBar(std::min(fraction, 1.0f), ImVec2(220.0f * scale_, 0));
            }
        }
        if (v.dropped > 0) {
            ImGui::SameLine();
            ImGui::TextColored(kYellow, "zgubiono %.1f s dźwięku (spróbuj więcej wątków)",
                               static_cast<double>(v.dropped) / kSampleRate);
        }
    });
}

// ── działania ────────────────────────────────────────────────────────────────

void App::start() {
    EngineConfig cfg;
    const auto device = device_ < 0 ? std::nullopt : std::optional<std::size_t>{static_cast<std::size_t>(device_)};
    switch (source_) {
        case 0: cfg.input = LoopbackInput{device}; break;
        case 1: cfg.input = MicrophoneInput{device}; break;
        default:
            if (file_path_.empty()) {
                notice_ = "Wybierz plik audio";
                return;
            }
            cfg.input = FileInput{file_path_, realtime_};
    }
    cfg.model_dir = model_dir_;
    cfg.threads = threads_;
    cfg.pause = pause_;
    cfg.overlay = overlay_;
    cfg.refine = refine_ && refine_available_;
    cfg.gpu = gpu_ && gpu_available_;
    cfg.overlay_options = {font_px_, lines_, std::chrono::milliseconds{4000}};
    notice_.clear();
    engine_.start(std::move(cfg));
}

void App::save_subtitles() {
    const auto cues = engine_.cues();
    if (cues.empty()) {
        notice_ = "Nie ma jeszcze napisów do zapisania";
        return;
    }
    const auto path = choose_subtitle_file(hwnd_, L"napisy.srt");
    if (!path) return;
    auto format = format_from_path(*path);
    if (!format) format = SrtFormat{};
    std::ofstream out{*path, std::ios::binary};
    if (!out) {
        notice_ = std::format("Nie można zapisać pliku {}", path->string());
        return;
    }
    std::visit([&](const auto& f) { write_all(out, f, cues); }, *format);
    notice_ = std::format("Zapisano {} napisów: {}", text::plural(static_cast<long long>(cues.size()), "blok", "bloki", "bloków"),
                          path->filename().string());
}

void App::copy_text() {
    const auto all = engine_.read([](const EngineView& v) {
        std::string s;
        for (const auto& line : v.lines) s += std::format("[{}] {}\n", line.words.front().start.clock(), line.text);
        return s;
    });
    ImGui::SetClipboardText(all.c_str());
    notice_ = all.empty() ? "Brak tekstu" : "Skopiowano do schowka";
}

// ── pomoc ────────────────────────────────────────────────────────────────────

void App::help_window() {
    if (!show_help_) return;
    ImGui::SetNextWindowSize(ImVec2(640 * scale_, 560 * scale_), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(1.0f);
    if (ImGui::Begin("Jak używać LiveSubs", &show_help_)) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::SeparatorText("Co robi program");
        ImGui::TextUnformatted(
            "LiveSubs na bieżąco zamienia angielską mowę na napisy. Rozpoznawanie działa na tym komputerze, "
            "bez internetu: szybki model NVIDIA FastConformer wypisuje słowa od razu, a dokładniejszy Parakeet Ultra "
            "poprawia je co ok. 1 s (biblioteka sherpa-onnx).");
        ImGui::SeparatorText("Krok po kroku");
        bullet("Wybierz źródło dźwięku: dźwięk komputera (np. film na YouTube), mikrofon albo plik.");
        bullet("Naciśnij Start. Model wczytuje się ok. 1 s, potem tekst pojawia się po prawej.");
        bullet("Szary wiersz to zdanie w trakcie: jest poprawiane, dopóki mówca nie zrobi pauzy. "
                          "Białe wiersze to zdania zakończone, z czasem od początku nagrania.");
        bullet("„Pokazuj napisy na ekranie” daje pasek z napisami nad filmem, także na pełnym ekranie.");
        bullet("Stop kończy rozpoznawanie (ostatnie zdanie zostaje domknięte).");
        bullet("Zapisz napisy (Ctrl+S) zapisuje cały tekst jako SRT, WebVTT albo TXT. "
                          "Plik SRT można dołączyć do filmu np. w VLC (Napisy → Dodaj plik napisów).");
        ImGui::SeparatorText("Gdy coś nie działa");
        bullet("„nie ma katalogu modelu”: pobierz model poleceniem "
                          "cmake -P cmake/download_model.cmake w katalogu projektu albo wskaż katalog przyciskiem Zmień….");
        bullet("Brak tekstu przy „dźwięku komputera”: wybierz urządzenie, na którym naprawdę gra dźwięk "
                          "(lista urządzeń, przycisk Odśwież po podłączeniu słuchawek).");
        bullet("Napisy się spóźniają lub gubi się dźwięk: zwiększ liczbę wątków, włącz „Karta graficzna” "
                          "(wersja z build_gpu.bat) albo wyłącz „Dokładniejsze napisy”.");
        ImGui::SeparatorText("Ograniczenia");
        ImGui::TextUnformatted("Tylko język angielski. Interpunkcję wstawia tylko Parakeet (najnowsze słowa są bez niej). "
                               "Napisy pojawiają się ok. 0,5–1 s po wypowiedzeniu słów (model musi usłyszeć "
                               "kawałek dalej).");
        ImGui::SeparatorText("Skróty");
        ImGui::TextUnformatted("F1 – ta pomoc,  Ctrl+S – zapis napisów,  Alt+F4 – zakończenie.");
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
}

void App::about_window() {
    if (!show_about_) return;
    ImGui::SetNextWindowSize(ImVec2(600 * scale_, 470 * scale_), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(1.0f);
    if (ImGui::Begin("O programie", &show_about_)) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::Text("%s %s", kProjectName.data(), kVersion.data());
        ImGui::TextUnformatted("Napisy na żywo do angielskiej mowy. Projekt na zajęcia z Programowania "
                               "zaawansowanego w C++; wstęp do pracy dyplomowej o filtrowaniu szkodliwych treści.");
        ImGui::SeparatorText("Biblioteki i modele");
        if (ImGui::BeginTable("libs", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
            const char* rows[][2] = {
                {"sherpa-onnx 2.0.3 + ONNX Runtime", "Apache-2.0 / MIT"},
                {"model NVIDIA FastConformer streaming", "CC BY 4.0"},
                {"model Parakeet Ultra (Moondream, na bazie NVIDIA Parakeet v3)", "CC BY 4.0"},
                {"model NVIDIA Parakeet TDT 0.6B v2 fp16 (karta graficzna)", "CC BY 4.0"},
                {"miniaudio 0.11.26", "public domain / MIT-0"},
                {"Dear ImGui 1.92.9b", "MIT"},
                {"Boost.Program_options, Boost.Lockfree", "BSL-1.0"},
                {"Catch2 (testy)", "BSL-1.0"},
            };
            for (const auto& [name, licence] : rows) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(name);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(licence);
            }
            ImGui::EndTable();
        }
        ImGui::SeparatorText("Wykorzystanie AI");
        ImGui::TextUnformatted("Kod powstał z pomocą asystenta programistycznego Claude Code (Anthropic); "
                               "autor określił wymagania, przejrzał i przetestował program. Szczegóły: README.md.");
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
}

}  // namespace livesubs::gui
