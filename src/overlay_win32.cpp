// Napisy na ekranie w Windows: warstwowe okno (WS_EX_LAYERED) z kanałem alfa
// na piksel, rysowane przez Direct2D do bitmapy i wystawiane przez
// UpdateLayeredWindow. Wątek okna ma własną pętlę komunikatów; wątek
// rozpoznawania tylko podmienia tekst pod muteksem i budzi okno komunikatem.

#include "overlay.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <future>
#include <mutex>
#include <ranges>
#include <thread>
#include <vector>

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include "text.hpp"

namespace livesubs {

namespace {

using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;

constexpr UINT kUpdate = WM_APP + 1;   // nowy tekst
constexpr UINT_PTR kTimer = 1;         // sprawdzanie, czy schować
constexpr wchar_t kClassName[] = L"LiveSubsOverlay";

std::wstring widen(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

}  // namespace

struct Overlay::Impl {
    Options options;

    // wspólne dla obu wątków
    std::mutex mutex;
    std::string final_text;     // ostatnie zakończone zdanie
    std::string partial_text;   // zdanie w trakcie
    Clock::time_point updated = Clock::now();
    std::atomic<HWND> hwnd = nullptr;  // pisany w wątku okna, czytany w wątku rozpoznawania

    // tylko wątek okna
    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IDWriteTextFormat> format;
    bool visible = false;

    std::jthread thread;

    void set(std::string* target, std::string text, bool clear_partial) {
        {
            std::scoped_lock lock{mutex};
            *target = std::move(text);
            if (clear_partial) partial_text.clear();
            updated = Clock::now();
        }
        if (HWND h = hwnd.load()) PostMessageW(h, kUpdate, 0, 0);
    }

    // ── wątek okna ─────────────────────────────────────────────────────────

    void run(std::stop_token stop, std::promise<std::expected<void, std::string>>& ready) {
        // ostre litery na ekranach ze skalowaniem (125 %, 150 %)
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        if (auto ok = create(); !ok) {
            ready.set_value(std::unexpected(ok.error()));
            return;
        }
        ready.set_value({});
        // zamknięcie z destruktora: stop_token -> WM_CLOSE do okna
        std::stop_callback on_stop{stop, [this] { PostMessageW(hwnd.load(), WM_CLOSE, 0, 0); }};
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    std::expected<void, std::string> create() {
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf())) ||
            FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                       reinterpret_cast<IUnknown**>(dwrite.GetAddressOf())))) {
            return std::unexpected(std::string{"Direct2D / DirectWrite niedostępne"});
        }
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &Impl::wndproc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);  // drugi raz (ponowne otwarcie) zwraca błąd, ale klasa już jest
        // warstwowe (alfa na piksel), przezroczyste dla myszy, zawsze na wierzchu,
        // bez przycisku na pasku zadań, nie zabiera fokusu
        hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                               kClassName, L"LiveSubs", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, this);
        if (!hwnd) return std::unexpected(std::string{"nie można utworzyć okna napisów"});
        SetTimer(hwnd, kTimer, 200, nullptr);
        return {};
    }

    static LRESULT CALLBACK wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            SetWindowLongPtrW(h, GWLP_USERDATA,
                              reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
        }
        auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        switch (msg) {
            case kUpdate:
            case WM_TIMER:
            case WM_DISPLAYCHANGE:
                if (self) self->render();
                return 0;
            case WM_CLOSE:
                DestroyWindow(h);
                return 0;
            case WM_DESTROY:
                KillTimer(h, kTimer);
                PostQuitMessage(0);
                return 0;
            default:
                return DefWindowProcW(h, msg, wp, lp);
        }
    }

    /** Tekst do pokazania: zakończone zdanie i dalej to w trakcie (jak przewijane napisy). */
    std::string current_text() {
        std::scoped_lock lock{mutex};
        if (Clock::now() - updated > options.hide_after) return {};
        if (partial_text.empty()) return text::sentence_case(final_text);
        if (final_text.empty()) return text::sentence_case(partial_text);
        return text::sentence_case(final_text) + " " + text::sentence_case(partial_text);
    }

    ComPtr<IDWriteTextLayout> layout(const std::wstring& s, float width) {
        ComPtr<IDWriteTextLayout> l;
        dwrite->CreateTextLayout(s.data(), static_cast<UINT32>(s.size()), format.Get(), width, 10000.0f, l.GetAddressOf());
        return l;
    }

    static UINT32 line_count(IDWriteTextLayout* l) {
        UINT32 n = 0;
        l->GetLineMetrics(nullptr, 0, &n);
        return n;
    }

    void render() {
        const auto utf8 = current_text();
        if (utf8.empty()) {
            if (visible) ShowWindow(hwnd, SW_HIDE);
            visible = false;
            return;
        }
        // ekran, na którym jest okno pierwszoplanowe (film), i jego skalowanie
        HMONITOR mon = MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        GetMonitorInfoW(mon, &mi);
        const RECT screen = mi.rcMonitor;
        const float scale = static_cast<float>(GetDpiForWindow(hwnd)) / 96.0f;
        const float font = static_cast<float>(options.font_px) * scale;
        if (!format || format->GetFontSize() != font) {
            format.Reset();
            dwrite->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL,
                                     DWRITE_FONT_STRETCH_NORMAL, font, L"en-us", format.GetAddressOf());
            format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        const auto screen_w = static_cast<float>(screen.right - screen.left);
        const auto screen_h = static_cast<float>(screen.bottom - screen.top);
        const float max_w = screen_w * 0.7f;
        const float pad_x = font * 0.6f, pad_y = font * 0.3f;

        // najświeższe słowa, które mieszczą się w `lines` wierszach: wyszukiwanie
        // binarne po pierwszym pokazywanym słowie
        const auto words = text::split_words(utf8);
        auto from = [&](std::size_t i) {
            return widen(text::join(std::span{words}.subspan(i), " "));
        };
        std::size_t lo = 0, hi = words.empty() ? 0 : words.size() - 1;
        while (lo < hi) {
            const auto mid = (lo + hi) / 2;
            if (line_count(layout(from(mid), max_w).Get()) <= static_cast<UINT32>(options.lines)) hi = mid;
            else lo = mid + 1;
        }
        auto shown = layout(from(lo), max_w);
        DWRITE_TEXT_METRICS m{};
        shown->GetMetrics(&m);

        const int w = static_cast<int>(std::ceil(m.width + 2 * pad_x));
        const int h = static_cast<int>(std::ceil(m.height + 2 * pad_y));
        const POINT pos{screen.left + static_cast<LONG>((screen_w - static_cast<float>(w)) / 2),
                        screen.top + static_cast<LONG>(screen_h * 0.9f) - h};
        draw(shown.Get(), m, w, h, pos, pad_x, pad_y);
    }

    void draw(IDWriteTextLayout* l, const DWRITE_TEXT_METRICS& m, int w, int h, POINT pos, float pad_x, float pad_y) {
        // bitmapa 32-bitowa z kanałem alfa (wstępnie przemnożonym) jako tło okna
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HDC screen_dc = GetDC(nullptr);
        HDC mem = CreateCompatibleDC(screen_dc);
        HBITMAP bmp = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        HGDIOBJ old = SelectObject(mem, bmp);

        const auto props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        ComPtr<ID2D1DCRenderTarget> rt;
        const RECT rc{0, 0, w, h};
        if (SUCCEEDED(d2d->CreateDCRenderTarget(&props, rt.GetAddressOf())) && SUCCEEDED(rt->BindDC(mem, &rc))) {
            ComPtr<ID2D1SolidColorBrush> bg, fg;
            rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.62f), bg.GetAddressOf());
            rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), fg.GetAddressOf());
            rt->BeginDraw();
            rt->Clear(D2D1::ColorF(0, 0, 0, 0));
            const float r = pad_y;
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(0, 0, static_cast<float>(w), static_cast<float>(h)), r, r),
                                     bg.Get());
            // układ tekstu ma szerokość max_w i wyrównanie do środka: przesunięcie do ramki
            rt->DrawTextLayout(D2D1::Point2F(pad_x - m.left, pad_y - m.top), l, fg.Get());
            rt->EndDraw();
        }

        SIZE size{w, h};
        POINT src{0, 0};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        UpdateLayeredWindow(hwnd, screen_dc, &pos, &size, mem, &src, 0, &blend, ULW_ALPHA);
        if (!visible) ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        visible = true;
        // pełnoekranowa przeglądarka też bywa „na wierzchu”: przypomnij kolejność
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        ReleaseDC(nullptr, screen_dc);
    }
};

Overlay::Overlay(std::unique_ptr<Impl> impl) : impl_{std::move(impl)} {}
Overlay::Overlay(Overlay&&) noexcept = default;
Overlay& Overlay::operator=(Overlay&&) noexcept = default;
// jthread w Impl: request_stop() (-> WM_CLOSE) i join() przy niszczeniu
Overlay::~Overlay() = default;

std::expected<Overlay, std::string> Overlay::open(Options options) {
    auto impl = std::make_unique<Impl>();
    impl->options = options;
    std::promise<std::expected<void, std::string>> ready;
    auto started = ready.get_future();
    impl->thread = std::jthread{[self = impl.get(), &ready](std::stop_token st) { self->run(st, ready); }};
    if (auto ok = started.get(); !ok) return std::unexpected(ok.error());
    return Overlay{std::move(impl)};
}

void Overlay::show_partial(std::string text) { impl_->set(&impl_->partial_text, std::move(text), false); }

void Overlay::show_final(std::string text) { impl_->set(&impl_->final_text, std::move(text), true); }

}  // namespace livesubs
