// Recoil pull: while enabled and LMB + RMB are held, moves the mouse by a configurable amount.
// Input is injected with SendInput as relative movement, so the target window's style
// (borderless, fullscreen, windowed) does not matter. F1 enables, F2 disables.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <timeapi.h>
#include <windowsx.h>
#include <commctrl.h>
#include <dwmapi.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <string>
#include <thread>
#include <vector>

#include "logic.h"

#ifdef _MSC_VER
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "dwmapi.lib")
#endif

namespace {

constexpr COLORREF kBg = RGB(13, 18, 25), kPanel = RGB(22, 29, 39), kText = RGB(216, 222, 229),
                   kMuted = RGB(125, 135, 148), kGreen = RGB(47, 143, 70),
                   kBlue = RGB(90, 167, 255), kLine = RGB(35, 44, 56), kOff = RGB(68, 76, 87),
                   kHint = RGB(79, 191, 106), kWarn = RGB(224, 160, 64), kErr = RGB(224, 80, 80),
                   kThumb = RGB(42, 48, 58), kThumbEdge = RGB(207, 214, 224);
constexpr int kEditId = 100;
constexpr UINT_PTR kTimerId = 1;

// ---------- input engine ----------

struct Settings {
    std::atomic<int> dy10{82};
    std::atomic<int> dx10{-1};
    std::atomic<int> interval{10};
    std::atomic<bool> enabled{false};
};

bool KeyDown(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

bool MoveMouse(int dx, int dy) {
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dx = dx;
    in.mi.dy = dy;
    in.mi.dwFlags = MOUSEEVENTF_MOVE;
    return SendInput(1, &in, sizeof(INPUT)) == 1;
}

class Engine {
public:
    explicit Engine(Settings& s) : s_(s) {}
    ~Engine() { Stop(); }
    void Start() { th_ = std::thread([this] { Run(); }); }
    void Stop() {
        stop_ = true;
        if (th_.joinable()) th_.join();
    }

private:
    void Run() {
        timeBeginPeriod(1);
        LARGE_INTEGER freq;
        QueryPerformanceFrequency(&freq);
        auto now = [] { LARGE_INTEGER c; QueryPerformanceCounter(&c); return c.QuadPart; };
        recoil::Accumulator acc;
        bool prevF1 = false, prevF2 = false;
        long long next = now();
        while (!stop_) {
            const bool f1 = KeyDown(VK_F1), f2 = KeyDown(VK_F2);
            if (f1 && !prevF1) s_.enabled = true;
            if (f2 && !prevF2) s_.enabled = false;
            prevF1 = f1;
            prevF2 = f2;

            if (s_.enabled && KeyDown(VK_LBUTTON) && KeyDown(VK_RBUTTON)) {
                int ix = 0, iy = 0;
                acc.Step(s_.dx10, s_.dy10, ix, iy);
                if (ix != 0 || iy != 0) MoveMouse(ix, iy);
            } else {
                acc.Reset();
            }

            next += freq.QuadPart * std::max(1, s_.interval.load()) / 1000;
            const long long t = now();
            if (next > t) {
                const long long ms = (next - t) * 1000 / freq.QuadPart;
                if (ms > 0) Sleep(static_cast<DWORD>(ms));
            } else {
                next = t;  // fell behind: resync instead of firing a burst
            }
        }
        timeEndPeriod(1);
    }

    Settings& s_;
    std::atomic<bool> stop_{false};
    std::thread th_;
};

// ---------- UI state ----------

struct Ui {
    HWND hwnd = nullptr;
    HWND edit = nullptr;
    int dpi = 96;
    HFONT fNormal = nullptr, fSmall = nullptr, fBold = nullptr, fHead = nullptr, fValue = nullptr;
    HBRUSH editBrush = nullptr;
    Settings settings;
    Engine engine{settings};
    std::vector<recoil::Preset> presets;
    std::wstring status;
    COLORREF statusColor = kHint;
    bool editFocus = false;
    bool lastEnabled = false;
    int dragSlider = -1;
    std::wstring storeDir;
    std::wstring storePath;
};
Ui g;

int S(int v) { return MulDiv(v, g.dpi, 96); }
RECT RS(int l, int t, int r, int b) { return RECT{S(l), S(t), S(r), S(b)}; }

// Layout in 96-dpi units; client width is 456.
RECT ToggleRect() { return RS(14, 14, 150, 60); }
RECT SliderRow(int i) { const int y = 118 + i * 40; return RS(20, y, 438, y + 30); }
RECT SliderTrack(int i) { const int y = 118 + i * 40; return RS(150, y + 5, 360, y + 25); }
RECT EditFrame() { return RS(20, 304, 180, 338); }
RECT SaveRect() { return RS(190, 304, 262, 338); }
RECT PresetRow(size_t i) { const int y = 350 + static_cast<int>(i) * 40; return RS(20, y, 436, y + 36); }
RECT PresetDelRect(size_t i) { const int y = 350 + static_cast<int>(i) * 40; return RS(396, y, 436, y + 36); }
int ClientHeightLogical() { return 350 + static_cast<int>(g.presets.size()) * 40 + 10 + 20 + 12; }
RECT StatusRect() { const int y = 350 + static_cast<int>(g.presets.size()) * 40 + 10; return RS(20, y, 436, y + 20); }

struct SliderDef {
    const wchar_t* label;
    std::atomic<int>* value;
    int mn, mx;
    bool tenths;
};
std::array<SliderDef, 3> Sliders() {
    return {{{L"PULL DOWN  (dy)", &g.settings.dy10, recoil::kDyMin, recoil::kDyMax, true},
             {L"PULL SIDE  (dx)", &g.settings.dx10, recoil::kDxMin, recoil::kDxMax, true},
             {L"INTERVAL  (ms)", &g.settings.interval, recoil::kIntervalMin, recoil::kIntervalMax, false}}};
}

int ThumbW() { return S(14); }
int ValueToX(const SliderDef& d, const RECT& tr, int v) {
    const int span = (tr.right - tr.left) - ThumbW();
    return tr.left + static_cast<int>(static_cast<long long>(v - d.mn) * span / (d.mx - d.mn));
}
int XToValue(const SliderDef& d, const RECT& tr, int x) {
    const int span = (tr.right - tr.left) - ThumbW();
    const long long rel = std::clamp<long long>(x - tr.left - ThumbW() / 2, 0, span);
    return d.mn + static_cast<int>((rel * (d.mx - d.mn) + span / 2) / span);
}

// ---------- string and file helpers ----------

std::wstring Widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
std::string Narrow(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

void InitStorePaths() {
    wchar_t buf[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        g.storeDir = std::wstring(buf, n) + L"\\RecoilPull";
    } else {
        const DWORD m = GetModuleFileNameW(nullptr, buf, MAX_PATH);  // fallback: next to the exe
        std::wstring p(buf, m);
        g.storeDir = p.substr(0, p.find_last_of(L'\\'));
    }
    g.storePath = g.storeDir + L"\\presets.txt";
}

void LoadPresets() {
    HANDLE f = CreateFileW(g.storePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size{};
    std::string data;
    if (GetFileSizeEx(f, &size) && size.QuadPart > 0 && size.QuadPart <= (1 << 20)) {
        data.resize(static_cast<size_t>(size.QuadPart));
        DWORD got = 0;
        if (!ReadFile(f, data.data(), static_cast<DWORD>(data.size()), &got, nullptr)) got = 0;  // partial read = failure
        if (got != data.size()) data.clear();
    }
    CloseHandle(f);
    g.presets = recoil::ParsePresets(data);
}

bool SavePresetsFile() {
    CreateDirectoryW(g.storeDir.c_str(), nullptr);  // already existing is fine
    const std::wstring tmp = g.storePath + L".tmp";
    const std::string data = recoil::SerializePresets(g.presets);
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    const bool wrote = WriteFile(f, data.data(), static_cast<DWORD>(data.size()), &put, nullptr) && put == data.size();
    CloseHandle(f);
    if (!wrote) { DeleteFileW(tmp.c_str()); return false; }
    return MoveFileExW(tmp.c_str(), g.storePath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

// ---------- drawing ----------

void Fill(HDC dc, RECT r, COLORREF c) {
    HBRUSH b = CreateSolidBrush(c);
    FillRect(dc, &r, b);
    DeleteObject(b);
}
void Frame(HDC dc, RECT r, COLORREF c) {
    HBRUSH b = CreateSolidBrush(c);
    FrameRect(dc, &r, b);
    DeleteObject(b);
}
void Text(HDC dc, HFONT f, COLORREF c, const std::wstring& s, RECT r, UINT fmt) {
    SelectObject(dc, f);
    SetTextColor(dc, c);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, s.c_str(), static_cast<int>(s.size()), &r, fmt | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
}

void Paint(HDC wdc) {
    RECT cr;
    GetClientRect(g.hwnd, &cr);
    HDC dc = CreateCompatibleDC(wdc);
    HBITMAP bmp = CreateCompatibleBitmap(wdc, cr.right, cr.bottom);
    HGDIOBJ oldBmp = SelectObject(dc, bmp);
    Fill(dc, cr, kBg);

    // toggle button
    const bool on = g.settings.enabled;
    const RECT tg = ToggleRect();
    Fill(dc, tg, on ? kGreen : kOff);
    {
        HGDIOBJ ob = SelectObject(dc, GetStockObject(WHITE_BRUSH));
        HGDIOBJ op = SelectObject(dc, GetStockObject(NULL_PEN));
        const int cy = (tg.top + tg.bottom) / 2;
        Ellipse(dc, tg.left + S(18), cy - S(5), tg.left + S(28), cy + S(5));
        SelectObject(dc, ob);
        SelectObject(dc, op);
    }
    RECT tt = tg;
    tt.left += S(38);
    Text(dc, g.fBold, RGB(255, 255, 255), on ? L"ENABLED" : L"DISABLED", tt, DT_LEFT | DT_VCENTER);
    Text(dc, g.fSmall, kHint, L"hold LMB + RMB to activate", RS(164, 14, 350, 60), DT_LEFT | DT_VCENTER);
    Text(dc, g.fSmall, kMuted, L"F1 / F2", RS(350, 14, 442, 60), DT_RIGHT | DT_VCENTER);

    Fill(dc, RS(14, 74, 442, 75), kLine);
    Text(dc, g.fHead, kMuted, L"RECOIL SETTINGS", RS(20, 88, 300, 106), DT_LEFT | DT_VCENTER);

    // sliders
    const auto sliders = Sliders();
    for (int i = 0; i < static_cast<int>(sliders.size()); ++i) {
        const SliderDef& d = sliders[static_cast<size_t>(i)];
        const RECT row = SliderRow(i);
        const RECT tr = SliderTrack(i);
        const int cy = (tr.top + tr.bottom) / 2;
        const int v = d.value->load();
        Text(dc, g.fNormal, kText, d.label, RS(20, 118 + i * 40, 145, 148 + i * 40), DT_LEFT | DT_VCENTER);
        Fill(dc, RECT{tr.left, cy - S(4), tr.right, cy + S(4)}, kPanel);
        const int tx = ValueToX(d, tr, v);
        const RECT thumb{tx, cy - S(10), tx + ThumbW(), cy + S(10)};
        Fill(dc, thumb, kThumb);
        Frame(dc, thumb, kThumbEdge);
        const std::wstring val = d.tenths ? Widen(recoil::FormatTenths(v)) : std::to_wstring(v) + L" ms";
        Text(dc, g.fValue, kBlue, val, RECT{S(366), row.top, S(438), row.bottom}, DT_RIGHT | DT_VCENTER);
    }

    Fill(dc, RS(14, 246, 442, 247), kLine);
    Text(dc, g.fHead, kMuted, L"PRESETS", RS(20, 258, 300, 276), DT_LEFT | DT_VCENTER);
    Text(dc, g.fSmall, kMuted, L"Save your recoil settings with a name to reload them anytime", RS(20, 278, 440, 296),
         DT_LEFT | DT_VCENTER);

    // name box + save button
    const RECT ef = EditFrame();
    Fill(dc, ef, kBg);
    Frame(dc, ef, g.editFocus ? kBlue : kLine);
    const RECT sv = SaveRect();
    Fill(dc, sv, kGreen);
    Text(dc, g.fBold, RGB(255, 255, 255), L"SAVE", sv, DT_CENTER | DT_VCENTER);

    // preset rows
    for (size_t i = 0; i < g.presets.size(); ++i) {
        const recoil::Preset& p = g.presets[i];
        const RECT row = PresetRow(i), del = PresetDelRect(i);
        Fill(dc, row, kPanel);
        const std::wstring label = Widen(p.name) + L"  (down " + Widen(recoil::FormatTenths(p.dy10)) + L"  side " +
                                   Widen(recoil::FormatTenths(p.dx10)) + L"  " + std::to_wstring(p.interval) + L"ms)";
        Text(dc, g.fSmall, kText, label, RECT{row.left + S(10), row.top, del.left, row.bottom}, DT_LEFT | DT_VCENTER);
        HPEN pen = CreatePen(PS_SOLID, std::max(1, S(1)), kMuted);
        HGDIOBJ op = SelectObject(dc, pen);
        const int cx = (del.left + del.right) / 2, cy = (del.top + del.bottom) / 2, h = S(5);
        MoveToEx(dc, cx - h, cy - h, nullptr);
        LineTo(dc, cx + h, cy + h);
        MoveToEx(dc, cx + h, cy - h, nullptr);
        LineTo(dc, cx - h, cy + h);
        SelectObject(dc, op);
        DeleteObject(pen);
    }

    Text(dc, g.fSmall, g.statusColor, g.status, StatusRect(), DT_LEFT | DT_VCENTER);

    BitBlt(wdc, 0, 0, cr.right, cr.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldBmp);
    DeleteObject(bmp);
    DeleteDC(dc);
}

// ---------- actions ----------

void SetStatus(const std::wstring& s, COLORREF c) {
    g.status = s;
    g.statusColor = c;
}

void ResizeWindow() {
    RECT r{0, 0, S(456), S(ClientHeightLogical())};
    AdjustWindowRect(&r, static_cast<DWORD>(GetWindowLongPtrW(g.hwnd, GWL_STYLE)), FALSE);
    SetWindowPos(g.hwnd, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

std::wstring EditText() {
    const int n = GetWindowTextLengthW(g.edit);
    std::wstring w(static_cast<size_t>(n) + 1, L'\0');
    const int got = GetWindowTextW(g.edit, w.data(), n + 1);
    w.resize(static_cast<size_t>(std::max(0, got)));
    return w;
}

void SavePreset() {
    const std::string name = recoil::SanitizeName(Narrow(EditText()));
    if (name.empty()) {
        SetStatus(L"Type a preset name first", kWarn);
    } else {
        recoil::Preset p{name, g.settings.dy10.load(), g.settings.dx10.load(), g.settings.interval.load()};
        const auto backup = g.presets;
        if (!recoil::UpsertPreset(g.presets, p)) {
            SetStatus(L"Preset limit reached (" + std::to_wstring(recoil::kMaxPresets) + L"). Delete one first.", kWarn);
        } else if (!SavePresetsFile()) {
            g.presets = backup;
            SetStatus(L"Could not write the presets file", kErr);
        } else {
            SetStatus(L"Saved '" + Widen(name) + L"'", kHint);
            ResizeWindow();
        }
    }
    InvalidateRect(g.hwnd, nullptr, FALSE);
}

void LoadPreset(size_t i) {
    const recoil::Preset p = g.presets[i];
    g.settings.dy10 = p.dy10;
    g.settings.dx10 = p.dx10;
    g.settings.interval = p.interval;
    SetWindowTextW(g.edit, Widen(p.name).c_str());
    SetStatus(L"Loaded '" + Widen(p.name) + L"'", kHint);
    InvalidateRect(g.hwnd, nullptr, FALSE);
}

void DeletePreset(size_t i) {
    const auto backup = g.presets;
    const std::wstring name = Widen(g.presets[i].name);
    g.presets.erase(g.presets.begin() + static_cast<std::ptrdiff_t>(i));
    if (!SavePresetsFile()) {
        g.presets = backup;
        SetStatus(L"Could not write the presets file", kErr);
    } else {
        SetStatus(L"Deleted '" + name + L"'", kMuted);
        ResizeWindow();
    }
    InvalidateRect(g.hwnd, nullptr, FALSE);
}

void ApplySliderAt(int i, int x) {
    const auto sliders = Sliders();
    const SliderDef& d = sliders[static_cast<size_t>(i)];
    d.value->store(XToValue(d, SliderTrack(i), x));
    InvalidateRect(g.hwnd, nullptr, FALSE);
}

LRESULT CALLBACK EditProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (m == WM_CHAR && w == VK_RETURN) {
        SavePreset();
        return 0;
    }
    return DefSubclassProc(h, m, w, l);
}

HFONT MakeFont(int pt, int weight) {
    return CreateFontW(-MulDiv(pt, g.dpi, 72), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g.hwnd = hwnd;
        BOOL dark = TRUE;
        DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
        g.edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, S(26), S(311), S(148), S(20),
                                 hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kEditId)),
                                 reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(hwnd, GWLP_HINSTANCE)), nullptr);
        SendMessageW(g.edit, WM_SETFONT, reinterpret_cast<WPARAM>(g.fNormal), TRUE);
        SendMessageW(g.edit, EM_LIMITTEXT, 32, 0);
        SetWindowSubclass(g.edit, EditProc, 1, 0);
        SetTimer(hwnd, kTimerId, 50, nullptr);
        g.engine.Start();
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        Paint(dc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CTLCOLOREDIT: {
        HDC dc = reinterpret_cast<HDC>(wp);
        SetTextColor(dc, kText);
        SetBkColor(dc, kBg);
        return reinterpret_cast<LRESULT>(g.editBrush);
    }
    case WM_COMMAND:
        if (LOWORD(wp) == kEditId) {
            if (HIWORD(wp) == EN_SETFOCUS || HIWORD(wp) == EN_KILLFOCUS) {
                g.editFocus = HIWORD(wp) == EN_SETFOCUS;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        return 0;
    case WM_TIMER: {
        const bool e = g.settings.enabled;
        if (e != g.lastEnabled) {
            g.lastEnabled = e;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        const POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        SetFocus(hwnd);
        const RECT tg = ToggleRect();
        if (PtInRect(&tg, pt)) {
            g.settings.enabled = !g.settings.enabled;
            g.lastEnabled = g.settings.enabled;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        for (int i = 0; i < 3; ++i) {
            RECT tr = SliderTrack(i);
            if (PtInRect(&tr, pt)) {
                g.dragSlider = i;
                SetCapture(hwnd);
                ApplySliderAt(i, pt.x);
                return 0;
            }
        }
        const RECT sv = SaveRect();
        if (PtInRect(&sv, pt)) {
            SavePreset();
            return 0;
        }
        for (size_t i = 0; i < g.presets.size(); ++i) {
            const RECT del = PresetDelRect(i), row = PresetRow(i);
            if (PtInRect(&del, pt)) { DeletePreset(i); return 0; }
            if (PtInRect(&row, pt)) { LoadPreset(i); return 0; }
        }
        return 0;
    }
    case WM_MOUSEMOVE:
        if (g.dragSlider >= 0) ApplySliderAt(g.dragSlider, GET_X_LPARAM(lp));
        return 0;
    case WM_LBUTTONUP:
        if (g.dragSlider >= 0) {
            g.dragSlider = -1;
            ReleaseCapture();
        }
        return 0;
    case WM_CAPTURECHANGED:
        g.dragSlider = -1;
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd, kTimerId);
        g.engine.Stop();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int show) {
    SetProcessDPIAware();
    HDC sdc = GetDC(nullptr);
    g.dpi = GetDeviceCaps(sdc, LOGPIXELSX);
    ReleaseDC(nullptr, sdc);

    g.fNormal = MakeFont(10, FW_NORMAL);
    g.fSmall = MakeFont(9, FW_NORMAL);
    g.fBold = MakeFont(11, FW_BOLD);
    g.fHead = MakeFont(9, FW_BOLD);
    g.fValue = MakeFont(11, FW_BOLD);
    g.editBrush = CreateSolidBrush(kBg);

    InitStorePaths();
    LoadPresets();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"RecoilPullWnd";
    if (!RegisterClassExW(&wc)) return 1;

    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r{0, 0, S(456), S(ClientHeightLogical())};
    AdjustWindowRect(&r, style, FALSE);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"Recoil Pull", style, CW_USEDEFAULT, CW_USEDEFAULT,
                                r.right - r.left, r.bottom - r.top, nullptr, nullptr, hInst, nullptr);
    if (!hwnd) return 1;
    ShowWindow(hwnd, show);

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return static_cast<int>(m.wParam);
}
