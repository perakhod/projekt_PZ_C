#pragma once
// Okno LiveSubs (Dear ImGui): ustawienia po lewej, tekst po prawej, pasek
// stanu na dole, menu „Pomoc” z instrukcją i informacją o programie.

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <windows.h>

#include "audio.hpp"
#include "captions.hpp"
#include "engine.hpp"
#include "refiner.hpp"

namespace livesubs::gui {

/** Czytelna nazwa modelu z nazwy katalogu. */
std::string model_label(std::string_view dir_name);

class App {
public:
    /** start_file: plik podany przy uruchomieniu (wiersz poleceń, upuszczony na ikonę): od razu rozpoznawany. */
    App(HWND hwnd, float scale, std::optional<std::filesystem::path> start_file = std::nullopt);

    /** Jedna klatka interfejsu (wołane w pętli okna). */
    void frame();

private:
    void menu_bar();
    void settings_panel();
    void transcript_panel();
    void status_bar();
    void help_window();
    void about_window();

    void start();
    void save_subtitles();
    void copy_text();
    void refresh_devices();
    void check_model();
    void find_models();

    HWND hwnd_;
    float scale_;
    Engine engine_;

    // ustawienia
    int source_ = 0;     // 0 dźwięk komputera, 1 mikrofon, 2 plik
    int device_ = -1;    // -1: urządzenie domyślne
    std::vector<DeviceInfo> playback_, capture_;
    std::string devices_error_;
    std::string file_path_;
    bool realtime_ = false;
    std::string model_dir_;
    std::vector<std::pair<std::string, std::string>> models_;  // (nazwa, katalog) modeli obok domyślnego
    std::string model_checked_;  // dla jakiej ścieżki jest model_status_
    std::string model_status_;   // pusty = model jest
    float pause_ = 0.6f;
    int threads_ = 2;
    bool overlay_ = false;
    bool refine_ = true;
    bool refine_available_ = false;
    bool gpu_ = true;
    bool gpu_available_ = directml_available();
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
};

}  // namespace livesubs::gui
