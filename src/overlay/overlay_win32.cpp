// Napisy na ekranie w Windows: warstwowe okno (WS_EX_LAYERED) z kanałem alfa
// na piksel, rysowane przez Direct2D do bitmapy i wystawiane przez
// UpdateLayeredWindow. Wątek okna ma własną pętlę komunikatów; wątek
// rozpoznawania tylko dokłada zdarzenia do kolejki pod muteksem i budzi okno.
//
// Układ tekstu: CaptionBoard (captions.hpp) – tekst od lewej od stałej
// krawędzi, słowa nie skaczą, pełny wiersz płynnie odjeżdża w górę, najnowsze
// słowa wyróżnione jak w karaoke, po ciszy napisy łagodnie gasną. Tło
// obejmuje tylko tekst (wysokość według zajętych wierszy, szerokość według
// najdłuższego) i płynnie zmienia rozmiar; stała duża ramka z jednym krótkim
// zdaniem na dole wyglądała jak pusty prostokąt.

#include "overlay/overlay.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <future>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
#include <vector>

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include "overlay/captions.hpp"

namespace livesubs {

namespace {

using Microsoft::WRL::ComPtr;
using namespace std::chrono_literals;

constexpr UINT kUpdate = WM_APP + 1;   // nowy tekst
constexpr UINT_PTR kTimer = 1;         // animacje i chowanie
constexpr wchar_t kClassName[] = L"LiveSubsOverlay";

constexpr auto kScrollTime = 260ms;    // przewinięcie wiersza w górę
constexpr auto kWordFadeIn = 140ms;    // pojawienie się słowa
constexpr auto kFadeOut = 500ms;       // gaśnięcie po ciszy
constexpr float kBoxEase = 0.09f;      // stała czasu zmiany rozmiaru tła, s

std::wstring widen(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

D2D1_COLOR_F mix(D2D1_COLOR_F a, D2D1_COLOR_F b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}

float fraction(SteadyClock::duration elapsed, SteadyClock::duration total) {
    return std::clamp(std::chrono::duration<float>(elapsed).count() / std::chrono::duration<float>(total).count(), 0.0f, 1.0f);
}

// kolory: tekst biały (zakończone zdania tylko odrobinę ciemniejsze – szare
// były słabo czytelne na jasnym obrazie), najnowsze słowa żółte (karaoke)
constexpr D2D1_COLOR_F kCurrent{1.0f, 1.0f, 1.0f, 1.0f};
constexpr D2D1_COLOR_F kFinished{0.95f, 0.95f, 0.95f, 1.0f};
constexpr D2D1_COLOR_F kShadow{0.0f, 0.0f, 0.0f, 0.9f};
constexpr D2D1_COLOR_F kHighlight{1.0f, 0.84f, 0.28f, 1.0f};

}  // namespace

struct Overlay::Impl {
    Options options;

    // wspólne dla obu wątków
    struct Event {
        bool final;
        std::string text;
    };
    std::mutex mutex;
    std::vector<Event> events;
    std::atomic<HWND> hwnd = nullptr;  // pisany w wątku okna, czytany w wątku rozpoznawania

    // tylko wątek okna
    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IDWriteTextFormat> format;
    std::unordered_map<std::string, float> widths;  // pomiar słów (te same słowa wracają)
    std::optional<CaptionBoard> board;
    float font = 0, line_h = 0, pad_x = 0, pad_y = 0;
    UINT dpi = 0;
    bool visible = false;
    UINT timer_ms = 0;
    // tło: bieżący rozmiar (płynnie dąży do rozmiaru tekstu)
    float box_w = 0, box_h = 0;
    SteadyClock::time_point last_frame{};

    std::jthread thread;

    void push(bool final, std::string text) {
        {
            std::scoped_lock lock{mutex};
            events.push_back({final, std::move(text)});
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
        set_timer(200);
        return {};
    }

    void set_timer(UINT ms) {
        if (ms == timer_ms) return;
        timer_ms = ms;
        SetTimer(hwnd, kTimer, ms, nullptr);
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

    /** Szerokość słowa w pikselach (DirectWrite), z pamięcią podręczną. */
    float measure(std::string_view word) {
        const std::string key{word};
        if (const auto it = widths.find(key); it != widths.end()) return it->second;
        const auto w = widen(word);
        ComPtr<IDWriteTextLayout> l;
        dwrite->CreateTextLayout(w.data(), static_cast<UINT32>(w.size()), format.Get(), 100000.0f, 1000.0f,
                                 l.GetAddressOf());
        DWRITE_TEXT_METRICS m{};
        l->GetMetrics(&m);
        widths.emplace(key, m.widthIncludingTrailingWhitespace);
        return m.widthIncludingTrailingWhitespace;
    }

    /** Czcionka i układ dla skalowania ekranu (przy pierwszym tekście i po zmianie DPI). */
    void setup(RECT screen) {
        const UINT now_dpi = GetDpiForWindow(hwnd);
        if (board && now_dpi == dpi) return;
        dpi = now_dpi;
        const float scale = static_cast<float>(dpi) / 96.0f;
        font = static_cast<float>(options.font_px) * scale;
        line_h = font * 1.32f;
        pad_x = font * 0.65f;
        pad_y = font * 0.35f;
        format.Reset();
        widths.clear();
        dwrite->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL,
                                 DWRITE_FONT_STRETCH_NORMAL, font, L"en-us", format.GetAddressOf());
        format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        // ok. 42 znaki w wierszu (jak w napisach telewizyjnych), nie szerzej niż 70 % ekranu
        const auto screen_w = static_cast<float>(screen.right - screen.left);
        const float max_width = std::min(screen_w * 0.7f, font * 23.0f);
        CaptionBoard::Layout layout{max_width, measure("a a") - 2 * measure("a"),
                                    static_cast<std::size_t>(std::max(options.lines, 1))};
        board.emplace(layout, [this](std::string_view w) { return measure(w); });
    }

    void hide() {
        if (visible) ShowWindow(hwnd, SW_HIDE);
        visible = false;
        box_w = box_h = 0;  // po ponownym pokazaniu tło od razu w rozmiarze tekstu
        set_timer(200);
    }

    void render() {
        const auto now = SteadyClock::now();
        // ekran, na którym jest okno pierwszoplanowe (film)
        HMONITOR mon = MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        GetMonitorInfoW(mon, &mi);
        const RECT screen = mi.rcMonitor;
        setup(screen);

        std::vector<Event> pending;
        {
            std::scoped_lock lock{mutex};
            pending.swap(events);
        }
        for (const auto& e : pending) {
            if (e.final) board->final(e.text, now);
            else board->partial(e.text, now);
        }

        // po ciszy: łagodne zgaszenie, potem ukrycie i wyczyszczenie
        float alpha = 1.0f;
        const auto quiet_since = board->last_change() + options.hide_after;
        if (now > quiet_since) {
            alpha = 1.0f - fraction(now - quiet_since, kFadeOut);
            if (alpha <= 0.0f) {
                board->clear();
                return hide();
            }
        }
        const auto& lines = board->lines();
        if (lines.empty()) return hide();

        const auto& layout = board->layout();
        const auto rows = static_cast<float>(layout.lines);
        const int w = static_cast<int>(std::ceil(layout.max_width + 2 * pad_x));
        const int h = static_cast<int>(std::ceil(rows * line_h + 2 * pad_y));
        const auto screen_w = static_cast<float>(screen.right - screen.left);
        const auto screen_h = static_cast<float>(screen.bottom - screen.top);
        const POINT pos{screen.left + static_cast<LONG>((screen_w - static_cast<float>(w)) / 2),
                        screen.top + static_cast<LONG>(screen_h * 0.9f) - h};

        // przewinięcie: wiersze startują linię niżej i dojeżdżają na miejsce
        const float scroll_t = fraction(now - board->last_scroll(), kScrollTime);
        const float offset = line_h * (1.0f - ease_out(scroll_t));
        bool animating = scroll_t < 1.0f || alpha < 1.0f;

        // tło według tekstu: zajęte wiersze (bez odjeżdżającego) i najdłuższy z nich
        std::size_t used = 0;
        float text_w = 0;
        for (std::size_t k = 0; k < lines.size() && used < layout.lines; ++k) {
            const auto& line = lines[lines.size() - 1 - k];
            if (line.words.empty()) continue;
            ++used;
            text_w = std::max(text_w, line.width);
        }
        const float target_w = std::min(static_cast<float>(w), text_w + 2 * pad_x + font * 0.3f);
        const float target_h = static_cast<float>(std::max<std::size_t>(used, 1)) * line_h + 2 * pad_y;
        if (box_w <= 0) {
            box_w = target_w;
            box_h = target_h;
        } else {
            const float dt = std::chrono::duration<float>(now - last_frame).count();
            const float k = 1.0f - std::exp(-std::max(dt, 0.0f) / kBoxEase);
            box_w += (target_w - box_w) * k;
            box_h += (target_h - box_h) * k;
            if (std::abs(target_w - box_w) < 0.5f) box_w = target_w;
            if (std::abs(target_h - box_h) < 0.5f) box_h = target_h;
        }
        last_frame = now;
        animating = animating || box_w != target_w || box_h != target_h;
        const float box_top = static_cast<float>(h) - box_h;

        draw(w, h, pos, D2D1::RectF(0, box_top, box_w, static_cast<float>(h)),
             [&](ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush) {
            rt->PushAxisAlignedClip(D2D1::RectF(0, box_top + pad_y * 0.5f, box_w, static_cast<float>(h) - pad_y * 0.5f),
                                    D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            const float shadow = std::max(1.0f, font * 0.05f);
            // wiersze od dołu: ostatni w najniższym rzędzie, tak jak w telewizji
            const auto n = lines.size();
            for (std::size_t k = 0; k < n; ++k) {
                const auto& line = lines[n - 1 - k];
                const float y = pad_y + (rows - 1.0f - static_cast<float>(k)) * line_h + offset;
                if (y + line_h < 0) continue;
                // wiersz odjeżdżający w górę wygasa razem z przewinięciem
                const float row_alpha = k >= layout.lines ? (1.0f - ease_out(scroll_t)) : 1.0f;
                float x = pad_x;
                for (const auto& word : line.words) {
                    const float hl = highlight(word.appeared, now);
                    const float in = fraction(now - word.appeared, kWordFadeIn);
                    animating = animating || hl > 0.0f || in < 1.0f;
                    const float a = alpha * row_alpha * in;
                    const auto text = widen(word.text);
                    // cień pod literami: czytelność na jasnym obrazie
                    auto sc = kShadow;
                    sc.a *= a;
                    brush->SetColor(sc);
                    rt->DrawText(text.data(), static_cast<UINT32>(text.size()), format.Get(),
                                  D2D1::RectF(x + shadow, y + shadow, x + shadow + word.width + font, y + shadow + line_h), brush);
                    auto c = mix(word.final ? kFinished : kCurrent, kHighlight, hl);
                    c.a = a;
                    brush->SetColor(c);
                    rt->DrawText(text.data(), static_cast<UINT32>(text.size()), format.Get(),
                                  D2D1::RectF(x, y, x + word.width + font, y + line_h), brush);
                    x += word.width + layout.space;
                }
            }
            rt->PopAxisAlignedClip();
        }, alpha);
        // płynna animacja tylko wtedy, gdy coś się rusza; w spoczynku rzadkie odświeżanie
        set_timer(animating ? 16 : 200);
    }

    template <typename DrawText>
    void draw(int w, int h, POINT pos, D2D1_RECT_F box, DrawText&& draw_text, float alpha) {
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
            ComPtr<ID2D1SolidColorBrush> bg, brush;
            rt->CreateSolidColorBrush(D2D1::ColorF(0.04f, 0.05f, 0.07f, 0.66f * alpha), bg.GetAddressOf());
            rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), brush.GetAddressOf());
            rt->BeginDraw();
            rt->Clear(D2D1::ColorF(0, 0, 0, 0));
            rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);  // przezroczyste tło: bez ClearType
            const float r = pad_y;
            rt->FillRoundedRectangle(D2D1::RoundedRect(box, r, r), bg.Get());
            std::forward<DrawText>(draw_text)(rt.Get(), brush.Get());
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

void Overlay::show_partial(std::string text) { impl_->push(false, std::move(text)); }

void Overlay::show_final(std::string text) { impl_->push(true, std::move(text)); }

}  // namespace livesubs
