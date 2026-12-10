#include "start_button.h"
#include "start_button_shared.h"
#include "app_paths.h"
#include <windows.h>
#include <xamlom.h>
#include <cstdio>
#include <algorithm>
#include <cmath>
#include <vector>

namespace {

constexpr int kHelperResource = 1006; // RCDATA: iconger_start.dll

// Every taskbar window (main + other monitors) of the running Explorer.
std::vector<HWND> TaskbarWindows()
{
    std::vector<HWND> out;
    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        wchar_t cls[64] = {};
        GetClassNameW(hwnd, cls, 64);
        if (_wcsicmp(cls, L"Shell_TrayWnd") == 0 || _wcsicmp(cls, L"Shell_SecondaryTrayWnd") == 0)
            reinterpret_cast<std::vector<HWND>*>(lp)->push_back(hwnd);
        return TRUE;
    }, (LPARAM)&out);
    return out;
}

void NotifyHelper()
{
    static const UINT msg = RegisterWindowMessageW(STARTBTN_RELOAD_MSG);
    for (HWND hwnd : TaskbarWindows()) PostMessageW(hwnd, msg, 0, 0);
}

// The helper DLL from our resources, written next to the settings under a name that
// changes with its contents (a loaded copy is locked until Explorer restarts).
std::wstring ExtractHelper(std::string& error)
{
    HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(kHelperResource), RT_RCDATA);
    HGLOBAL mem = res ? LoadResource(nullptr, res) : nullptr;
    const auto* data = mem ? (const unsigned char*)LockResource(mem) : nullptr;
    DWORD size = res ? SizeofResource(nullptr, res) : 0;
    if (!data || !size) { error = "the helper isn't built into this copy of Iconger"; return L""; }
    uint64_t h = 1469598103934665603ull;
    for (DWORD i = 0; i < size; ++i) { h ^= data[i]; h *= 1099511628211ull; }
    wchar_t name[64];
    swprintf_s(name, L"\\start-button-%08llx.dll", (unsigned long long)(h & 0xffffffffull));
    std::wstring path = DataDir() + name;
    if (FileExists(path)) return path;
    std::wstring tmp = path + L".tmp";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) { error = "couldn't write the helper file"; return L""; }
    DWORD written = 0;
    bool ok = WriteFile(f, data, size, &written, nullptr) && written == size;
    CloseHandle(f);
    if (!ok || !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp.c_str());
        error = "couldn't write the helper file";
        return L"";
    }
    return path;
}

} // namespace

bool StartButtonSupported()
{
    using RtlGetVersion_t = LONG(WINAPI*)(OSVERSIONINFOW*);
    static const bool win11 = [] {
        auto fn = (RtlGetVersion_t)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
        OSVERSIONINFOW v = { sizeof(v) };
        return fn && fn(&v) == 0 && v.dwMajorVersion == 10 && v.dwBuildNumber >= 22000;
    }();
    return win11;
}

namespace {

std::wstring ColorFile() { return DataDir() + L"\\" STARTBTN_COLOR_NAME; }
std::wstring OldPictureFile() { return DataDir() + L"\start-button.png"; }

} // namespace

bool HasStartButtonColor() { return FileExists(ColorFile()); }

bool LoadStartButtonColor(IconAdjust& out)
{
    std::vector<uint8_t> bytes;
    if (!ReadWholeFile(ColorFile(), bytes)) return false;
    std::string text(bytes.begin(), bytes.end());
    IconAdjust a;
    unsigned tint = 0;
    if (sscanf_s(text.c_str(), "%f %f %f %f %f %x", &a.hue, &a.saturation, &a.brightness, &a.contrast, &a.tintAmount, &tint) != 6)
        return false;
    a.tintColor = tint;
    out = a;
    return true;
}

bool SetStartButtonColor(const IconAdjust& adj, std::string& error)
{
    char line[160];
    sprintf_s(line, "%g %g %g %g %g %08x\n", adj.hue, adj.saturation, adj.brightness, adj.contrast, adj.tintAmount, adj.tintColor);
    std::string text = line;
    for (float v : AdjustColorMatrix(adj)) {
        char num[32];
        sprintf_s(num, "%.6g ", v);
        text += num;
    }
    text += "\n";
    const std::wstring path = ColorFile(), tmp = path + L".tmp";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD written = 0;
    bool ok = f != INVALID_HANDLE_VALUE && WriteFile(f, text.data(), (DWORD)text.size(), &written, nullptr) && written == text.size();
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    if (!ok || !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp.c_str());
        error = "couldn't save the colours";
        return false;
    }
    std::string ignored; // saved; the helper may come later (see EnsureStartButtonHelper)
    EnsureStartButtonHelper(ignored);
    NotifyHelper();
    return true;
}

void ClearStartButtonColor()
{
    DeleteFileW(ColorFile().c_str());
    NotifyHelper();
}

void RemoveOldStartButtonPicture()
{
    // the 0.13.0 helper, if it still runs, shows the stock icon once its picture is gone
    if (FileExists(OldPictureFile()) && DeleteFileW(OldPictureFile().c_str())) NotifyHelper();
}

ColorMatrix AdjustColorMatrix(const IconAdjust& adj)
{
    // Built as out_c = sum_k A[c][k] * in_k + A[c][4] (c, k: r g b a), one step at a time.
    using Affine = std::array<std::array<double, 5>, 4>;
    auto identity = [] {
        Affine a{};
        for (int i = 0; i < 4; ++i) a[i][i] = 1;
        return a;
    };
    auto then = [](const Affine& first, const Affine& next) {
        Affine out{};
        for (int c = 0; c < 4; ++c) {
            for (int k = 0; k < 5; ++k) {
                double v = k == 4 ? next[c][4] : 0;
                for (int j = 0; j < 4; ++j) v += next[c][j] * first[j][k];
                out[c][k] = v;
            }
        }
        return out;
    };
    auto rgb = [&](const double m[3][3], const double add[3]) {
        Affine a = identity();
        for (int c = 0; c < 3; ++c) {
            for (int k = 0; k < 3; ++k) a[c][k] = m[c][k];
            a[c][4] = add[c];
        }
        return a;
    };
    const double wr = 0.2126, wg = 0.7152, wb = 0.0722; // luma
    const double zero[3] = { 0, 0, 0 };
    Affine m = identity();

    if (adj.tintAmount > 0) { // towards the tint colour, keeping each pixel's lightness
        const double t = adj.tintAmount / 100.0;
        const double tc[3] = { (adj.tintColor & 0xFF) / 255.0, ((adj.tintColor >> 8) & 0xFF) / 255.0,
                               ((adj.tintColor >> 16) & 0xFF) / 255.0 };
        const double ty = std::max(0.05, wr * tc[0] + wg * tc[1] + wb * tc[2]);
        double a[3][3];
        for (int c = 0; c < 3; ++c) {
            const double w[3] = { wr, wg, wb };
            for (int k = 0; k < 3; ++k) a[c][k] = (c == k ? 1 - t : 0) + t * tc[c] / ty * w[k];
        }
        m = then(m, rgb(a, zero));
    }
    if (adj.hue != 0) {
        const double r = adj.hue * 3.14159265358979 / 180, cs = std::cos(r), sn = std::sin(r);
        const double a[3][3] = {
            { .213 + cs * .787 - sn * .213, .715 - cs * .715 - sn * .715, .072 - cs * .072 + sn * .928 },
            { .213 - cs * .213 + sn * .143, .715 + cs * .285 + sn * .140, .072 - cs * .072 - sn * .283 },
            { .213 - cs * .213 - sn * .787, .715 - cs * .715 + sn * .715, .072 + cs * .928 + sn * .072 },
        };
        m = then(m, rgb(a, zero));
    }
    if (adj.saturation != 100) {
        const double s = adj.saturation / 100.0;
        const double a[3][3] = {
            { .213 + .787 * s, .715 - .715 * s, .072 - .072 * s },
            { .213 - .213 * s, .715 + .285 * s, .072 - .072 * s },
            { .213 - .213 * s, .715 - .715 * s, .072 + .928 * s },
        };
        m = then(m, rgb(a, zero));
    }
    if (adj.brightness != 0) { // lift towards white / press towards black, like ApplyAdjust
        const double b = adj.brightness / 100.0, k = b > 0 ? 1 - b : 1 + b, add = b > 0 ? b : 0;
        const double a[3][3] = { { k, 0, 0 }, { 0, k, 0 }, { 0, 0, k } }, o[3] = { add, add, add };
        m = then(m, rgb(a, o));
    }
    if (adj.contrast != 100) {
        const double k = adj.contrast / 100.0, add = 0.5 * (1 - k);
        const double a[3][3] = { { k, 0, 0 }, { 0, k, 0 }, { 0, 0, k } }, o[3] = { add, add, add };
        m = then(m, rgb(a, o));
    }

    ColorMatrix out{};
    for (int c = 0; c < 4; ++c)
        for (int k = 0; k < 5; ++k) out[k * 4 + c] = (float)m[c][k];
    return out;
}

void ApplyColorMatrix(Image& img, const ColorMatrix& m)
{
    for (size_t i = 0; i + 3 < img.rgba.size(); i += 4) {
        if (img.rgba[i + 3] == 0) continue;
        float in[4] = { img.rgba[i] / 255.0f, img.rgba[i + 1] / 255.0f, img.rgba[i + 2] / 255.0f, img.rgba[i + 3] / 255.0f };
        for (int c = 0; c < 4; ++c) {
            float v = m[16 + c];
            for (int k = 0; k < 4; ++k) v += in[k] * m[k * 4 + c];
            img.rgba[i + c] = (uint8_t)std::lround(std::clamp(v, 0.0f, 1.0f) * 255);
        }
    }
}

Image StartButtonPreview(int size)
{
    Image img = StockStartLogo(size);
    IconAdjust adj;
    if (LoadStartButtonColor(adj)) ApplyColorMatrix(img, AdjustColorMatrix(adj));
    return img;
}

StartHelper EnsureStartButtonHelper(std::string& error)
{
    if (!StartButtonSupported()) { error = "this needs Windows 11"; return StartHelper::Failed; }
    HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (!tray) return StartHelper::Starting; // Explorer is (re)starting
    const HANDLE mark = GetPropW(tray, STARTBTN_PROP);
    if (mark == STARTBTN_ATTACHED) return StartHelper::Ready;
    if (mark == STARTBTN_OLD_PICTURE) return StartHelper::NeedsRestart;

    // Don't load it into the same Explorer again right away: it attaches a moment after
    // loading (or once the taskbar is up), and a busy one is only retried now and then.
    DWORD pid = 0;
    GetWindowThreadProcessId(tray, &pid);
    static DWORD lastPid = 0;
    static ULONGLONG lastTry = 0;
    static std::string lastError;
    const ULONGLONG now = GetTickCount64();
    const ULONGLONG wait = mark == STARTBTN_BUSY ? 300000 : 15000;
    if (pid == lastPid && now - lastTry < wait) {
        if (mark == STARTBTN_BUSY) return StartHelper::Busy;
        if (!lastError.empty()) { error = lastError; return StartHelper::Failed; }
        return StartHelper::Starting;
    }
    lastPid = pid;
    lastTry = now;
    lastError.clear();

    std::wstring dll = ExtractHelper(lastError);
    HMODULE xaml = dll.empty() ? nullptr : LoadLibraryExW(L"Windows.UI.Xaml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    using Ixde_t = HRESULT(WINAPI*)(LPCWSTR, DWORD, LPCWSTR, LPCWSTR, CLSID, LPCWSTR);
    auto ixde = xaml ? (Ixde_t)GetProcAddress(xaml, "InitializeXamlDiagnosticsEx") : nullptr;
    if (!dll.empty() && !ixde) lastError = "this version of Windows doesn't support it";
    if (ixde) {
        // Explorer listens on numbered connections; a taken one answers "not found".
        HRESULT hr = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
        for (int i = 1; i <= 1000 && hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND); ++i) {
            std::wstring endpoint = L"VisualDiagConnection" + std::to_wstring(i);
            hr = ixde(endpoint.c_str(), pid, L"", dll.c_str(), CLSID_IcongerStartButtonTap, nullptr);
        }
        if (FAILED(hr)) {
            char buf[64];
            sprintf_s(buf, "Explorer didn't load it (error 0x%08lX)", (unsigned long)hr);
            lastError = buf;
        }
    }
    if (!lastError.empty()) { error = lastError; return StartHelper::Failed; }
    return mark == STARTBTN_BUSY ? StartHelper::Busy : StartHelper::Starting;
}

Image StockStartLogo(int size)
{
    // four rounded squares with Windows 11's blue gradient, a little inset like the real icon
    Image img;
    img.w = img.h = size;
    img.rgba.assign((size_t)size * size * 4, 0);
    const float inset = size * 0.08f, logo = size - inset * 2, gap = logo * 0.06f, tile = (logo - gap) * 0.5f;
    const float r = tile * 0.08f;
    auto inTile = [&](float x, float y) {
        for (int k = 0; k < 4; ++k) {
            float x0 = inset + (k % 2) * (tile + gap), y0 = inset + (k / 2) * (tile + gap);
            float dx = std::max({ x0 + r - x, 0.0f, x - (x0 + tile - r) });
            float dy = std::max({ y0 + r - y, 0.0f, y - (y0 + tile - r) });
            if (x >= x0 && x <= x0 + tile && y >= y0 && y <= y0 + tile && dx * dx + dy * dy <= r * r) return true;
        }
        return false;
    };
    const int ss = 4; // supersampling for smooth edges
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            int hits = 0;
            for (int sy = 0; sy < ss; ++sy)
                for (int sx = 0; sx < ss; ++sx) hits += inTile(x + (sx + 0.5f) / ss, y + (sy + 0.5f) / ss);
            if (!hits) continue;
            float t = std::clamp(((x - inset) + (y - inset)) / (logo * 2), 0.0f, 1.0f);
            uint8_t* p = &img.rgba[((size_t)y * size + x) * 4];
            p[0] = (uint8_t)std::lround(0x5A + (0x00 - 0x5A) * t);
            p[1] = (uint8_t)std::lround(0xCB + (0x67 - 0xCB) * t);
            p[2] = (uint8_t)std::lround(0xFF + (0xD0 - 0xFF) * t);
            p[3] = (uint8_t)(255 * hits / (ss * ss));
        }
    return img;
}
