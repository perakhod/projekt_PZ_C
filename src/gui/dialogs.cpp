#include "dialogs.hpp"

#include <array>

#include <shobjidl.h>
#include <wrl/client.h>

namespace livesubs::gui {

namespace {

using Microsoft::WRL::ComPtr;

/** Wybrana ścieżka z okna dialogowego po Show(). */
std::optional<std::filesystem::path> result_path(IFileDialog* dlg) {
    ComPtr<IShellItem> item;
    if (FAILED(dlg->GetResult(item.GetAddressOf()))) return std::nullopt;
    PWSTR raw = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &raw))) return std::nullopt;
    std::filesystem::path p{raw};
    CoTaskMemFree(raw);
    return p;
}

}  // namespace

std::optional<std::filesystem::path> choose_audio_file(HWND owner) {
    ComPtr<IFileOpenDialog> dlg;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dlg.GetAddressOf())))) {
        return std::nullopt;
    }
    const std::array<COMDLG_FILTERSPEC, 2> types{{{L"Dźwięk (WAV, MP3, FLAC)", L"*.wav;*.mp3;*.flac"},
                                                  {L"Wszystkie pliki", L"*.*"}}};
    dlg->SetFileTypes(static_cast<UINT>(types.size()), types.data());
    dlg->SetTitle(L"Plik audio do rozpoznania");
    if (FAILED(dlg->Show(owner))) return std::nullopt;  // także „Anuluj”
    return result_path(dlg.Get());
}

std::optional<std::filesystem::path> choose_folder(HWND owner, const std::filesystem::path& start) {
    ComPtr<IFileOpenDialog> dlg;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dlg.GetAddressOf())))) {
        return std::nullopt;
    }
    DWORD flags = 0;
    dlg->GetOptions(&flags);
    dlg->SetOptions(flags | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    dlg->SetTitle(L"Katalog modelu sherpa-onnx (z plikami encoder/decoder/joiner .onnx i tokens.txt)");
    std::error_code ec;
    if (const auto folder = std::filesystem::absolute(start, ec); !ec && std::filesystem::is_directory(folder, ec)) {
        ComPtr<IShellItem> item;
        if (SUCCEEDED(SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(item.GetAddressOf())))) {
            dlg->SetFolder(item.Get());
        }
    }
    if (FAILED(dlg->Show(owner))) return std::nullopt;
    return result_path(dlg.Get());
}

std::optional<std::filesystem::path> choose_subtitle_file(HWND owner, std::wstring_view default_name) {
    ComPtr<IFileSaveDialog> dlg;
    if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dlg.GetAddressOf())))) {
        return std::nullopt;
    }
    const std::array<COMDLG_FILTERSPEC, 3> types{{{L"Napisy SubRip (*.srt)", L"*.srt"},
                                                  {L"Napisy WebVTT (*.vtt)", L"*.vtt"},
                                                  {L"Tekst z czasem (*.txt)", L"*.txt"}}};
    dlg->SetFileTypes(static_cast<UINT>(types.size()), types.data());
    dlg->SetFileTypeIndex(1);
    dlg->SetDefaultExtension(L"srt");  // dopasowywane do wybranego typu
    dlg->SetFileName(std::wstring{default_name}.c_str());
    dlg->SetTitle(L"Zapisz napisy");
    if (FAILED(dlg->Show(owner))) return std::nullopt;
    return result_path(dlg.Get());
}

}  // namespace livesubs::gui
