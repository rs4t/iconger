// EXPERIMENTAL: iconger_start.dll, loaded into explorer.exe through the XAML diagnostics
// API (InitializeXamlDiagnosticsEx, the way TranslucentTB does it). It watches the taskbar's
// XAML tree for the Windows 11 Start button and lays an Image over its icon, showing
// %LOCALAPPDATA%\Iconger\start-button.png. Without that file the stock icon shows.
// Iconger posts the "Iconger.StartButton.Reload" message to the taskbar windows when the
// file changes. Nothing on disk is changed; an Explorer restart removes it all.
#include <unknwn.h>
#include <windows.h>
#include <ocidl.h>
#include <xamlom.h>
#include <commctrl.h>
#include <shcore.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <algorithm>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#undef GetCurrentTime
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.Xaml.h>
#include <winrt/Windows.UI.Xaml.Automation.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Xaml.Media.Imaging.h>

#include "start_button_shared.h"

namespace wf = winrt::Windows::Foundation;
namespace wss = winrt::Windows::Storage::Streams;
namespace wux = winrt::Windows::UI::Xaml;
namespace wuxc = winrt::Windows::UI::Xaml::Controls;
namespace wuxm = winrt::Windows::UI::Xaml::Media;
namespace wuxmi = winrt::Windows::UI::Xaml::Media::Imaging;

namespace {

constexpr double kIconSize = 24; // DIP, like the app icons next to it


struct Instance {
    DWORD thread = 0;
    winrt::weak_ref<wux::FrameworkElement> icon;
    winrt::weak_ref<wuxc::Grid> host;
    winrt::weak_ref<wuxc::Image> image;
    double stockOpacity = 1.0;
};

std::mutex g_mutex;
std::vector<Instance> g_instances; // touched only on each instance's own UI thread, guarded for the list itself

std::wstring ImagePath()
{
    PWSTR base = nullptr;
    std::wstring path;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base)))
        path = std::wstring(base) + L"\\Iconger\\" STARTBTN_IMAGE_NAME;
    CoTaskMemFree(base);
    return path;
}

bool ReadFileBytes(const std::wstring& path, std::vector<uint8_t>& out)
{
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(f, &size) && size.QuadPart > 0 && size.QuadPart < 16 * 1024 * 1024;
    if (ok) {
        out.resize((size_t)size.QuadPart);
        DWORD read = 0;
        ok = ReadFile(f, out.data(), (DWORD)out.size(), &read, nullptr) && read == out.size();
    }
    CloseHandle(f);
    return ok;
}

wss::IRandomAccessStream MemoryStream(const std::vector<uint8_t>& data)
{
    winrt::com_ptr<IStream> stream;
    stream.attach(SHCreateMemStream(data.data(), (UINT)data.size()));
    if (!stream) winrt::throw_hresult(E_OUTOFMEMORY);
    wss::IRandomAccessStream result{ nullptr };
    winrt::check_hresult(CreateRandomAccessStreamOverStream(stream.get(), BSOS_DEFAULT,
                                                            winrt::guid_of<wss::IRandomAccessStream>(), winrt::put_abi(result)));
    return result;
}

void ShowStock(const Instance& in)
{
    if (auto icon = in.icon.get()) icon.Opacity(in.stockOpacity);
    if (auto host = in.host.get()) host.Visibility(wux::Visibility::Collapsed);
    if (auto image = in.image.get()) image.Source(nullptr);
}

// (Re)load the picture into one instance. The stock icon stays until the new one has decoded.
void Load(const Instance& in)
{
    auto image = in.image.get();
    if (!image) return;
    std::vector<uint8_t> bytes;
    if (!ReadFileBytes(ImagePath(), bytes)) { ShowStock(in); return; }

    wuxmi::BitmapImage bmp;
    bmp.DecodePixelType(wuxmi::DecodePixelType::Logical);
    bmp.DecodePixelWidth((int)kIconSize);
    auto iconRef = in.icon;
    auto hostRef = in.host;
    auto imageRef = in.image;
    const double stock = in.stockOpacity;
    bmp.ImageOpened([iconRef, hostRef, imageRef](const wf::IInspectable& sender, const wux::RoutedEventArgs&) {
        auto icon = iconRef.get();
        auto host = hostRef.get();
        auto img = imageRef.get();
        if (!icon || !host || !img) return;
        img.Source(sender.as<wuxmi::BitmapImage>());
        host.Visibility(wux::Visibility::Visible);
        icon.Opacity(0);
    });
    bmp.ImageFailed([iconRef, hostRef, stock](const wf::IInspectable&, const wux::ExceptionRoutedEventArgs&) {
        if (auto icon = iconRef.get()) icon.Opacity(stock);
        if (auto host = hostRef.get()) host.Visibility(wux::Visibility::Collapsed);
    });
    // Assigning the source to an Image in the live tree makes XAML decode it (ImageOpened).
    // The visible Image keeps the old picture until then, so it goes on a hidden loader.
    wuxc::Image loader;
    loader.Opacity(0);
    loader.Width(1);
    loader.Height(1);
    loader.IsHitTestVisible(false);
    if (auto host = in.host.get()) {
        // drop earlier loaders (every child after the visible image)
        auto children = host.Children();
        while (children.Size() > 1) children.RemoveAtEnd();
        children.Append(loader);
    }
    loader.Source(bmp);
    bmp.SetSourceAsync(MemoryStream(bytes));
}

void ReloadThread()
{
    std::vector<Instance> mine;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (const auto& in : g_instances)
            if (in.thread == GetCurrentThreadId()) mine.push_back(in);
    }
    for (const auto& in : mine) {
        try { Load(in); } catch (...) {}
    }
}

const UINT g_reloadMsg = RegisterWindowMessageW(STARTBTN_RELOAD_MSG);

LRESULT CALLBACK TaskbarProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR)
{
    if (msg == g_reloadMsg) {
        ReloadThread();
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        RemovePropW(hwnd, STARTBTN_PROP);
        RemoveWindowSubclass(hwnd, TaskbarProc, 1);
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

// The taskbar windows of this (UI) thread get the reload message, and a property that
// tells Iconger the helper is in place.
void HookTaskbarWindows()
{
    EnumThreadWindows(GetCurrentThreadId(), [](HWND hwnd, LPARAM) -> BOOL {
        wchar_t cls[64] = {};
        GetClassNameW(hwnd, cls, 64);
        if ((_wcsicmp(cls, L"Shell_TrayWnd") == 0 || _wcsicmp(cls, L"Shell_SecondaryTrayWnd") == 0) &&
            GetPropW(hwnd, STARTBTN_PROP) != STARTBTN_ATTACHED && SetWindowSubclass(hwnd, TaskbarProc, 1, 0))
            SetPropW(hwnd, STARTBTN_PROP, STARTBTN_ATTACHED);
        return TRUE;
    }, 0);
}

// The helper couldn't start watching: mark this Explorer's taskbars so Iconger can say why.
void MarkBusy()
{
    EnumWindows([](HWND hwnd, LPARAM) -> BOOL {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        wchar_t cls[64] = {};
        GetClassNameW(hwnd, cls, 64);
        if (pid == GetCurrentProcessId() && (_wcsicmp(cls, L"Shell_TrayWnd") == 0 || _wcsicmp(cls, L"Shell_SecondaryTrayWnd") == 0) &&
            GetPropW(hwnd, STARTBTN_PROP) != STARTBTN_ATTACHED)
            SetPropW(hwnd, STARTBTN_PROP, STARTBTN_BUSY);
        return TRUE;
    }, 0);
}

bool IsStartButton(const wux::FrameworkElement& e)
{
    return wux::Automation::AutomationProperties::GetAutomationId(e) == L"StartButton";
}

wux::FrameworkElement FindIcon(const wux::DependencyObject& root, int depth = 0)
{
    if (depth > 12) return nullptr;
    int n = wuxm::VisualTreeHelper::GetChildrenCount(root);
    for (int i = 0; i < n; ++i) {
        auto child = wuxm::VisualTreeHelper::GetChild(root, i);
        if (auto fe = child.try_as<wux::FrameworkElement>()) {
            if (fe.Name() == L"Icon" && std::wstring(winrt::get_class_name(fe)).find(L"AnimatedVisualPlayer") != std::wstring::npos)
                return fe;
        }
        if (auto found = FindIcon(child, depth + 1)) return found;
    }
    return nullptr;
}

// Lay our image over the Start button's icon. Safe to call again for the same icon.
void Attach(const wux::FrameworkElement& icon)
{
    // only the Start button's icon (Search, Task view and Widgets have one too)
    wux::FrameworkElement button{ nullptr };
    wuxc::Panel panel{ nullptr };
    wux::DependencyObject cur = icon;
    for (int i = 0; i < 12 && cur && !button; ++i) {
        cur = wuxm::VisualTreeHelper::GetParent(cur);
        if (!cur) break;
        if (!panel) panel = cur.try_as<wuxc::Panel>();
        if (auto fe = cur.try_as<wux::FrameworkElement>(); fe && IsStartButton(fe)) button = fe;
    }
    if (!button || !panel) return;

    {
        std::lock_guard<std::mutex> lock(g_mutex);
        // forget instances whose icon is gone (the button was rebuilt), and don't attach twice
        g_instances.erase(std::remove_if(g_instances.begin(), g_instances.end(), [](const Instance& in) {
            return in.thread == GetCurrentThreadId() && !in.icon.get(); }), g_instances.end());
        for (const auto& in : g_instances)
            if (in.icon.get() == icon) return;
    }

    wuxc::Grid host;
    host.Width(kIconSize);
    host.Height(kIconSize);
    host.HorizontalAlignment(wux::HorizontalAlignment::Center);
    host.VerticalAlignment(wux::VerticalAlignment::Center);
    host.IsHitTestVisible(false);
    host.Visibility(wux::Visibility::Collapsed);
    wuxc::Image image;
    image.Stretch(wuxm::Stretch::Uniform);
    image.IsHitTestVisible(false);
    host.Children().Append(image);
    wuxc::Canvas::SetZIndex(host, 10000);
    if (auto parentGrid = panel.try_as<wuxc::Grid>()) {
        wuxc::Grid::SetRow(host, wuxc::Grid::GetRow(icon));
        wuxc::Grid::SetColumn(host, wuxc::Grid::GetColumn(icon));
        wuxc::Grid::SetRowSpan(host, wuxc::Grid::GetRowSpan(icon));
        wuxc::Grid::SetColumnSpan(host, wuxc::Grid::GetColumnSpan(icon));
    }
    panel.Children().Append(host);

    Instance in;
    in.thread = GetCurrentThreadId();
    in.icon = winrt::make_weak(icon);
    in.host = winrt::make_weak(host);
    in.image = winrt::make_weak(image);
    in.stockOpacity = icon.Opacity() > 0 ? icon.Opacity() : 1.0;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_instances.push_back(in);
    }
    HookTaskbarWindows();
    Load(in);
}

struct Watcher : winrt::implements<Watcher, IVisualTreeServiceCallback2> {
    winrt::com_ptr<IXamlDiagnostics> diag;

    HRESULT STDMETHODCALLTYPE OnVisualTreeChange(ParentChildRelation, VisualElement element, VisualMutationType mutation) override
    {
        if (mutation != Add || !element.Type) return S_OK;
        const bool icon = element.Name && wcscmp(element.Name, L"Icon") == 0 && wcsstr(element.Type, L"AnimatedVisualPlayer");
        const bool button = wcscmp(element.Type, L"Taskbar.ExperienceToggleButton") == 0;
        if (!icon && !button) return S_OK;
        try {
            wf::IInspectable obj;
            if (FAILED(diag->GetIInspectableFromHandle(element.Handle, reinterpret_cast<::IInspectable**>(winrt::put_abi(obj)))))
                return S_OK;
            auto fe = obj.try_as<wux::FrameworkElement>();
            if (!fe) return S_OK;
            if (icon) Attach(fe);
            else if (IsStartButton(fe))
                if (auto found = FindIcon(fe)) Attach(found);
        } catch (...) {
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnElementStateChanged(InstanceHandle, VisualElementState, LPCWSTR) override { return S_OK; }
};

struct Tap : winrt::implements<Tap, IObjectWithSite> {
    winrt::com_ptr<IUnknown> site;

    HRESULT STDMETHODCALLTYPE SetSite(IUnknown* unk) override
    {
        site.copy_from(unk);
        if (!site) return S_OK;
        auto diag = site.try_as<IXamlDiagnostics>();
        if (!diag) return E_NOINTERFACE;
        // Advising from inside SetSite deadlocks; do it from a thread of our own.
        std::thread([diag] {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            if (auto vts = diag.try_as<IVisualTreeService3>()) {
                auto watcher = winrt::make_self<Watcher>();
                watcher->diag = diag;
                // Fails when another program already watches Explorer's XAML (there can
                // only be one). Iconger reads the mark and tells the user.
                if (FAILED(vts->AdviseVisualTreeChange(watcher.get()))) MarkBusy();
            }
            winrt::uninit_apartment();
        }).detach();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetSite(REFIID riid, void** out) override
    {
        if (!site) { *out = nullptr; return E_FAIL; }
        return site->QueryInterface(riid, out);
    }
};

struct Factory : winrt::implements<Factory, IClassFactory> {
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID riid, void** out) override
    {
        *out = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        try {
            return winrt::make<Tap>().as<IUnknown>()->QueryInterface(riid, out);
        } catch (...) {
            return winrt::to_hresult();
        }
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL) override { return S_OK; }
};

} // namespace

extern "C" HRESULT __stdcall DllGetClassObject(REFCLSID clsid, REFIID riid, void** out)
{
    *out = nullptr;
    if (clsid != CLSID_IcongerStartButtonTap) return CLASS_E_CLASSNOTAVAILABLE;
    try {
        return winrt::make<Factory>().as<IUnknown>()->QueryInterface(riid, out);
    } catch (...) {
        return winrt::to_hresult();
    }
}

// The taskbar holds XAML objects and a window subclass of ours: never unload.
extern "C" HRESULT __stdcall DllCanUnloadNow() { return S_FALSE; }
