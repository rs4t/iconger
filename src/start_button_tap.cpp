// EXPERIMENTAL: iconger_start.dll, loaded into explorer.exe through the XAML diagnostics
// API (InitializeXamlDiagnosticsEx, the way TranslucentTB does it). It watches the taskbar's
// XAML tree for the Windows 11 Start button and recolours its icon: the icon's own visual
// (Windows' animated logo) is moved into a LayerVisual whose effect is a colour matrix read
// from %LOCALAPPDATA%\Iconger\start-button-color.txt. Windows keeps drawing and animating
// its icon as always; only the colours change. Without that file the effect is removed.
// Iconger posts the "Iconger.StartButton.Reload" message to the taskbar windows when the
// file changes. Nothing on disk is changed; an Explorer restart removes it all.
#include <unknwn.h>
#include <windows.h>
#include <ocidl.h>
#include <xamlom.h>
#include <commctrl.h>
#include <shlobj.h>
#include <windows.graphics.effects.interop.h>
#include <algorithm>
#include <array>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#undef GetCurrentTime
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Graphics.Effects.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Xaml.h>
#include <winrt/Windows.UI.Xaml.Automation.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Hosting.h>
#include <winrt/Windows.UI.Xaml.Input.h>
#include <winrt/Windows.UI.Xaml.Media.h>

#include "start_button_shared.h"

namespace wf = winrt::Windows::Foundation;
namespace wge = winrt::Windows::Graphics::Effects;
namespace wuc = winrt::Windows::UI::Composition;
namespace wux = winrt::Windows::UI::Xaml;
namespace wuxh = winrt::Windows::UI::Xaml::Hosting;
namespace wuxm = winrt::Windows::UI::Xaml::Media;

namespace {

using Matrix = std::array<float, 20>; // D2D1_MATRIX_5X4_F, row by row

struct Applied {
    bool effect = false; // the layer has our effect...
    Matrix matrix{};     // ...with these colours
    wux::DispatcherTimer timer{ nullptr };
};

struct Instance {
    DWORD thread = 0;
    winrt::weak_ref<wux::FrameworkElement> icon;
    std::shared_ptr<Applied> applied = std::make_shared<Applied>(); // shared by the copies
};

std::mutex g_mutex;
std::vector<Instance> g_instances; // each is only used on its own UI thread

std::wstring ColorPath()
{
    PWSTR base = nullptr;
    std::wstring path;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base)))
        path = std::wstring(base) + L"\\Iconger\\" STARTBTN_COLOR_NAME;
    CoTaskMemFree(base);
    return path;
}

// The second line of the file: 20 numbers. False = no file (or a broken one): stock colours.
bool ReadMatrix(Matrix& m)
{
    std::ifstream f(ColorPath());
    std::string line;
    if (!std::getline(f, line) || !std::getline(f, line)) return false;
    std::istringstream in(line);
    for (float& v : m)
        if (!(in >> v)) return false;
    return true;
}

// ---- the colour matrix effect (what Win2D's ColorMatrixEffect does, without Win2D) ----
struct ColorMatrixEffect : winrt::implements<ColorMatrixEffect, wge::IGraphicsEffect, wge::IGraphicsEffectSource,
                                             ABI::Windows::Graphics::Effects::IGraphicsEffectD2D1Interop> {
    Matrix matrix{};
    winrt::hstring name = L"IcongerStartColor";

    winrt::hstring Name() { return name; }
    void Name(const winrt::hstring& value) { name = value; }

    HRESULT STDMETHODCALLTYPE GetEffectId(GUID* id) override
    {
        // CLSID_D2D1ColorMatrix
        *id = { 0x921F03D6, 0x641C, 0x47DF, { 0x85, 0x2D, 0xB4, 0xBB, 0x61, 0x53, 0xAE, 0x11 } };
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetNamedPropertyMapping(LPCWSTR, UINT*, ABI::Windows::Graphics::Effects::GRAPHICS_EFFECT_PROPERTY_MAPPING*) override
    {
        return E_INVALIDARG;
    }
    HRESULT STDMETHODCALLTYPE GetPropertyCount(UINT* count) override
    {
        *count = 3;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetProperty(UINT index, ABI::Windows::Foundation::IPropertyValue** value) override
    {
        try {
            wf::IInspectable v;
            switch (index) {
            case 0: v = wf::PropertyValue::CreateSingleArray(matrix); break; // COLOR_MATRIX
            case 1: v = wf::PropertyValue::CreateUInt32(2); break;             // ALPHA_MODE: straight
            case 2: v = wf::PropertyValue::CreateBoolean(true); break;         // CLAMP_OUTPUT
            default: return E_INVALIDARG;
            }
            *value = reinterpret_cast<ABI::Windows::Foundation::IPropertyValue*>(winrt::detach_abi(v.as<wf::IPropertyValue>()));
            return S_OK;
        } catch (...) {
            return winrt::to_hresult();
        }
    }
    HRESULT STDMETHODCALLTYPE GetSource(UINT index, ABI::Windows::Graphics::Effects::IGraphicsEffectSource** source) override
    {
        if (index != 0) return E_INVALIDARG;
        try {
            // a LayerVisual's effect draws the layer's content into its source
            wge::IGraphicsEffectSource s = wuc::CompositionEffectSourceParameter(L"source");
            *source = reinterpret_cast<ABI::Windows::Graphics::Effects::IGraphicsEffectSource*>(winrt::detach_abi(s));
            return S_OK;
        } catch (...) {
            return winrt::to_hresult();
        }
    }
    HRESULT STDMETHODCALLTYPE GetSourceCount(UINT* count) override
    {
        *count = 1;
        return S_OK;
    }
};

// The icon's visual (owned by Windows' player) holds the animated logo. We move the logo
// into a LayerVisual of ours inside that same visual and give the layer the colour effect;
// with no colours the logo goes back where it was and the layer goes away. The player puts a
// new logo there when it rebuilds the icon (themes), so this runs again on load, theme
// changes and before each press, and moves any new logo into the layer.
void Recolor(const Instance& in)
{
    auto icon = in.icon.get();
    if (!icon) return;
    Matrix m{};
    const bool colour = ReadMatrix(m);
    auto child = wuxh::ElementCompositionPreview::GetElementChildVisual(icon);
    auto root = child ? child.try_as<wuc::ContainerVisual>() : nullptr;
    if (!root) return;

    wuc::LayerVisual layer{ nullptr };
    std::vector<wuc::Visual> logo; // what the player put there (bottom to top)
    for (const auto& v : root.Children()) {
        auto l = v.try_as<wuc::LayerVisual>();
        if (l && l.Comment() == L"Iconger") layer = l;
        else logo.push_back(v);
    }

    if (!colour) {
        if (!layer) return;
        std::vector<wuc::Visual> inside;
        for (const auto& v : layer.Children()) inside.push_back(v);
        layer.Children().RemoveAll();
        root.Children().Remove(layer);
        if (logo.empty()) // (if the player has put a newer logo there meanwhile, keep that)
            for (const auto& v : inside) root.Children().InsertAtTop(v);
        in.applied->effect = false;
        return;
    }
    // already done, and nothing new from the player
    if (layer && logo.empty() && in.applied->effect && in.applied->matrix == m) return;

    if (!layer) {
        if (logo.empty()) return; // not loaded yet
        layer = root.Compositor().CreateLayerVisual();
        layer.Comment(L"Iconger");
        auto size = root.Compositor().CreateExpressionAnimation(L"r.Size"); // as big as the icon
        size.SetReferenceParameter(L"r", root);
        layer.StartAnimation(L"Size", size);
        root.Children().InsertAtTop(layer);
        in.applied->effect = false;
    }
    if (!logo.empty()) { // a new logo from the player: it replaces the one in the layer
        layer.Children().RemoveAll();
        for (const auto& v : logo) {
            root.Children().Remove(v);
            layer.Children().InsertAtTop(v);
        }
    }
    try {
        auto effect = winrt::make_self<ColorMatrixEffect>();
        effect->matrix = m;
        auto factory = layer.Compositor().CreateEffectFactory(effect.as<wge::IGraphicsEffect>());
        layer.Effect(factory.CreateBrush());
        in.applied->effect = true;
        in.applied->matrix = m;
    } catch (...) {
        layer.Effect(nullptr); // the logo still shows, in Windows' colours
        in.applied->effect = false;
    }
}

void RecolorThread()
{
    std::vector<Instance> mine;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (const auto& in : g_instances)
            if (in.thread == GetCurrentThreadId()) mine.push_back(in);
    }
    for (const auto& in : mine) {
        try { Recolor(in); } catch (...) {}
    }
}

const UINT g_reloadMsg = RegisterWindowMessageW(STARTBTN_RELOAD_MSG);

LRESULT CALLBACK TaskbarProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR)
{
    if (msg == g_reloadMsg) {
        RecolorThread();
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        RemovePropW(hwnd, STARTBTN_PROP);
        RemoveWindowSubclass(hwnd, TaskbarProc, 1);
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

bool IsTaskbarClass(HWND hwnd)
{
    wchar_t cls[64] = {};
    GetClassNameW(hwnd, cls, 64);
    return _wcsicmp(cls, L"Shell_TrayWnd") == 0 || _wcsicmp(cls, L"Shell_SecondaryTrayWnd") == 0;
}

// The taskbar windows of this (UI) thread get the reload message, and a property that
// tells Iconger the helper is in place.
void HookTaskbarWindows()
{
    EnumThreadWindows(GetCurrentThreadId(), [](HWND hwnd, LPARAM) -> BOOL {
        if (IsTaskbarClass(hwnd) && GetPropW(hwnd, STARTBTN_PROP) != STARTBTN_ATTACHED &&
            SetWindowSubclass(hwnd, TaskbarProc, 1, 0))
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
        const HANDLE mark = pid == GetCurrentProcessId() && IsTaskbarClass(hwnd) ? GetPropW(hwnd, STARTBTN_PROP) : STARTBTN_ATTACHED;
        // (an old helper holding the connection is reported as itself, not as another program)
        if (mark != STARTBTN_ATTACHED && mark != STARTBTN_OLD_PICTURE) SetPropW(hwnd, STARTBTN_PROP, STARTBTN_BUSY);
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

// Start recolouring the Start button's icon. Safe to call again for the same icon.
void Attach(const wux::FrameworkElement& icon)
{
    // only the Start button's icon (Search, Task view and Widgets have one too)
    wux::FrameworkElement button{ nullptr };
    wux::DependencyObject cur = icon;
    for (int i = 0; i < 12 && cur && !button; ++i) {
        cur = wuxm::VisualTreeHelper::GetParent(cur);
        if (!cur) break;
        if (auto fe = cur.try_as<wux::FrameworkElement>(); fe && IsStartButton(fe)) button = fe;
    }
    if (!button) return;

    {
        std::lock_guard<std::mutex> lock(g_mutex);
        // forget instances whose icon is gone (the button was rebuilt), and don't attach twice
        g_instances.erase(std::remove_if(g_instances.begin(), g_instances.end(), [](const Instance& in) {
            return in.thread == GetCurrentThreadId() && !in.icon.get(); }), g_instances.end());
        for (const auto& in : g_instances)
            if (in.icon.get() == icon) return;
    }

    Instance in;
    in.thread = GetCurrentThreadId();
    in.icon = winrt::make_weak(icon);
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_instances.push_back(in);
    }
    HookTaskbarWindows();

    // the player sets up its visual once loaded, and again on theme changes
    icon.Loaded([in](const wf::IInspectable&, const wux::RoutedEventArgs&) {
        try { Recolor(in); } catch (...) {}
    });
    icon.ActualThemeChanged([in](const wux::FrameworkElement& sender, const wf::IInspectable&) {
        // after the player has rebuilt its visual for the new theme
        sender.Dispatcher().RunAsync(winrt::Windows::UI::Core::CoreDispatcherPriority::Low, [in] {
            try { Recolor(in); } catch (...) {}
        });
    });
    // The player sets its logo up when it's ready (after Explorer starts, it's often later than
    // the events above), so look again every 2 s. Does nothing when nothing changed.
    wux::DispatcherTimer timer;
    timer.Interval(std::chrono::seconds(2));
    timer.Tick([in](const wf::IInspectable& sender, const wf::IInspectable&) {
        if (!in.icon.get()) { sender.as<wux::DispatcherTimer>().Stop(); in.applied->timer = nullptr; return; }
        try { Recolor(in); } catch (...) {}
    });
    timer.Start();
    in.applied->timer = timer;
    button.AddHandler(wux::UIElement::PointerPressedEvent(),
                      winrt::box_value(wux::Input::PointerEventHandler([in](const wf::IInspectable&, const wux::Input::PointerRoutedEventArgs&) {
                          try { Recolor(in); } catch (...) {}
                      })), true);
    Recolor(in);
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
