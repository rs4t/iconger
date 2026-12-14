// EXPERIMENTAL: iconger_start.dll, loaded into explorer.exe through the XAML diagnostics
// API (InitializeXamlDiagnosticsEx, the way TranslucentTB does it). It watches the taskbar's
// XAML tree for the Windows 11 Start button and recolours its icon: the icon's own visual
// (Windows' animated logo) is moved into a LayerVisual whose effect is a colour matrix read
// from %LOCALAPPDATA%\Iconger\start-button-color.txt. Windows keeps drawing and animating
// its icon as always; only the colours change. Without that file the effect is removed.
// Iconger posts the "Iconger.StartButton.Reload" message to the taskbar windows when the
// file changes. Nothing on disk is changed; an Explorer restart removes it all.
// While %LOCALAPPDATA%\Iconger\taskbar-accent.txt exists, the Start icon gets its matrix
// instead, and so do the app buttons' icons (see "app buttons" below).
#include <unknwn.h>
#include <windows.h>
#include <ocidl.h>
#include <xamlom.h>
#include <commctrl.h>
#include <shlobj.h>
#include <windows.graphics.effects.interop.h>
#include <algorithm>
#include <cmath>
#include <array>
#include <fstream>
#include <map>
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
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Xaml.h>
#include <winrt/Windows.UI.Xaml.Automation.h>
#include <winrt/Windows.UI.Xaml.Automation.Peers.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Hosting.h>
#include <winrt/Windows.UI.Xaml.Input.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Xaml.Media.Imaging.h>

#include "start_button_shared.h"

namespace wf = winrt::Windows::Foundation;
namespace wge = winrt::Windows::Graphics::Effects;
namespace wuc = winrt::Windows::UI::Composition;
namespace wux = winrt::Windows::UI::Xaml;
namespace wuxh = winrt::Windows::UI::Xaml::Hosting;
namespace wuxm = winrt::Windows::UI::Xaml::Media;
namespace wuxc = winrt::Windows::UI::Xaml::Controls;
namespace wuxap = winrt::Windows::UI::Xaml::Automation::Peers;
namespace wuxmi = winrt::Windows::UI::Xaml::Media::Imaging;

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

std::wstring DataPath(const wchar_t* name)
{
    PWSTR base = nullptr;
    std::wstring path;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base)))
        path = std::wstring(base) + L"\\Iconger\\" + name;
    CoTaskMemFree(base);
    return path;
}

// 20 numbers on line `lineNo` (1-based) of the file. False = no file (or a broken one).
bool ReadMatrixLine(const wchar_t* name, int lineNo, Matrix& m)
{
    std::ifstream f(DataPath(name));
    std::string line;
    for (int i = 0; i < lineNo; ++i)
        if (!std::getline(f, line)) return false;
    std::istringstream in(line);
    for (float& v : m)
        if (!(in >> v)) return false;
    return true;
}

std::wstring Widen(const std::string& s)
{
    std::wstring w(MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), (int)w.size());
    return w;
}

// The accent tint for the taskbar app `appId`: false when it's off or this app isn't chosen.
bool AccentFor(const std::wstring& appId, Matrix& m)
{
    std::ifstream f(DataPath(TASKBAR_ACCENT_NAME));
    std::string line, on, which;
    if (!std::getline(f, line)) return false;
    std::istringstream in(line);
    bool identity = true;
    for (int i = 0; i < 20; ++i) {
        if (!(in >> m[i])) return false;
        identity &= std::abs(m[i] - ((i < 16 && i % 5 == 0) ? 1.0f : 0.0f)) < 1e-4f;
    }
    // At 0% strength: Windows' own icon, not our copy of it (a copy rendered back isn't quite the same)
    if (identity) return false;
    if (!std::getline(f, line) || !std::getline(f, line)) return false; // (line 2: the strength)
    std::istringstream flags(line);
    flags >> on >> which;
    if (on != "on") return false;
    if (which == "all") return true;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!appId.empty() && _wcsicmp(Widen(line).c_str(), appId.c_str()) == 0) return true;
    }
    return false;
}

// The Start colours: the accent tint while it's on for Start, else the second line of the colour file.
bool ReadMatrix(Matrix& m)
{
    return AccentFor(TASKBAR_START_ID, m) || ReadMatrixLine(STARTBTN_COLOR_NAME, 2, m);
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

// ---- app buttons: tinted with the accent colour ----
// An app icon is a XAML Image showing a bitmap Windows made from the app's icon. We render it
// once (RenderTargetBitmap), keep those pixels, and show a recoloured copy in its place. When
// the taskbar sets a new icon, that one is rendered and recoloured the same way.
struct AppIcon {
    DWORD thread = 0;
    winrt::weak_ref<wuxc::Image> image;
    winrt::weak_ref<wux::UIElement> button;
    std::wstring appId, name;              // the button's, as UI Automation reports them (under g_mutex)
    wuxm::ImageSource original{ nullptr }; // what the taskbar put there
    wuxm::ImageSource tinted{ nullptr };   // our copy of it
    std::vector<uint8_t> pixels;           // the original, premultiplied BGRA
    int w = 0, h = 0, tries = 0;
    bool rendering = false;
    Matrix matrix{};
};
std::vector<std::shared_ptr<AppIcon>> g_apps; // under g_mutex; each used on its own UI thread

// The button's app ID ("Appid: md.obsidian" in UI Automation) and name ("Obsidian (2) pinned").
void ReadIdentity(AppIcon& a)
{
    auto button = a.button.get();
    if (!button) return;
    auto peer = wuxap::FrameworkElementAutomationPeer::CreatePeerForElement(button);
    if (!peer) return;
    std::wstring id(peer.GetAutomationId()), name(peer.GetName());
    const std::wstring prefix = L"Appid: ";
    if (id.compare(0, prefix.size(), prefix) == 0) id.erase(0, prefix.size());
    std::lock_guard<std::mutex> lock(g_mutex);
    a.appId = id;
    a.name = name;
}

// For Iconger, which matches its apps to these buttons (see TASKBAR_BUTTONS_NAME).
void WriteButtons()
{
    std::string text;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (const auto& a : g_apps) {
            if (a->appId.empty()) continue;
            for (const std::wstring* s : { &a->appId, &a->name }) {
                std::string u(WideCharToMultiByte(CP_UTF8, 0, s->c_str(), (int)s->size(), nullptr, 0, nullptr, nullptr), '\0');
                WideCharToMultiByte(CP_UTF8, 0, s->c_str(), (int)s->size(), u.data(), (int)u.size(), nullptr, nullptr);
                text += u;
                text += s == &a->appId ? '\t' : '\n';
            }
        }
        // (the lock also keeps two taskbars from writing at once)
        const std::wstring path = DataPath(TASKBAR_BUTTONS_NAME), tmp = path + L".tmp";
        std::ofstream(tmp, std::ios::binary | std::ios::trunc) << text;
        MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
    }
}

// Every tinted copy we made, and the taskbar's icon it was made from. Some buttons have a
// second image that copies the first one's picture: that one must never take our copy for
// Windows' icon (it would "restore" to a tinted copy). (Under g_mutex.)
std::map<void*, wuxm::ImageSource> g_copies;

// The taskbar's icon behind `src` if it's one of our copies, else null.
wuxm::ImageSource CopyOf(const wuxm::ImageSource& src)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    auto it = g_copies.find(winrt::get_abi(src));
    return it == g_copies.end() ? nullptr : it->second;
}

void ShowTinted(AppIcon& a, const wuxc::Image& img, const Matrix& m)
{
    wuxmi::WriteableBitmap bmp(a.w, a.h);
    uint8_t* out = bmp.PixelBuffer().data();
    for (size_t i = 0; i + 3 < a.pixels.size(); i += 4) {
        const uint8_t* p = &a.pixels[i];
        if (!p[3]) { out[i] = out[i + 1] = out[i + 2] = out[i + 3] = 0; continue; }
        const float al = p[3] / 255.0f, in[4] = { p[2] / 255.0f / al, p[1] / 255.0f / al, p[0] / 255.0f / al, al };
        float c[4];
        for (int k = 0; k < 4; ++k) {
            float v = m[16 + k];
            for (int j = 0; j < 4; ++j) v += in[j] * m[j * 4 + k];
            c[k] = std::clamp(v, 0.0f, 1.0f);
        }
        out[i] = (uint8_t)(c[2] * c[3] * 255 + 0.5f);
        out[i + 1] = (uint8_t)(c[1] * c[3] * 255 + 0.5f);
        out[i + 2] = (uint8_t)(c[0] * c[3] * 255 + 0.5f);
        out[i + 3] = (uint8_t)(c[3] * 255 + 0.5f);
    }
    bmp.Invalidate();
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (a.tinted) g_copies.erase(winrt::get_abi(a.tinted));
        g_copies.insert_or_assign(winrt::get_abi(bmp.as<wuxm::ImageSource>()), a.original);
    }
    a.tinted = bmp;
    a.matrix = m;
    img.Source(bmp); // (our Source callback sees it's ours and does nothing)
}

void TintApp(const std::shared_ptr<AppIcon>& a);

void RenderApp(const std::shared_ptr<AppIcon>& a, const wuxc::Image& img)
{
    if (a->rendering) return;
    a->rendering = true;
    wuxmi::RenderTargetBitmap rtb;
    auto dispatcher = img.Dispatcher();
    auto done = [a, dispatcher](bool ok, std::vector<uint8_t> px, int w, int h) {
        dispatcher.RunAsync(winrt::Windows::UI::Core::CoreDispatcherPriority::Normal, [a, ok, px = std::move(px), w, h]() mutable {
            a->rendering = false;
            const bool empty = std::none_of(px.begin(), px.end(), [](uint8_t b) { return b != 0; });
            auto img = a->image.get();
            if (!img) return;
            if (!ok || empty) { // not drawn yet (it just arrived): look again in a moment, a few times
                if (++a->tries > 6) return;
                wux::DispatcherTimer t;
                t.Interval(std::chrono::milliseconds(500));
                t.Tick([a](const wf::IInspectable& s, const wf::IInspectable&) {
                    s.as<wux::DispatcherTimer>().Stop();
                    try { TintApp(a); } catch (...) {}
                });
                t.Start();
                return;
            }
            if (img.Source() != a->original) { TintApp(a); return; } // changed meanwhile
            a->pixels = std::move(px);
            a->w = w;
            a->h = h;
            a->tries = 0;
            TintApp(a);
        });
    };
    rtb.RenderAsync(img).Completed([rtb, done](const wf::IAsyncAction&, wf::AsyncStatus status) {
        if (status != wf::AsyncStatus::Completed) { done(false, {}, 0, 0); return; }
        try {
            rtb.GetPixelsAsync().Completed([rtb, done](const wf::IAsyncOperation<winrt::Windows::Storage::Streams::IBuffer>& op, wf::AsyncStatus s) {
                if (s != wf::AsyncStatus::Completed) { done(false, {}, 0, 0); return; }
                auto buf = op.GetResults();
                const int w = rtb.PixelWidth(), h = rtb.PixelHeight();
                if (w <= 0 || h <= 0 || buf.Length() < (uint32_t)w * h * 4) { done(false, {}, 0, 0); return; }
                done(true, std::vector<uint8_t>(buf.data(), buf.data() + (size_t)w * h * 4), w, h);
            });
        } catch (...) {
            done(false, {}, 0, 0);
        }
    });
}

// Brings one app icon in line with the accent file: tinted copy, or the taskbar's own icon.
void TintApp(const std::shared_ptr<AppIcon>& a)
{
    auto img = a->image.get();
    if (!img) return;
    Matrix m{};
    ReadIdentity(*a);
    std::wstring appId;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        appId = a->appId;
    }
    const bool on = AccentFor(appId, m);
    auto src = img.Source();
    const bool ours = a->tinted && src == a->tinted;
    if (!ours && src) {
        if (auto real = CopyOf(src)) { // another image's tinted copy: go back to the real icon first
            img.Source(real);          // (our Source callback takes it from there)
            return;
        }
    }
    if (!on) {
        if (ours) img.Source(a->original);
        if (a->tinted) {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_copies.erase(winrt::get_abi(a->tinted));
        }
        a->tinted = nullptr;
        return;
    }
    if (ours) {
        if (a->matrix != m) ShowTinted(*a, img, m); // the accent changed
        return;
    }
    if (!src) return;
    if (src == a->original && !a->pixels.empty()) { ShowTinted(*a, img, m); return; } // same icon, set again
    a->original = src; // a new icon from the taskbar
    a->pixels.clear();
    RenderApp(a, img);
}

void RecolorThread()
{
    std::vector<Instance> mine;
    std::vector<std::shared_ptr<AppIcon>> apps;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (const auto& in : g_instances)
            if (in.thread == GetCurrentThreadId()) mine.push_back(in);
        for (const auto& a : g_apps)
            if (a->thread == GetCurrentThreadId()) apps.push_back(a);
    }
    for (const auto& in : mine) {
        try { Recolor(in); } catch (...) {}
    }
    for (const auto& a : apps) {
        try { TintApp(a); } catch (...) {}
    }
    if (!apps.empty()) WriteButtons(); // (names change as windows open and close)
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
        if (IsTaskbarClass(hwnd) && GetPropW(hwnd, STARTBTN_PROP) != STARTBTN_ATTACHED_ACCENT &&
            SetWindowSubclass(hwnd, TaskbarProc, 1, 0))
            SetPropW(hwnd, STARTBTN_PROP, STARTBTN_ATTACHED_ACCENT);
        return TRUE;
    }, 0);
}

// The helper couldn't start watching: mark this Explorer's taskbars so Iconger can say why.
void MarkBusy()
{
    EnumWindows([](HWND hwnd, LPARAM) -> BOOL {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        const HANDLE mark = pid == GetCurrentProcessId() && IsTaskbarClass(hwnd) ? GetPropW(hwnd, STARTBTN_PROP) : STARTBTN_ATTACHED_ACCENT;
        // (an old helper holding the connection is reported as itself, not as another program)
        if (mark != STARTBTN_ATTACHED_ACCENT && mark != STARTBTN_ATTACHED && mark != STARTBTN_ATTACHED_ACCENT_ALL && mark != STARTBTN_OLD_PICTURE) SetPropW(hwnd, STARTBTN_PROP, STARTBTN_BUSY);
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

bool IsTaskListButton(const wux::DependencyObject& o)
{
    return std::wstring(winrt::get_class_name(o)).find(L"TaskListButton") != std::wstring::npos;
}

// The app icon of a taskbar button (not its badge, the small picture some apps put on it).
// Its taskbar button, or null if it's not one.
wux::UIElement AppButtonOf(const wuxc::Image& img)
{
    // The badge (Taskbar.Badge#BadgeControl) can hold an unnamed image of its own. A copy of it
    // would be a snapshot taken while the badge animates in: half drawn, and never updated.
    auto badgeLike = [](const wux::DependencyObject& o) {
        std::wstring s(winrt::get_class_name(o)); // class, then name: "Taskbar.Badge#BadgeControl"
        if (auto fe = o.try_as<wux::FrameworkElement>()) s += L"#" + std::wstring(fe.Name());
        return s.find(L"Badge") != std::wstring::npos || s.find(L"Overlay") != std::wstring::npos;
    };
    wux::DependencyObject cur = img;
    for (int i = 0; i < 12 && cur; ++i) {
        if (badgeLike(cur)) return nullptr;
        cur = wuxm::VisualTreeHelper::GetParent(cur);
        if (cur && IsTaskListButton(cur)) return cur.try_as<wux::UIElement>();
    }
    return nullptr;
}

void AttachApp(const wuxc::Image& img)
{
    auto button = AppButtonOf(img);
    if (!button) return;
    auto a = std::make_shared<AppIcon>();
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        // forget icons that are gone (the button closed), and don't attach twice
        g_apps.erase(std::remove_if(g_apps.begin(), g_apps.end(), [](const auto& x) {
            return x->thread == GetCurrentThreadId() && !x->image.get(); }), g_apps.end());
        for (const auto& x : g_apps)
            if (x->image.get() == img) return;
        a->thread = GetCurrentThreadId();
        a->image = winrt::make_weak(img);
        a->button = winrt::make_weak(button);
        g_apps.push_back(a);
    }
    HookTaskbarWindows();
    img.RegisterPropertyChangedCallback(wuxc::Image::SourceProperty(), [a](const wux::DependencyObject&, const wux::DependencyProperty&) {
        try { TintApp(a); } catch (...) {}
    });
    TintApp(a);
    WriteButtons();
}

void AttachAppsIn(const wux::DependencyObject& root, int depth = 0)
{
    if (depth > 12) return;
    int n = wuxm::VisualTreeHelper::GetChildrenCount(root);
    for (int i = 0; i < n; ++i) {
        auto child = wuxm::VisualTreeHelper::GetChild(root, i);
        if (auto img = child.try_as<wuxc::Image>()) AttachApp(img);
        AttachAppsIn(child, depth + 1);
    }
}

struct Watcher : winrt::implements<Watcher, IVisualTreeServiceCallback2> {
    winrt::com_ptr<IXamlDiagnostics> diag;

    HRESULT STDMETHODCALLTYPE OnVisualTreeChange(ParentChildRelation, VisualElement element, VisualMutationType mutation) override
    {
        if (mutation != Add || !element.Type) return S_OK;
        const bool icon = element.Name && wcscmp(element.Name, L"Icon") == 0 && wcsstr(element.Type, L"AnimatedVisualPlayer");
        const bool button = wcscmp(element.Type, L"Taskbar.ExperienceToggleButton") == 0;
        const bool image = wcscmp(element.Type, L"Windows.UI.Xaml.Controls.Image") == 0;
        const bool appButton = wcsstr(element.Type, L"TaskListButton") != nullptr;
        if (!icon && !button && !image && !appButton) return S_OK;
        try {
            wf::IInspectable obj;
            if (FAILED(diag->GetIInspectableFromHandle(element.Handle, reinterpret_cast<::IInspectable**>(winrt::put_abi(obj)))))
                return S_OK;
            auto fe = obj.try_as<wux::FrameworkElement>();
            if (!fe) return S_OK;
            if (image) AttachApp(fe.as<wuxc::Image>());
            else if (appButton) { // its icon may be added before the button is in the tree: look again once it's loaded
                AttachAppsIn(fe);
                fe.Loaded([](const wf::IInspectable& s, const wux::RoutedEventArgs&) {
                    try { AttachAppsIn(s.as<wux::DependencyObject>()); } catch (...) {}
                });
            } else if (icon) Attach(fe);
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
