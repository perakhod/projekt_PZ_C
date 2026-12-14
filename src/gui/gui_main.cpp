// LiveSubs – wersja okienkowa. Okno Win32 z Direct3D 11, interfejs Dear ImGui
// (na podstawie przykładu examples/example_win32_directx11 z repozytorium
// Dear ImGui, licencja MIT). Logika interfejsu: app.cpp, rozpoznawanie: engine.cpp.

#include <filesystem>
#include <optional>

#include <d3d11.h>
#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>
#include <objbase.h>
#include <shellapi.h>
#include <windows.h>
#include <wrl/client.h>

#include "gui/app.hpp"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {

using Microsoft::WRL::ComPtr;

/** Urządzenie Direct3D i łańcuch wymiany ramek okna. */
struct Graphics {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> swap_chain;
    ComPtr<ID3D11RenderTargetView> target;
    UINT resize_w = 0, resize_h = 0;  // zmiana rozmiaru wykonywana między klatkami
    bool occluded = false;

    bool create(HWND hwnd) {
        DXGI_SWAP_CHAIN_DESC sd{};
        sd.BufferCount = 2;
        sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sd.BufferDesc.RefreshRate = {60, 1};
        sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.OutputWindow = hwnd;
        sd.SampleDesc.Count = 1;
        sd.Windowed = TRUE;
        sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
        D3D_FEATURE_LEVEL got{};
        HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2, D3D11_SDK_VERSION,
                                                   &sd, swap_chain.GetAddressOf(), device.GetAddressOf(), &got,
                                                   context.GetAddressOf());
        if (hr == DXGI_ERROR_UNSUPPORTED) {  // bez sprzętowej grafiki: WARP (programowo)
            hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &sd,
                                               swap_chain.GetAddressOf(), device.GetAddressOf(), &got, context.GetAddressOf());
        }
        if (FAILED(hr)) return false;
        create_target();
        return true;
    }

    void create_target() {
        ComPtr<ID3D11Texture2D> back;
        swap_chain->GetBuffer(0, IID_PPV_ARGS(back.GetAddressOf()));
        device->CreateRenderTargetView(back.Get(), nullptr, target.ReleaseAndGetAddressOf());
    }
};

Graphics g_gfx;

LRESULT WINAPI wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return true;
    switch (msg) {
        case WM_SIZE:
            if (wp == SIZE_MINIMIZED) return 0;
            g_gfx.resize_w = LOWORD(lp);
            g_gfx.resize_h = HIWORD(lp);
            return 0;
        case WM_SYSCOMMAND:
            if ((wp & 0xfff0) == SC_KEYMENU) return 0;  // Alt nie otwiera menu systemowego
            break;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/** Kolor z zapisu szesnastkowego 0xRRGGBB. */
ImVec4 rgb(unsigned v, float a = 1.0f) {
    return {((v >> 16) & 0xFF) / 255.0f, ((v >> 8) & 0xFF) / 255.0f, (v & 0xFF) / 255.0f, a};
}

constexpr unsigned kBackground = 0x111318;  // tło okna (także kolor czyszczenia ramki)

/**
 * Wygląd: ciemny motyw z akcentem niebieskofioletowym, zaokrąglenia, większe
 * odstępy; czcionki systemowe Segoe UI (zwykła i półgruba) z dołączonymi
 * ikonami Segoe MDL2 Assets (Windows 10/11). Polskie znaki i cyrylica w
 * nazwach urządzeń: od wersji 1.92 znaki rasteryzowane na żądanie.
 */
livesubs::gui::Fonts setup_style(float scale) {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 0.0f;
    style.ChildRounding = 10.0f;
    style.FrameRounding = 8.0f;
    style.GrabRounding = 8.0f;
    style.PopupRounding = 8.0f;
    style.TabRounding = 8.0f;
    style.WindowBorderSize = 0.0f;
    style.ChildBorderSize = 0.0f;
    style.PopupBorderSize = 1.0f;
    style.FramePadding = ImVec2(12, 7);
    style.ItemSpacing = ImVec2(10, 9);
    style.ItemInnerSpacing = ImVec2(8, 6);
    style.WindowPadding = ImVec2(16, 12);
    style.ScrollbarSize = 12.0f;
    style.ScrollbarRounding = 8.0f;
    style.GrabMinSize = 14.0f;
    style.SeparatorTextBorderSize = 1.0f;
    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
    style.FontSizeBase = 17.0f;

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text] = rgb(0xE8EAF0);
    c[ImGuiCol_TextDisabled] = rgb(0x8A90A0);
    c[ImGuiCol_WindowBg] = rgb(kBackground);
    c[ImGuiCol_ChildBg] = rgb(kBackground);
    c[ImGuiCol_PopupBg] = rgb(0x1A1D24);       // także panele okna
    c[ImGuiCol_Border] = rgb(0x2A2F3A);
    c[ImGuiCol_Separator] = rgb(0x2A2F3A);
    c[ImGuiCol_FrameBg] = rgb(0x232731);
    c[ImGuiCol_FrameBgHovered] = rgb(0x2B303C);
    c[ImGuiCol_FrameBgActive] = rgb(0x343A48);
    c[ImGuiCol_Button] = rgb(0x262B36);
    c[ImGuiCol_ButtonHovered] = rgb(0x313748);
    c[ImGuiCol_ButtonActive] = rgb(0x3A4256);
    c[ImGuiCol_Header] = rgb(0x7C9CFF, 0.20f);
    c[ImGuiCol_HeaderHovered] = rgb(0x7C9CFF, 0.28f);
    c[ImGuiCol_HeaderActive] = rgb(0x7C9CFF, 0.36f);
    c[ImGuiCol_CheckMark] = rgb(0x7C9CFF);
    c[ImGuiCol_SliderGrab] = rgb(0x7C9CFF);
    c[ImGuiCol_SliderGrabActive] = rgb(0x9DB4FF);
    c[ImGuiCol_PlotHistogram] = rgb(0x7C9CFF);
    c[ImGuiCol_TitleBg] = rgb(0x1A1D24);
    c[ImGuiCol_TitleBgActive] = rgb(0x232731);
    c[ImGuiCol_ScrollbarBg] = rgb(0x000000, 0.0f);
    c[ImGuiCol_ScrollbarGrab] = rgb(0x343A48);
    c[ImGuiCol_TableRowBgAlt] = rgb(0xFFFFFF, 0.03f);
    c[ImGuiCol_NavCursor] = rgb(0x7C9CFF);

    ImGuiIO& io = ImGui::GetIO();
    wchar_t windir[MAX_PATH]{};
    GetWindowsDirectoryW(windir, MAX_PATH);
    const auto fonts_dir = std::filesystem::path{windir} / "Fonts";
    const auto icons = fonts_dir / "segmdl2.ttf";
    livesubs::gui::Fonts fonts;
    auto load = [&](const char* file) -> ImFont* {
        const auto path = fonts_dir / file;
        if (!std::filesystem::exists(path)) return nullptr;
        ImFont* f = io.Fonts->AddFontFromFileTTF(path.string().c_str());
        if (f && std::filesystem::exists(icons)) {   // ikony dołączone do tej samej czcionki
            ImFontConfig cfg;
            cfg.MergeMode = true;
            cfg.GlyphOffset = ImVec2(0.0f, 2.0f);
            io.Fonts->AddFontFromFileTTF(icons.string().c_str(), 0.0f, &cfg);
        }
        return f;
    };
    fonts.regular = load("segoeui.ttf");
    fonts.bold = load("seguisb.ttf");
    if (!fonts.regular) fonts.regular = io.Fonts->AddFontDefault();
    if (!fonts.bold) fonts.bold = fonts.regular;
    io.FontDefault = fonts.regular;
    return fonts;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);  // okna wyboru plików
    ImGui_ImplWin32_EnableDpiAwareness();
    const float scale = ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY));

    WNDCLASSEXW wc{sizeof(wc), CS_CLASSDC, wnd_proc, 0, 0, instance, LoadIconW(nullptr, IDI_APPLICATION),
                   LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, L"LiveSubsMain", nullptr};
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowW(wc.lpszClassName, L"LiveSubs – napisy na żywo", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                              CW_USEDEFAULT, static_cast<int>(1180 * scale), static_cast<int>(760 * scale), nullptr, nullptr,
                              instance, nullptr);
    if (!g_gfx.create(hwnd)) {
        MessageBoxW(hwnd, L"Nie można uruchomić grafiki Direct3D 11.", L"LiveSubs", MB_ICONERROR);
        return 1;
    }
    ShowWindow(hwnd, SW_SHOWDEFAULT);
    UpdateWindow(hwnd);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;  // bez pliku imgui.ini obok programu
    const auto fonts = setup_style(scale);
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_gfx.device.Get(), g_gfx.context.Get());

    // plik w wierszu poleceń (albo upuszczony na ikonę programu): rozpoznaj od razu
    std::optional<std::filesystem::path> start_file;
    int argc = 0;
    if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        if (argc > 1) start_file = std::filesystem::path{argv[1]};
        LocalFree(argv);
    }

    {
        livesubs::gui::App app{hwnd, scale, fonts, start_file};
        bool done = false;
        while (!done) {
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
                if (msg.message == WM_QUIT) done = true;
            }
            if (done) break;
            // okno zminimalizowane lub zasłonięte: nie rysuj, oszczędzaj procesor dla rozpoznawania
            if (g_gfx.occluded && g_gfx.swap_chain->Present(0, DXGI_PRESENT_TEST) == DXGI_STATUS_OCCLUDED) {
                Sleep(20);
                continue;
            }
            g_gfx.occluded = false;
            if (g_gfx.resize_w != 0 && g_gfx.resize_h != 0) {
                g_gfx.target.Reset();
                g_gfx.swap_chain->ResizeBuffers(0, g_gfx.resize_w, g_gfx.resize_h, DXGI_FORMAT_UNKNOWN, 0);
                g_gfx.resize_w = g_gfx.resize_h = 0;
                g_gfx.create_target();
            }

            ImGui_ImplDX11_NewFrame();
            ImGui_ImplWin32_NewFrame();
            ImGui::NewFrame();
            app.frame();
            ImGui::Render();

            const ImVec4 bg = rgb(kBackground);
            const float clear[4] = {bg.x, bg.y, bg.z, 1.0f};
            ID3D11RenderTargetView* target = g_gfx.target.Get();
            g_gfx.context->OMSetRenderTargets(1, &target, nullptr);
            g_gfx.context->ClearRenderTargetView(target, clear);
            ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
            g_gfx.occluded = g_gfx.swap_chain->Present(1, 0) == DXGI_STATUS_OCCLUDED;  // z synchronizacją pionową
        }
    }  // App (i silnik rozpoznawania) kończy się przed zamknięciem grafiki

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    g_gfx = {};
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    CoUninitialize();
    return 0;
}
