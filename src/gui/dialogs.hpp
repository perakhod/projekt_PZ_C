#pragma once
// Okna wyboru pliku i katalogu Windows (IFileOpenDialog / IFileSaveDialog).

#include <filesystem>
#include <optional>
#include <string_view>

#include <windows.h>

namespace livesubs::gui {

/** Plik audio do rozpoznania. */
std::optional<std::filesystem::path> choose_audio_file(HWND owner);
/** Katalog modelu. */
std::optional<std::filesystem::path> choose_folder(HWND owner, const std::filesystem::path& start);
/** Gdzie zapisać napisy (SRT, WebVTT, tekst; rozszerzenie z wybranego typu). */
std::optional<std::filesystem::path> choose_subtitle_file(HWND owner, std::wstring_view default_name);

}  // namespace livesubs::gui
