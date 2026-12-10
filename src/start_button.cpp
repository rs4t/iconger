#include "start_button.h"
#include "start_button_shared.h"
#include "app_paths.h"
#include <windows.h>
#include <xamlom.h>
#include <stb_image.h>
#include <stb_image_write.h>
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

std::wstring StartButtonImagePath() { return DataDir() + L"\\" STARTBTN_IMAGE_NAME; }

bool HasStartButtonImage() { return FileExists(StartButtonImagePath()); }

bool SetStartButtonImage(const Image& img, std::string& error)
{
    if (img.empty()) { error = "no picture"; return false; }
    std::vector<uint8_t> png;
    stbi_write_png_to_func([](void* ctx, void* data, int size) {
        auto* out = (std::vector<uint8_t>*)ctx;
        out->insert(out->end(), (uint8_t*)data, (uint8_t*)data + size);
    }, &png, img.w, img.h, 4, img.rgba.data(), img.w * 4);
    const std::wstring path = StartButtonImagePath(), tmp = path + L".tmp";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD written = 0;
    bool ok = f != INVALID_HANDLE_VALUE && !png.empty() && WriteFile(f, png.data(), (DWORD)png.size(), &written, nullptr) &&
              written == png.size();
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    if (!ok || !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp.c_str());
        error = "couldn't save the picture";
        return false;
    }
    std::string ignored; // the picture is saved; the helper may come later (see EnsureStartButtonHelper)
    EnsureStartButtonHelper(ignored);
    NotifyHelper();
    return true;
}

void ClearStartButtonImage()
{
    DeleteFileW(StartButtonImagePath().c_str());
    NotifyHelper();
}

StartHelper EnsureStartButtonHelper(std::string& error)
{
    if (!StartButtonSupported()) { error = "this needs Windows 11"; return StartHelper::Failed; }
    HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (!tray) return StartHelper::Starting; // Explorer is (re)starting
    const HANDLE mark = GetPropW(tray, STARTBTN_PROP);
    if (mark == STARTBTN_ATTACHED) return StartHelper::Ready;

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

Image LoadStartButtonImage(int size)
{
    Image img;
    int w = 0, h = 0, n = 0;
    std::vector<uint8_t> bytes;
    if (ReadWholeFile(StartButtonImagePath(), bytes)) {
        if (unsigned char* px = stbi_load_from_memory(bytes.data(), (int)bytes.size(), &w, &h, &n, 4)) {
            img.w = w;
            img.h = h;
            img.rgba.assign(px, px + (size_t)w * h * 4);
            stbi_image_free(px);
            return MakeSquareResized(img, size);
        }
    }
    return StockStartLogo(size);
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
