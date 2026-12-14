#pragma once
// Okno LiveSubs (Dear ImGui). Po lewej trzy proste kroki (skąd dźwięk, czy
// pokazywać napisy nad filmem, dokładnie czy szybko) i duży przycisk
// „Rozpocznij”; szczegóły (urządzenie, model, pauza, wątki) schowane w
// „Ustawieniach zaawansowanych”. Po prawej tekst jak w dokumencie: duże
// litery, czas z boku, zdanie w trakcie w stylu karaoke. Rozpoznany plik
// można odtworzyć z napisami zgranymi ze słowami. Ustawienia są
// zapamiętywane między uruchomieniami (%APPDATA%\LiveSubs\settings.ini).

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <windows.h>

#include "overlay/overlay.hpp"

#include "audio/audio.hpp"
#include "overlay/captions.hpp"
#include "gui/engine.hpp"

struct ImFont;

namespace livesubs::gui {

/** Czcionki okna: zwykła i półgruba (nagłówki, przyciski), obie ze znakami ikon. */
struct Fonts {
    ImFont* regular = nullptr;
    ImFont* bold = nullptr;
};

/** Czytelna nazwa modelu z nazwy katalogu. */
std::string model_label(std::string_view dir_name);

class App {
public:
    /** start_file: plik podany przy uruchomieniu (wiersz poleceń, upuszczony na ikonę): od razu rozpoznawany. */
    App(HWND hwnd, float scale, Fonts fonts, std::optional<std::filesystem::path> start_file = std::nullopt);
    ~App();
    App(const App&) = delete;
    App& operator=(const App&) = delete;

    /** Jedna klatka interfejsu (wołane w pętli okna). */
    void frame();

private:
    void header();
    void settings_panel();
    void advanced_settings();
    void start_button();
    void transcript_panel();
    void playback_bar();
    void empty_state();
    void status_bar();
    void help_window();
    void about_window();

    void start();
    void save_subtitles();
    void copy_text();
    void start_playback();
    void stop_playback();
    void seek_playback(Timecode at);
    void playback_tick();
    void refresh_devices();
    void check_model();
    void find_models();
    void load_settings();
    void save_settings() const;

    HWND hwnd_;
    float scale_;
    Fonts fonts_;
    Engine engine_;

    // ustawienia
    int source_ = 0;     // 0 dźwięk komputera, 1 mikrofon, 2 plik
    int device_ = -1;    // -1: urządzenie domyślne
    std::vector<DeviceInfo> playback_, capture_;
    std::string devices_error_;
    std::string file_path_;
    std::string model_dir_;
    std::vector<std::pair<std::string, std::string>> models_;  // (nazwa, katalog) modeli obok domyślnego
    std::string model_checked_;  // dla jakiej ścieżki jest model_status_
    std::string model_status_;   // pusty = model jest
    float pause_ = 0.6f;
    int threads_ = 2;
    bool overlay_ = true;
    bool refine_ = true;
    bool refine_available_ = false;
    int font_px_ = 32;
    int lines_ = 2;

    // okna i komunikaty
    bool show_help_ = false;
    bool show_about_ = false;
    std::string notice_;
    std::size_t seen_version_ = 0;
    std::string live_text_;               // zdanie w trakcie, jak ostatnio narysowane
    std::vector<CaptionWord> live_words_; // jego słowa z chwilą pojawienia się (karaoke)
    bool autostart_ = false;

    // odtwarzanie rozpoznanego pliku z napisami
    static constexpr std::size_t kNoLine = static_cast<std::size_t>(-1);
    std::filesystem::path recognized_file_;  // plik, którego tekst jest po prawej
    std::optional<Player> player_;
    std::optional<Overlay> player_overlay_;
    std::optional<float> drag_seconds_;      // suwak przesuwany myszą
    std::size_t play_line_ = kNoLine;        // zdanie, które teraz pada
    std::size_t play_words_ = 0;             // ile jego słów już padło
    bool scroll_to_line_ = false;
};

}  // namespace livesubs::gui
