#include "gui/app.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>
#include <fstream>
#include <map>
#include <ranges>
#include <span>

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include "overlay/captions.hpp"
#include "gui/dialogs.hpp"
#include "recognition/recognizer.hpp"
#include "subtitles/text.hpp"
#include "version.hpp"

namespace livesubs::gui {

namespace {

// ── wygląd ──────────────────────────────────────────────────────────────────

const ImVec4 kText{0.91f, 0.92f, 0.95f, 1.0f};
const ImVec4 kMuted{0.56f, 0.59f, 0.66f, 1.0f};
const ImVec4 kAccent{0.49f, 0.61f, 1.00f, 1.0f};
const ImVec4 kGreen{0.18f, 0.64f, 0.42f, 1.0f};
const ImVec4 kRed{0.85f, 0.33f, 0.31f, 1.0f};
const ImVec4 kYellow{0.98f, 0.80f, 0.30f, 1.0f};
const ImVec4 kLive{0.78f, 0.81f, 0.88f, 1.0f};       // zdanie w trakcie
const ImVec4 kHighlight{1.0f, 0.84f, 0.28f, 1.0f};  // najnowsze słowa (karaoke)

// znaki ikon z czcionki Segoe MDL2 Assets (Windows 10/11)
constexpr const char* kIconSpeaker = "\uE767";
constexpr const char* kIconMic = "\uE720";
constexpr const char* kIconFile = "\uE8E5";
constexpr const char* kIconPlay = "\uE768";
constexpr const char* kIconStop = "\uE71A";
constexpr const char* kIconPause = "\uE769";
constexpr const char* kIconSave = "\uE74E";
constexpr const char* kIconCopy = "\uE8C8";
constexpr const char* kIconClear = "\uE74D";
constexpr const char* kIconHelp = "\uE897";
constexpr const char* kIconInfo = "\uE946";
constexpr const char* kIconScreen = "\uE7F4";
constexpr const char* kIconSettings = "\uE713";

ImVec4 with_alpha(ImVec4 c, float a) { return {c.x, c.y, c.z, a}; }
ImVec4 mix(ImVec4 a, ImVec4 b, float t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t};
}
ImVec2 operator+(ImVec2 a, ImVec2 b) { return {a.x + b.x, a.y + b.y}; }

/** Znak „(?)” z podpowiedzią. */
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

/** Tekst ikony i napis na przycisku: „<ikona>  Zapisz”. */
std::string label(const char* icon, std::string_view text) { return std::format("{}  {}", icon, text); }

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
        ImGui::TextColored(mix(kLive, kHighlight, highlight(words[i].appeared, now)), "%s", words[i].text.c_str());
        x += w;
    }
}

ImVec4 state_color(EngineState s) {
    switch (s) {
        case EngineState::idle: return kMuted;
        case EngineState::loading:
        case EngineState::finishing: return kYellow;
        case EngineState::running: return kGreen;
        case EngineState::finished: return kAccent;
        case EngineState::failed: return kRed;
    }
    return kMuted;
}

}  // namespace

// ── kontrolki ───────────────────────────────────────────────────────────────

namespace {

/** Nagłówek kroku: numer w kółku i tytuł półgrubą czcionką. */
void step_heading(ImFont* bold, int number, const char* title) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float h = ImGui::GetFontSize() * 1.25f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float r = h * 0.5f;
    dl->AddCircleFilled(p + ImVec2{r, r}, r, ImGui::GetColorU32(with_alpha(kAccent, 0.22f)));
    const auto n = std::to_string(number);
    const ImVec2 ns = ImGui::CalcTextSize(n.c_str());
    dl->AddText(p + ImVec2{r - ns.x * 0.5f, r - ns.y * 0.5f}, ImGui::GetColorU32(kAccent), n.c_str());
    ImGui::Dummy(ImVec2{h, h});
    ImGui::SameLine(0, h * 0.45f);
    ImGui::PushFont(bold, 0.0f);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (h - ImGui::GetFontSize()) * 0.5f);
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
}

/** Duża karta wyboru: ikona w kółku, tytuł i opis. Zwraca true po kliknięciu. */
bool choice_card(ImFont* bold, const char* id, const char* icon, const char* title, const char* desc, bool selected) {
    ImGui::PushID(id);
    const ImGuiStyle& st = ImGui::GetStyle();
    const float line = ImGui::GetTextLineHeight();
    const float pad = st.FramePadding.x;
    const float h = line * 2.3f + pad * 1.2f;
    const float w = ImGui::GetContentRegionAvail().x;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton("card", ImVec2{w, h});
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec4 bg = selected ? with_alpha(kAccent, 0.14f) : st.Colors[hovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg];
    dl->AddRectFilled(p, p + ImVec2{w, h}, ImGui::GetColorU32(bg), st.FrameRounding);
    if (selected) dl->AddRect(p, p + ImVec2{w, h}, ImGui::GetColorU32(kAccent), st.FrameRounding, 0, 1.5f);
    // ikona w kółku
    const float r = h * 0.30f;
    const ImVec2 c = p + ImVec2{pad + r, h * 0.5f};
    dl->AddCircleFilled(c, r, ImGui::GetColorU32(selected ? with_alpha(kAccent, 0.28f) : ImVec4{1, 1, 1, 0.06f}));
    const float isz = r * 1.05f;
    ImFont* font = ImGui::GetFont();
    const ImVec2 is = font->CalcTextSizeA(isz, FLT_MAX, 0.0f, icon);
    dl->AddText(font, isz, c + ImVec2{-is.x * 0.5f, -is.y * 0.5f}, ImGui::GetColorU32(selected ? kAccent : kText), icon);
    // tytuł i opis
    const float tx = c.x + r + pad;
    const float ty = p.y + (h - line * 2.05f) * 0.5f;
    dl->AddText(bold, ImGui::GetFontSize(), ImVec2{tx, ty}, ImGui::GetColorU32(kText), title);
    dl->AddText(font, ImGui::GetFontSize() * 0.88f, ImVec2{tx, ty + line * 1.1f}, ImGui::GetColorU32(kMuted), desc);
    ImGui::PopID();
    return clicked;
}

/** Przełącznik (jak w telefonie) z opisem; cały wiersz klikalny. */
bool toggle_row(const char* id, const char* title, const char* desc, bool* value, bool enabled = true) {
    ImGui::PushID(id);
    const ImGuiStyle& st = ImGui::GetStyle();
    const float line = ImGui::GetTextLineHeight();
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = desc ? line * 2.15f : line * 1.3f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::BeginDisabled(!enabled);
    const bool clicked = ImGui::InvisibleButton("row", ImVec2{w, h});
    ImGui::EndDisabled();
    if (clicked && enabled) *value = !*value;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float alpha = enabled ? 1.0f : 0.45f;
    dl->AddText(p, ImGui::GetColorU32(with_alpha(kText, alpha)), title);
    if (desc) dl->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 0.88f, p + ImVec2{0, line * 1.08f},
                          ImGui::GetColorU32(with_alpha(kMuted, alpha)), desc);
    // przełącznik po prawej
    const float th = line * 1.05f, tw = th * 1.8f;
    const ImVec2 tp{p.x + w - tw, p.y + (h - th) * 0.5f};
    const bool on = *value && enabled;
    dl->AddRectFilled(tp, tp + ImVec2{tw, th}, ImGui::GetColorU32(on ? with_alpha(kAccent, alpha) : st.Colors[ImGuiCol_FrameBgActive]),
                      th * 0.5f);
    const float kr = th * 0.5f - 2.5f;
    dl->AddCircleFilled(ImVec2{on ? tp.x + tw - th * 0.5f : tp.x + th * 0.5f, tp.y + th * 0.5f}, kr,
                        ImGui::GetColorU32(with_alpha(ImVec4{1, 1, 1, 1}, alpha)));
    ImGui::PopID();
    return clicked && enabled;
}

/** Wybór jednej z kilku opcji jako połączone przyciski. */
bool segmented(const char* id, int* value, std::initializer_list<std::pair<const char*, bool>> options) {
    ImGui::PushID(id);
    bool changed = false;
    const float w = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * (options.size() - 1)) /
                    static_cast<float>(options.size());
    int i = 0;
    for (const auto& [text, enabled] : options) {
        if (i > 0) ImGui::SameLine();
        const bool sel = *value == i;
        ImGui::PushStyleColor(ImGuiCol_Button, sel ? with_alpha(kAccent, 0.85f) : ImGui::GetStyle().Colors[ImGuiCol_FrameBg]);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, sel ? kAccent : ImGui::GetStyle().Colors[ImGuiCol_FrameBgHovered]);
        ImGui::PushStyleColor(ImGuiCol_Text, sel ? ImVec4{0.06f, 0.07f, 0.10f, 1.0f} : kText);
        ImGui::BeginDisabled(!enabled);
        if (ImGui::Button(text, ImVec2{w, ImGui::GetFrameHeight() * 1.15f}) && !sel) {
            *value = i;
            changed = true;
        }
        ImGui::EndDisabled();
        ImGui::PopStyleColor(3);
        ++i;
    }
    ImGui::PopID();
    return changed;
}

/** Przycisk z ikoną w kolorze tła (pasek narzędzi). */
bool tool_button(const char* icon, const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{0, 0, 0, 0});
    const bool r = ImGui::Button(label(icon, text).c_str());
    ImGui::PopStyleColor();
    return r;
}

std::filesystem::path settings_path() {
    char* appdata = nullptr;
    std::size_t len = 0;
    if (_dupenv_s(&appdata, &len, "APPDATA") != 0 || !appdata) return {};
    std::filesystem::path p{appdata};
    std::free(appdata);
    return p / "LiveSubs" / "settings.ini";
}

}  // namespace

// ── App ─────────────────────────────────────────────────────────────────────

App::App(HWND hwnd, float scale, Fonts fonts, std::optional<std::filesystem::path> start_file)
    : hwnd_{hwnd}, scale_{scale}, fonts_{fonts} {
    model_dir_ = default_model_dir().string();
    load_settings();
    find_models();
    refresh_devices();
    if (start_file) {
        source_ = 2;
        file_path_ = start_file->string();
        autostart_ = true;
    }
}

App::~App() { save_settings(); }

void App::load_settings() {
    std::ifstream in{settings_path()};
    std::map<std::string, std::string> kv;
    for (std::string line; std::getline(in, line);) {
        if (const auto eq = line.find('='); eq != std::string::npos) kv[line.substr(0, eq)] = line.substr(eq + 1);
    }
    auto num = [&](const char* key, auto& out, auto lo, auto hi) {
        if (const auto it = kv.find(key); it != kv.end()) {
            try {
                out = std::clamp(static_cast<std::remove_reference_t<decltype(out)>>(std::stod(it->second)), lo, hi);
            } catch (...) {  // uszkodzony plik ustawień: wartość domyślna
            }
        }
    };
    num("source", source_, 0, 2);
    num("pause", pause_, 0.2f, 2.0f);
    num("threads", threads_, 1, 8);
    num("font_px", font_px_, 16, 96);
    num("lines", lines_, 1, 4);
    auto flag = [&](const char* key, bool& out) {
        if (const auto it = kv.find(key); it != kv.end()) out = it->second == "1";
    };
    flag("overlay", overlay_);
    flag("refine", refine_);
    if (const auto it = kv.find("file"); it != kv.end()) file_path_ = it->second;
    if (const auto it = kv.find("model"); it != kv.end() && std::filesystem::exists(std::filesystem::path{it->second} / "tokens.txt")) {
        model_dir_ = it->second;
    }
}

void App::save_settings() const {
    const auto path = settings_path();
    if (path.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream out{path};
    out << "source=" << source_ << "\npause=" << pause_ << "\nthreads=" << threads_ << "\nfont_px=" << font_px_
        << "\nlines=" << lines_ << "\noverlay=" << overlay_ << "\nrefine=" << refine_
        << "\nfile=" << file_path_ << "\nmodel=" << model_dir_ << '\n';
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
    playback_tick();
    if (ImGui::Shortcut(ImGuiKey_F1, ImGuiInputFlags_RouteGlobal)) show_help_ = true;
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S, ImGuiInputFlags_RouteGlobal)) save_subtitles();

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    constexpr ImGuiWindowFlags kMain = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                       ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("LiveSubs", nullptr, kMain);
    header();

    const float status_h = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyle().Colors[ImGuiCol_PopupBg]);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{18 * scale_, 16 * scale_});
    ImGui::BeginChild("left", ImVec2(400.0f * scale_, -status_h), ImGuiChildFlags_AlwaysUseWindowPadding);
    const float button_h = ImGui::GetFrameHeight() * 2.0f;
    ImGui::BeginChild("settings", ImVec2(0, -(button_h + ImGui::GetStyle().ItemSpacing.y * 1.5f)), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoBackground);
    settings_panel();
    ImGui::EndChild();
    start_button();
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("transcript", ImVec2(0, -status_h), ImGuiChildFlags_AlwaysUseWindowPadding);
    transcript_panel();
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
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

void App::header() {
    const float y0 = ImGui::GetCursorPosY();
    ImGui::PushFont(fonts_.bold, ImGui::GetStyle().FontSizeBase * 1.35f);
    const float title_h = ImGui::GetFontSize();
    ImGui::TextColored(kAccent, "%s", kIconScreen);
    ImGui::SameLine();
    ImGui::TextUnformatted("LiveSubs");
    ImGui::PopFont();
    ImGui::SameLine();
    // wszystko w pasku wyrównane do środka wysokości tytułu
    const float mid = y0 + title_h * 0.5f;
    ImGui::SetCursorPosY(mid - ImGui::GetTextLineHeight() * 0.5f);
    ImGui::TextColored(kMuted, "napisy na żywo do angielskiej mowy");

    const auto help = label(kIconHelp, "Pomoc");
    const auto about = label(kIconInfo, "O programie");
    const ImGuiStyle& st = ImGui::GetStyle();
    const float bw = ImGui::CalcTextSize(help.c_str()).x + ImGui::CalcTextSize(about.c_str()).x + st.FramePadding.x * 4 + st.ItemSpacing.x;
    ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - bw);
    ImGui::SetCursorPosY(mid - ImGui::GetFrameHeight() * 0.5f);
    if (tool_button(kIconHelp, "Pomoc")) show_help_ = true;
    ImGui::SetItemTooltip("Jak używać programu (F1)");
    ImGui::SameLine();
    ImGui::SetCursorPosY(mid - ImGui::GetFrameHeight() * 0.5f);
    if (tool_button(kIconInfo, "O programie")) show_about_ = true;
    ImGui::SetCursorPosY(y0 + std::max(title_h, ImGui::GetFrameHeight()) + st.ItemSpacing.y);
}

void App::settings_panel() {
    const bool busy = engine_.busy();
    const float gap = ImGui::GetStyle().ItemSpacing.y * 1.6f;
    ImGui::BeginDisabled(busy);  // ustawień nie zmienia się w trakcie

    // 1. źródło dźwięku
    step_heading(fonts_.bold, 1, "Skąd jest dźwięk?");
    if (choice_card(fonts_.bold, "loopback", kIconSpeaker, "Dźwięk komputera", "film na YouTube, odtwarzacz, rozmowa", source_ == 0)) source_ = 0;
    if (choice_card(fonts_.bold, "mic", kIconMic, "Mikrofon", "to, co mówisz Ty albo osoby obok", source_ == 1)) source_ = 1;
    if (choice_card(fonts_.bold, "file", kIconFile, "Plik audio", "nagranie WAV, MP3 albo FLAC", source_ == 2)) source_ = 2;
    if (source_ == 2) {
        const float bw = ImGui::CalcTextSize("Wybierz…").x + ImGui::GetStyle().FramePadding.x * 2;
        ImGui::SetNextItemWidth(-bw - ImGui::GetStyle().ItemSpacing.x);
        ImGui::InputTextWithHint("##file", "wybierz plik z nagraniem", &file_path_);
        ImGui::SameLine();
        if (ImGui::Button("Wybierz…", ImVec2(bw, 0))) {
            if (const auto p = choose_audio_file(hwnd_)) file_path_ = p->string();
        }
        ImGui::TextColored(kMuted, "Po rozpoznaniu: „Odtwórz z napisami” po prawej.");
    }
    ImGui::Dummy(ImVec2{0, gap});

    // 2. napisy na ekranie
    step_heading(fonts_.bold, 2, "Gdzie pokazać napisy?");
    toggle_row("overlay", "Nad filmem, na całym ekranie", "pasek u dołu ekranu, nad wszystkimi oknami", &overlay_);
    ImGui::TextColored(kMuted, "Tekst zawsze widać też po prawej stronie.");
    ImGui::Dummy(ImVec2{0, gap});

    // 3. dokładnie czy szybko
    step_heading(fonts_.bold, 3, "Dokładnie czy szybko?");
    refine_available_ = std::filesystem::exists(std::filesystem::path{model_dir_}.parent_path() / kRefinerModel / "tokens.txt");
    int quality = refine_ && refine_available_ ? 0 : 1;
    if (segmented("quality", &quality, {{"Najdokładniej", refine_available_}, {"Najszybciej", true}})) refine_ = quality == 0;
    ImGui::PushTextWrapPos(0.0f);
    if (!refine_available_) {
        ImGui::TextColored(kYellow, "Dokładny model nie jest pobrany: uruchom pobierz_modele.bat (albo cmake -DMODEL=parakeet -P cmake/download_model.cmake).");
    } else if (quality == 0) {
        ImGui::TextColored(kMuted, "Drugi, dokładniejszy model poprawia tekst co ok. 1 s: o połowę mniej błędów, "
                                   "z interpunkcją.");
    } else {
        ImGui::TextColored(kMuted, "Tylko szybki model: mniej pracy procesora, ale więcej pomyłek i bez interpunkcji.");
    }
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2{0, gap});

    advanced_settings();
    ImGui::EndDisabled();
}

void App::advanced_settings() {
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4{0, 0, 0, 0});
    const bool open = ImGui::CollapsingHeader(label(kIconSettings, "Ustawienia zaawansowane").c_str());
    ImGui::PopStyleColor();
    if (!open) return;
    ImGui::Indent(ImGui::GetStyle().IndentSpacing * 0.4f);
    const float bw = ImGui::CalcTextSize("Odśwież").x + ImGui::GetStyle().FramePadding.x * 2;

    if (source_ < 2) {
        ImGui::TextColored(kMuted, source_ == 0 ? "Urządzenie odtwarzania" : "Mikrofon");
        const auto& list = source_ == 0 ? playback_ : capture_;
        if (device_ >= static_cast<int>(list.size())) device_ = -1;
        const std::string preview = device_ < 0 ? "Domyślne (zalecane)" : list[static_cast<std::size_t>(device_)].name;
        ImGui::SetNextItemWidth(-bw - ImGui::GetStyle().ItemSpacing.x);
        if (ImGui::BeginCombo("##device", preview.c_str())) {
            if (ImGui::Selectable("Domyślne (zalecane)", device_ < 0)) device_ = -1;
            for (const auto& d : list) {
                const auto item = std::format("{}{}##{}", d.name, d.is_default ? "  (domyślne)" : "", d.index);
                if (ImGui::Selectable(item.c_str(), device_ == static_cast<int>(d.index))) device_ = static_cast<int>(d.index);
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Odśwież", ImVec2(bw, 0))) refresh_devices();
        if (!devices_error_.empty()) ImGui::TextColored(kRed, "%s", devices_error_.c_str());
    }

    ImGui::TextColored(kMuted, "Szybki model (napisy na bieżąco)");
    ImGui::SetNextItemWidth(-FLT_MIN);
    const auto current = model_label(std::filesystem::path{model_dir_}.filename().string());
    if (ImGui::BeginCombo("##model", current.c_str())) {
        for (const auto& [name, path] : models_) {
            if (ImGui::Selectable(name.c_str(), path == model_dir_)) model_dir_ = path;
            ImGui::SetItemTooltip("%s", path.c_str());
        }
        ImGui::EndCombo();
    }
    help_marker("480 ms: dokładniejszy na wyraźnie czytanym tekście. 80 ms: słowa ok. 0,25 s wcześniej. "
                "Porównanie na publicznych zbiorach: eval/results/README.md.");
    check_model();
    if (!model_status_.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(kRed, "%s", model_status_.c_str());
        ImGui::PopTextWrapPos();
    }

    const float sw = ImGui::GetContentRegionAvail().x * 0.5f;
    ImGui::SetNextItemWidth(sw);
    ImGui::SliderFloat("Pauza kończąca zdanie", &pause_, 0.2f, 2.0f, "%.1f s");
    help_marker("Po tylu sekundach ciszy zdanie uznaje się za zakończone.");
    ImGui::SetNextItemWidth(sw);
    ImGui::SliderInt("Wątki procesora", &threads_, 1, 8);
    help_marker("Zwykle wystarczą 2. Więcej pomaga tylko na wolnym komputerze.");
    ImGui::BeginDisabled(!overlay_);
    ImGui::SetNextItemWidth(sw);
    ImGui::SliderInt("Wielkość napisów", &font_px_, 16, 96, "%d px");
    ImGui::SetNextItemWidth(sw);
    ImGui::SliderInt("Wiersze napisów", &lines_, 1, 4);
    ImGui::EndDisabled();
    ImGui::Unindent(ImGui::GetStyle().IndentSpacing * 0.4f);
}

void App::start_button() {
    // pod przewijanymi ustawieniami, zawsze widoczny
    const float h = ImGui::GetFrameHeight() * 2.0f;
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ImGui::GetStyle().ItemSpacing.y * 0.5f);
    const auto state = engine_.read([](const EngineView& v) { return v.state; });
    const bool busy = engine_.busy();
    ImGui::PushFont(fonts_.bold, ImGui::GetStyle().FontSizeBase * 1.15f);
    const ImVec2 size{-FLT_MIN, h};
    if (!busy) {
        ImGui::BeginDisabled(!model_status_.empty());
        ImGui::PushStyleColor(ImGuiCol_Button, kGreen);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, mix(kGreen, ImVec4{1, 1, 1, 1}, 0.12f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, mix(kGreen, ImVec4{0, 0, 0, 1}, 0.15f));
        if (ImGui::Button(label(kIconPlay, "Rozpocznij").c_str(), size)) start();
        ImGui::PopStyleColor(3);
        ImGui::EndDisabled();
    } else if (state == EngineState::loading) {
        ImGui::BeginDisabled();
        ImGui::Button("Wczytywanie modeli…", size);
        ImGui::EndDisabled();
    } else {
        ImGui::BeginDisabled(state == EngineState::finishing);
        ImGui::PushStyleColor(ImGuiCol_Button, kRed);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, mix(kRed, ImVec4{1, 1, 1, 1}, 0.12f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, mix(kRed, ImVec4{0, 0, 0, 1}, 0.15f));
        if (ImGui::Button(label(kIconStop, "Zatrzymaj").c_str(), size)) engine_.request_stop();
        ImGui::PopStyleColor(3);
        ImGui::EndDisabled();
    }
    ImGui::PopFont();
}

void App::transcript_panel() {
    // pasek: tytuł, stan „Słucham…”, działania
    const auto [state, source] = engine_.read([](const EngineView& v) { return std::pair{v.state, v.source_name}; });
    ImGui::PushFont(fonts_.bold, ImGui::GetStyle().FontSizeBase * 1.15f);
    ImGui::TextUnformatted("Napisy");
    ImGui::PopFont();
    if (state == EngineState::running) {
        ImGui::SameLine(0, ImGui::GetFontSize());
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float r = ImGui::GetFontSize() * 0.28f;
        const float pulse = 0.55f + 0.45f * std::sin(static_cast<float>(ImGui::GetTime()) * 4.0f);
        ImGui::GetWindowDrawList()->AddCircleFilled(p + ImVec2{r, ImGui::GetTextLineHeight() * 0.55f}, r,
                                                    ImGui::GetColorU32(with_alpha(kRed, pulse)));
        ImGui::Dummy(ImVec2{r * 2, ImGui::GetTextLineHeight()});
        ImGui::SameLine();
        ImGui::TextColored(kMuted, "Słucham: %s", source.c_str());
    }
    const auto save = label(kIconSave, "Zapisz");
    const auto copy = label(kIconCopy, "Kopiuj");
    const auto clear = label(kIconClear, "Wyczyść");
    const ImGuiStyle& st = ImGui::GetStyle();
    const float bw = ImGui::CalcTextSize(save.c_str()).x + ImGui::CalcTextSize(copy.c_str()).x + ImGui::CalcTextSize(clear.c_str()).x +
                     st.FramePadding.x * 6 + st.ItemSpacing.x * 2;
    ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - bw);
    if (tool_button(kIconSave, "Zapisz")) save_subtitles();
    ImGui::SetItemTooltip("Zapisz napisy jako SRT, WebVTT albo tekst (Ctrl+S)");
    ImGui::SameLine();
    if (tool_button(kIconCopy, "Kopiuj")) copy_text();
    ImGui::SetItemTooltip("Kopiuj cały tekst do schowka");
    ImGui::SameLine();
    if (tool_button(kIconClear, "Wyczyść")) {
        stop_playback();
        recognized_file_.clear();
        engine_.clear();
        notice_.clear();
    }
    if (!notice_.empty()) ImGui::TextColored(kAccent, "%s", notice_.c_str());
    playback_bar();
    ImGui::Separator();

    ImGui::BeginChild("lines", ImVec2{0, 0}, ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
    const float kTextSize = ImGui::GetStyle().FontSizeBase * 1.3f;  // tekst większy niż reszta okna
    ImGui::PushFont(fonts_.regular, kTextSize);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{st.ItemSpacing.x, st.ItemSpacing.y * 1.3f});
    const auto version = engine_.read([&](const EngineView& v) {
        if (v.lines.empty() && v.partial.empty()) {
            empty_state();
            return v.version;
        }
        if (ImGui::BeginTable("text", 2, ImGuiTableFlags_None)) {
            ImGui::TableSetupColumn("czas", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("00:00:00").x);
            ImGui::TableSetupColumn("tekst", ImGuiTableColumnFlags_WidthStretch);
            for (std::size_t i = 0; i < v.lines.size(); ++i) {
                const auto& line = v.lines[i];
                const bool now_playing = player_ && i == play_line_;
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::PushFont(nullptr, kTextSize * 0.72f);
                ImGui::TextColored(now_playing ? kHighlight : kMuted, "%s", line.words.front().start.clock().c_str());
                ImGui::PopFont();
                ImGui::TableNextColumn();
                if (now_playing) ImGui::PushStyleColor(ImGuiCol_Text, kHighlight);
                ImGui::TextWrapped("%s", line.text.c_str());
                if (now_playing) {
                    ImGui::PopStyleColor();
                    if (scroll_to_line_) ImGui::SetScrollHereY(0.4f);
                    scroll_to_line_ = false;
                }
            }
            if (v.partial != live_text_) {
                live_text_ = v.partial;
                update_words(live_words_, live_text_, SteadyClock::now());
            }
            if (!live_words_.empty()) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::PushFont(nullptr, kTextSize * 0.72f);
                ImGui::TextColored(kAccent, "teraz");
                ImGui::PopFont();
                ImGui::TableNextColumn();
                karaoke_line(live_words_);
            }
            ImGui::EndTable();
        }
        return v.version;
    });
    // nowy tekst: przewiń na dół, jeśli użytkownik nie przewinął w górę
    if (version != seen_version_) {
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 60.0f * scale_) ImGui::SetScrollHereY(1.0f);
        seen_version_ = version;
    }
    ImGui::PopStyleVar();
    ImGui::PopFont();
    ImGui::EndChild();
}

void App::empty_state() {
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float block = ImGui::GetTextLineHeightWithSpacing() * 7.0f;
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + std::max(0.0f, (avail.y - block) * 0.4f));
    auto centered = [&](ImFont* font, float size, ImVec4 color, const char* text) {
        ImGui::PushFont(font, size);
        const float w = ImGui::CalcTextSize(text).x;
        ImGui::SetCursorPosX(std::max(0.0f, (avail.x - w) * 0.5f));
        ImGui::TextColored(color, "%s", text);
        ImGui::PopFont();
    };
    const float base = ImGui::GetStyle().FontSizeBase;
    centered(fonts_.regular, base * 3.2f, with_alpha(kAccent, 0.8f), kIconScreen);
    centered(fonts_.bold, base * 1.35f, kText, "Tu pojawią się napisy");
    ImGui::Dummy(ImVec2{0, base * 0.3f});
    centered(fonts_.regular, base, kMuted, "1.  Wybierz po lewej, skąd jest dźwięk");
    centered(fonts_.regular, base, kMuted, "2.  Naciśnij „Rozpocznij”");
    centered(fonts_.regular, base, kMuted, "3.  Włącz film albo zacznij mówić – po angielsku");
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
        const char* idle = "Gotowy. Wybierz, skąd jest dźwięk, i naciśnij „Rozpocznij”.";
        ImGui::TextUnformatted(v.state == EngineState::idle ? idle : v.message.c_str());
        if (v.state == EngineState::running || v.state == EngineState::finishing) {
            ImGui::SameLine();
            auto info = std::format("·  {} rozpoznanego dźwięku", v.audio.clock());
            if (!v.duration) info += std::format("  ·  opóźnienie {:.1f} s", v.lag.count());
            ImGui::TextColored(kMuted, "%s", info.c_str());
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
        const char* keys = "F1 pomoc  ·  Ctrl+S zapis";
        const float kw = ImGui::CalcTextSize(keys).x;
        ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - kw));
        ImGui::TextColored(kMuted, "%s", keys);
    });
}

// ── działania ────────────────────────────────────────────────────────────────

void App::start() {
    stop_playback();
    recognized_file_ = source_ == 2 ? std::filesystem::path{file_path_} : std::filesystem::path{};
    EngineConfig cfg;
    const auto device = device_ < 0 ? std::nullopt : std::optional<std::size_t>{static_cast<std::size_t>(device_)};
    switch (source_) {
        case 0: cfg.input = LoopbackInput{device}; break;
        case 1: cfg.input = MicrophoneInput{device}; break;
        default:
            if (file_path_.empty()) {
                notice_ = "Wybierz plik z nagraniem";
                return;
            }
            cfg.input = FileInput{file_path_};
    }
    cfg.model_dir = model_dir_;
    cfg.threads = threads_;
    cfg.pause = pause_;
    cfg.overlay = overlay_ && source_ != 2;  // plik rozpoznawany szybciej niż mowa: napisy nad filmem przy odtwarzaniu
    cfg.refine = refine_ && refine_available_;
    cfg.overlay_options = {font_px_, lines_, std::chrono::milliseconds{4000}};
    notice_.clear();
    save_settings();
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
    notice_ = std::format("Zapisano {}: {}", text::plural(static_cast<long long>(cues.size()), "blok", "bloki", "bloków"),
                          path->filename().string());
}

void App::copy_text() {
    const auto all = engine_.read([](const EngineView& v) {
        std::string s;
        for (const auto& line : v.lines) s += std::format("[{}] {}\n", line.words.front().start.clock(), line.text);
        return s;
    });
    ImGui::SetClipboardText(all.c_str());
    notice_ = all.empty() ? "Nie ma jeszcze tekstu" : "Skopiowano do schowka";
}

// ── odtwarzanie pliku z napisami ─────────────────────────────────────────────

void App::playback_bar() {
    const bool has_text = engine_.read([](const EngineView& v) { return !v.lines.empty(); });
    if (recognized_file_.empty() || !has_text || engine_.busy()) return;
    const bool playing = player_ && player_->playing();
    if (tool_button(playing ? kIconPause : kIconPlay, playing ? "Pauza" : "Odtwórz z napisami")) {
        if (playing) {
            player_->pause();
        } else {
            start_playback();
        }
    }
    if (!player_) {
        ImGui::SetItemTooltip("Odtwarza plik na głośnikach; napisy pojawiają się razem ze słowami");
        return;
    }
    ImGui::SameLine();
    if (tool_button(kIconStop, "Stop")) {
        stop_playback();
        return;
    }
    ImGui::SameLine();
    const auto length = static_cast<float>(player_->duration().count());
    float at = drag_seconds_.value_or(static_cast<float>(player_->position().seconds()));
    const auto shown = std::format("{} / {}", Timecode::from_seconds(at).clock(), Timecode::from_seconds(length).clock());
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::SliderFloat("##position", &at, 0.0f, length, shown.c_str(), ImGuiSliderFlags_NoInput);
    if (ImGui::IsItemActive()) drag_seconds_ = at;
    if (ImGui::IsItemDeactivated()) {
        seek_playback(Timecode::from_seconds(at));
        drag_seconds_.reset();
    }
}

void App::start_playback() {
    if (!player_) {
        auto opened = Player::open(recognized_file_);
        if (!opened) {
            notice_ = opened.error();
            return;
        }
        player_.emplace(std::move(*opened));
    }
    if (player_->finished()) seek_playback(Timecode{});
    if (overlay_ && !player_overlay_) {
        if (auto opened = Overlay::open({font_px_, lines_, std::chrono::milliseconds{4000}})) {
            player_overlay_.emplace(std::move(*opened));
        } else {
            notice_ = opened.error();
        }
    }
    player_->play();
}

void App::stop_playback() {
    player_.reset();
    player_overlay_.reset();
    drag_seconds_.reset();
    play_line_ = kNoLine;
    play_words_ = 0;
}

void App::seek_playback(Timecode at) {
    player_->seek(at);
    // napisy nad filmem od nowa: po przewinięciu wstecz stare zdania nie mogą zostać
    if (player_overlay_) {
        player_overlay_.reset();
        if (auto opened = Overlay::open({font_px_, lines_, std::chrono::milliseconds{4000}})) player_overlay_.emplace(std::move(*opened));
    }
    play_line_ = kNoLine;
    play_words_ = 0;
}

/** Co klatkę: zdanie i słowa, które padły do chwili odtwarzania, trafiają na ekran. */
void App::playback_tick() {
    if (!player_) return;
    if (player_->finished()) player_->pause();
    const auto at = player_->position();
    engine_.read([&](const EngineView& v) {
        const auto next = std::ranges::upper_bound(v.lines, at, {}, [](const Line& l) { return l.words.front().start; });
        if (next == v.lines.begin()) return;
        const auto line = static_cast<std::size_t>(next - v.lines.begin()) - 1;
        const auto words = spoken_words(v.lines[line].words, at);
        if (line == play_line_ && words == play_words_) return;
        if (player_overlay_) {
            if (play_line_ != kNoLine && play_line_ < line) player_overlay_->show_final(v.lines[play_line_].text);
            const auto said = std::span{v.lines[line].words}.first(words);
            player_overlay_->show_partial(text::join(said | std::views::transform(&Word::text), " "));
        }
        scroll_to_line_ = line != play_line_;
        play_line_ = line;
        play_words_ = words;
    });
}

// ── pomoc ────────────────────────────────────────────────────────────────────

void App::help_window() {
    if (!show_help_) return;
    ImGui::SetNextWindowSize(ImVec2(640 * scale_, 560 * scale_), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(1.0f);
    if (ImGui::Begin("Jak używać LiveSubs", &show_help_)) {
        ImGui::PushTextWrapPos(0.0f);
        auto section = [&](const char* title) {
            ImGui::Dummy(ImVec2{0, 4 * scale_});
            ImGui::PushFont(fonts_.bold, 0.0f);
            ImGui::TextColored(kAccent, "%s", title);
            ImGui::PopFont();
        };
        section("Co robi program");
        ImGui::TextUnformatted(
            "LiveSubs na bieżąco zamienia angielską mowę na napisy. Rozpoznawanie działa na tym komputerze, "
            "bez internetu: szybki model wypisuje słowa od razu, a dokładniejszy poprawia je co ok. 1 s.");
        section("Krok po kroku");
        bullet("Wybierz, skąd jest dźwięk: dźwięk komputera (np. film na YouTube), mikrofon albo plik.");
        bullet("Zostaw „Nad filmem” włączone, jeśli napisy mają być widoczne na filmie (także na pełnym ekranie).");
        bullet("Naciśnij „Rozpocznij” i włącz film. Szary wiersz z żółtymi słowami to zdanie w trakcie; "
               "po pauzie staje się zwykłym wierszem z czasem.");
        bullet("„Zatrzymaj” kończy (ostatnie zdanie zostaje domknięte). „Zapisz” (Ctrl+S) zapisuje napisy jako "
               "SRT, WebVTT albo TXT; SRT można dołączyć do filmu np. w VLC.");
        bullet("Plik audio jest rozpoznawany najszybciej, jak się da. Potem „Odtwórz z napisami” (po prawej) odtwarza "
               "go na głośnikach, a napisy – nad filmem i w oknie – pojawiają się razem ze słowami. Suwak przewija.");
        section("Gdy coś nie działa");
        bullet("Brak tekstu przy „dźwięku komputera”: w ustawieniach zaawansowanych wybierz urządzenie, na którym "
               "naprawdę gra dźwięk (przycisk Odśwież po podłączeniu słuchawek).");
        bullet("„nie ma katalogu modelu”: uruchom pobierz_modele.bat (folder programu).");
        bullet("Napisy się spóźniają: wybierz „Najszybciej” albo zwiększ liczbę wątków (ustawienia zaawansowane).");
        section("Ograniczenia");
        ImGui::TextUnformatted("Tylko język angielski. Napisy pojawiają się ok. 0,5–1 s po wypowiedzeniu słów "
                               "(model musi usłyszeć kawałek dalej).");
        section("Skróty");
        ImGui::TextUnformatted("F1 – ta pomoc,  Ctrl+S – zapis napisów,  Alt+F4 – zakończenie.");
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
}

void App::about_window() {
    if (!show_about_) return;
    ImGui::SetNextWindowSize(ImVec2(620 * scale_, 480 * scale_), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(1.0f);
    if (ImGui::Begin("O programie", &show_about_)) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::PushFont(fonts_.bold, ImGui::GetStyle().FontSizeBase * 1.3f);
        ImGui::Text("%s %s", kProjectName.data(), kVersion.data());
        ImGui::PopFont();
        ImGui::TextColored(kMuted, "Napisy na żywo do angielskiej mowy. Projekt na zajęcia z Programowania "
                                   "zaawansowanego w C++.");
        ImGui::Dummy(ImVec2{0, 6 * scale_});
        ImGui::PushFont(fonts_.bold, 0.0f);
        ImGui::TextUnformatted("Biblioteki i modele");
        ImGui::PopFont();
        if (ImGui::BeginTable("libs", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
            const char* rows[][2] = {
                {"sherpa-onnx 2.0.3 + ONNX Runtime", "Apache-2.0 / MIT"},
                {"model NVIDIA FastConformer streaming", "CC BY 4.0"},
                {"model Parakeet Ultra (Moondream, na bazie NVIDIA Parakeet v3)", "CC BY 4.0"},
                {"miniaudio 0.11.26", "public domain / MIT-0"},
                {"Dear ImGui 1.92.9b", "MIT"},
                {"Boost.Lockfree", "BSL-1.0"},
                {"Catch2 (testy)", "BSL-1.0"},
                {"ikony: Segoe MDL2 Assets (czcionka systemu Windows)", "Microsoft"},
            };
            for (const auto& [name, licence] : rows) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(name);
                ImGui::TableNextColumn();
                ImGui::TextColored(kMuted, "%s", licence);
            }
            ImGui::EndTable();
        }
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
}

}  // namespace livesubs::gui
