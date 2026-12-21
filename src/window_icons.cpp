#include "window_icons.h"
#include "app_paths.h"
#include <appmodel.h>
#include <dwmapi.h>
#include <propsys.h>
#include <propkey.h>
#include <propvarutil.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include <algorithm>
#include <cwchar>

namespace {

constexpr const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr const wchar_t* kRunValue = L"Iconger";

WindowIconKeeper* g_keeper = nullptr; // the hook callback has no user pointer

std::wstring RulesFile() { return DataDir() + L"\\window_icons.tsv"; }

std::wstring Lower(std::wstring s)
{
    if (!s.empty()) CharLowerBuffW(s.data(), (DWORD)s.size());
    return s;
}

bool IsShellWindow(HWND hwnd)
{
    wchar_t cls[64] = {};
    GetClassNameW(hwnd, cls, (int)std::size(cls));
    for (const wchar_t* c : { L"Progman", L"WorkerW", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd" })
        if (_wcsicmp(cls, c) == 0) return true;
    return false;
}

HICON CurrentIcon(HWND hwnd, WPARAM which)
{
    DWORD_PTR icon = 0;
    SendMessageTimeoutW(hwnd, WM_GETICON, which, 0, SMTO_ABORTIFHUNG, 150, &icon);
    return (HICON)icon;
}

} // namespace

bool HasTaskbarButton(HWND hwnd)
{
    if (!IsWindow(hwnd) || !IsWindowVisible(hwnd) || GetAncestor(hwnd, GA_ROOT) != hwnd) return false;
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (ex & WS_EX_TOOLWINDOW) return false;
    if (GetWindow(hwnd, GW_OWNER) && !(ex & WS_EX_APPWINDOW)) return false;
    DWORD cloaked = 0; // e.g. windows on another virtual desktop, suspended Store apps
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return false;
    return !IsShellWindow(hwnd);
}

std::wstring WindowExePath(HWND hwnd)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    HANDLE proc = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr;
    if (!proc) return {};
    wchar_t buf[MAX_PATH * 2];
    DWORD len = (DWORD)std::size(buf);
    std::wstring out;
    if (QueryFullProcessImageNameW(proc, 0, buf, &len)) out.assign(buf, len);
    CloseHandle(proc);
    return out;
}

bool WindowIsPackaged(HWND hwnd)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    HANDLE proc = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr;
    if (!proc) return false;
    UINT32 len = 0;
    const bool packaged = GetPackageFullName(proc, &len, nullptr) == ERROR_INSUFFICIENT_BUFFER;
    CloseHandle(proc);
    return packaged;
}

std::wstring ExeDisplayName(const std::wstring& exe)
{
    DWORD dummy = 0, size = GetFileVersionInfoSizeW(exe.c_str(), &dummy);
    if (size) {
        std::vector<uint8_t> data(size);
        struct Lang { WORD lang, codepage; }* langs = nullptr;
        UINT langBytes = 0;
        if (GetFileVersionInfoW(exe.c_str(), 0, size, data.data()) &&
            VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", (void**)&langs, &langBytes) && langBytes >= sizeof(Lang)) {
            wchar_t path[64];
            swprintf_s(path, L"\\StringFileInfo\\%04x%04x\\FileDescription", langs[0].lang, langs[0].codepage);
            wchar_t* desc = nullptr;
            UINT descLen = 0;
            if (VerQueryValueW(data.data(), path, (void**)&desc, &descLen) && desc && descLen > 1) {
                std::wstring d(desc);
                while (!d.empty() && iswspace(d.back())) d.pop_back();
                if (!d.empty()) return d;
            }
        }
    }
    return FileStem(exe);
}

std::vector<RunningApp> EnumerateTaskbarApps()
{
    struct Ctx { std::vector<RunningApp> apps; DWORD self; };
    Ctx ctx{ {}, GetCurrentProcessId() };
    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        auto& c = *reinterpret_cast<Ctx*>(lp);
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid == c.self || !HasTaskbarButton(hwnd) || GetWindowTextLengthW(hwnd) == 0) return TRUE;
        std::wstring exe = WindowExePath(hwnd);
        if (exe.empty()) return TRUE; // e.g. a process running as administrator
        // Store apps are hosted by ApplicationFrameHost; their icon comes from the package
        if (_wcsicmp(FileStem(exe).c_str(), L"ApplicationFrameHost") == 0 || WindowIsPackaged(hwnd)) return TRUE;
        auto it = std::find_if(c.apps.begin(), c.apps.end(),
                               [&](const RunningApp& a) { return _wcsicmp(a.exe.c_str(), exe.c_str()) == 0; });
        if (it == c.apps.end()) {
            RunningApp a;
            a.exe = exe;
            a.name = ExeDisplayName(exe);
            a.appId = TaskbarAppIdForProcess(pid);
            c.apps.push_back(std::move(a));
            it = c.apps.end() - 1;
        }
        it->windows.push_back(hwnd);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
    std::sort(ctx.apps.begin(), ctx.apps.end(), [](const RunningApp& a, const RunningApp& b) {
        return CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE, a.name.c_str(), -1,
                               b.name.c_str(), -1, nullptr, nullptr, 0) == CSTR_LESS_THAN;
    });
    return ctx.apps;
}

// ============================================================================
// Taskbar app IDs
// ============================================================================

namespace {

// Explorer's app ID resolver: undocumented, same layout since Windows 8. Only the first
// four methods are declared; nothing past them is called.
MIDL_INTERFACE("DE25675A-72DE-44b4-9373-05170450C140")
IApplicationResolver8 : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetAppIDForShortcut(IShellItem* item, PWSTR* id) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetAppIDForShortcutObject(IShellLinkW* link, IShellItem* item, PWSTR* id) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetAppIDForWindow(HWND hwnd, PWSTR* id, BOOL* pinningPrevented,
                                                        BOOL* explicitId, BOOL* embeddedShortcutValid) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetAppIDForProcess(DWORD pid, PWSTR* id, BOOL* pinningPrevented,
                                                         BOOL* explicitId, BOOL* embeddedShortcutValid) = 0;
};
const CLSID kApplicationResolver = { 0x660b90c8, 0x73a9, 0x4b58, { 0x8c, 0xae, 0x35, 0x5b, 0x7f, 0x55, 0x34, 0x1b } };

Microsoft::WRL::ComPtr<IApplicationResolver8> Resolver()
{
    Microsoft::WRL::ComPtr<IApplicationResolver8> r;
    CoCreateInstance(kApplicationResolver, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IApplicationResolver8), &r);
    return r;
}

std::wstring TakeString(HRESULT hr, PWSTR s)
{
    std::wstring out = SUCCEEDED(hr) && s ? s : L"";
    CoTaskMemFree(s);
    return out;
}

} // namespace

std::wstring TaskbarAppIdForProcess(DWORD pid)
{
    auto r = Resolver();
    if (!r) return L"";
    PWSTR id = nullptr;
    BOOL a, b, c;
    const HRESULT hr = r->GetAppIDForProcess(pid, &id, &a, &b, &c); // before TakeString copies `id`
    return TakeString(hr, id);
}

std::wstring TaskbarAppIdForShortcut(const std::wstring& lnkPath)
{
    auto r = Resolver();
    Microsoft::WRL::ComPtr<IShellItem> item;
    if (!r || FAILED(SHCreateItemFromParsingName(lnkPath.c_str(), nullptr, IID_PPV_ARGS(&item)))) return L"";
    PWSTR id = nullptr;
    const HRESULT hr = r->GetAppIDForShortcut(item.Get(), &id);
    return TakeString(hr, id);
}

// ============================================================================
// Rules
// ============================================================================

std::wstring WindowIconRules::Key(const std::wstring& exe) { return Lower(exe); }

void WindowIconRules::Load()
{
    m_rules.clear();
    std::vector<uint8_t> bytes;
    if (!ReadWholeFile(RulesFile(), bytes)) return;
    std::wstring text = Utf8ToWide(std::string(bytes.begin(), bytes.end()));
    size_t pos = 0;
    while (pos < text.size()) {
        size_t eol = text.find(L'\n', pos);
        if (eol == std::wstring::npos) eol = text.size();
        std::wstring line = text.substr(pos, eol - pos);
        pos = eol + 1;
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        size_t tab = line.find(L'\t'); // exe \t ico
        if (tab == std::wstring::npos || tab == 0 || tab + 1 >= line.size()) continue;
        m_rules[Key(line.substr(0, tab))] = line.substr(tab + 1);
    }
}

bool WindowIconRules::Save() const
{
    std::wstring text;
    for (const auto& [exe, ico] : m_rules) text += exe + L"\t" + ico + L"\n";
    std::string utf8 = WideToUtf8(text);
    std::wstring tmp = RulesFile() + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = utf8.empty() || (WriteFile(h, utf8.data(), (DWORD)utf8.size(), &written, nullptr) && written == utf8.size());
    CloseHandle(h);
    return ok && MoveFileExW(tmp.c_str(), RulesFile().c_str(), MOVEFILE_REPLACE_EXISTING);
}

const std::wstring* WindowIconRules::Get(const std::wstring& exe) const
{
    auto it = m_rules.find(Key(exe));
    return it == m_rules.end() ? nullptr : &it->second;
}

void WindowIconRules::Set(const std::wstring& exe, const std::wstring& ico) { m_rules[Key(exe)] = ico; }
void WindowIconRules::Remove(const std::wstring& exe) { m_rules.erase(Key(exe)); }

// ============================================================================
// Window app identity (what the taskbar button shows)
// ============================================================================

namespace {

// The ID goes last: Windows reads the relaunch properties when a window's ID changes.
const PROPERTYKEY* const kIdentityKeys[4] = {
    &PKEY_AppUserModel_RelaunchIconResource, &PKEY_AppUserModel_RelaunchCommand,
    &PKEY_AppUserModel_RelaunchDisplayNameResource, &PKEY_AppUserModel_ID,
};

std::wstring* IdentityField(WindowIconKeeper::Identity& id, int i)
{
    std::wstring* f[4] = { &id.icon, &id.command, &id.name, &id.id };
    return f[i];
}

} // namespace

bool WindowIconKeeper::ReadIdentity(HWND hwnd, Identity& out)
{
    out = {};
    Microsoft::WRL::ComPtr<IPropertyStore> store;
    if (FAILED(SHGetPropertyStoreForWindow(hwnd, IID_PPV_ARGS(&store)))) return false;
    for (int i = 0; i < 4; ++i) {
        PROPVARIANT pv;
        PropVariantInit(&pv);
        if (SUCCEEDED(store->GetValue(*kIdentityKeys[i], &pv)) && pv.vt == VT_LPWSTR && pv.pwszVal)
            *IdentityField(out, i) = pv.pwszVal;
        PropVariantClear(&pv);
    }
    return true;
}

bool WindowIconKeeper::WriteIdentity(HWND hwnd, const Identity& identity)
{
    Microsoft::WRL::ComPtr<IPropertyStore> store;
    if (FAILED(SHGetPropertyStoreForWindow(hwnd, IID_PPV_ARGS(&store)))) return false;
    Identity copy = identity;
    bool ok = true;
    // Windows only uses the relaunch icon when the ID and all relaunch properties are set
    // (Chrome sets them the same way for its profile windows). Empty = remove the property.
    for (int i = 0; i < 4; ++i) {
        PROPVARIANT pv;
        PropVariantInit(&pv);
        const std::wstring& v = *IdentityField(copy, i);
        if (!v.empty() && FAILED(InitPropVariantFromString(v.c_str(), &pv))) { ok = false; continue; }
        ok &= SUCCEEDED(store->SetValue(*kIdentityKeys[i], pv));
        PropVariantClear(&pv);
    }
    return SUCCEEDED(store->Commit()) && ok;
}

std::wstring WindowIconKeeper::AppIdFor(const std::wstring& exe, const std::wstring& ico)
{
    std::wstring key = WindowIconRules::Key(exe) + L"|" + Lower(ico);
    uint64_t h = 1469598103934665603ull; // FNV-1a
    for (wchar_t c : key) { h ^= (uint64_t)c; h *= 1099511628211ull; }
    wchar_t id[64];
    swprintf_s(id, L"Iconger.CustomIcon.%016llx", (unsigned long long)h);
    return id;
}

void WindowIconKeeper::RestoreWindow(HWND hwnd, const Applied& a)
{
    if (!IsWindow(hwnd)) return;
    DWORD_PTR r;
    SendMessageTimeoutW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)a.origBig, SMTO_ABORTIFHUNG, 200, &r);
    SendMessageTimeoutW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)a.origSmall, SMTO_ABORTIFHUNG, 200, &r);
    if (!a.appId.empty()) WriteIdentity(hwnd, a.origIdentity); // back to the app's own taskbar group
}

// ============================================================================
// Keeper
// ============================================================================

void WindowIconKeeper::Start(const WindowIconRules* rules)
{
    m_rules = rules;
    if (!m_hook) {
        g_keeper = this;
        // out-of-context: delivered on this thread through its message loop, no DLL injection
        m_hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr, OnWinEvent, 0, 0,
                                 WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
    ApplyAll();
}

void WindowIconKeeper::Stop()
{
    if (m_hook) UnhookWinEvent(m_hook);
    m_hook = nullptr;
    if (g_keeper == this) g_keeper = nullptr;
    // Put the originals back before our icons are destroyed, or the windows would
    // be left pointing at freed icons.
    for (auto& [hwnd, a] : m_applied) RestoreWindow(hwnd, a);
    m_applied.clear();
    for (auto& [key, ic] : m_icons) {
        if (ic.bigIcon) DestroyIcon(ic.bigIcon);
        if (ic.smallIcon) DestroyIcon(ic.smallIcon);
    }
    m_icons.clear();
}

void CALLBACK WindowIconKeeper::OnWinEvent(HWINEVENTHOOK, DWORD, HWND hwnd, LONG idObject, LONG idChild, DWORD, DWORD)
{
    if (idObject == OBJID_WINDOW && idChild == CHILDID_SELF && g_keeper) g_keeper->Apply(hwnd);
}

const WindowIconKeeper::Icons* WindowIconKeeper::IconsFor(const std::wstring& ico, UINT dpi)
{
    std::wstring key = ico + L"|" + std::to_wstring(dpi);
    auto it = m_icons.find(key);
    if (it != m_icons.end()) return &it->second;
    Icons ic;
    int bigPx = GetSystemMetricsForDpi(SM_CXICON, dpi), smallPx = GetSystemMetricsForDpi(SM_CXSMICON, dpi);
    ic.bigIcon = (HICON)LoadImageW(nullptr, ico.c_str(), IMAGE_ICON, bigPx, bigPx, LR_LOADFROMFILE);
    ic.smallIcon = (HICON)LoadImageW(nullptr, ico.c_str(), IMAGE_ICON, smallPx, smallPx, LR_LOADFROMFILE);
    if (!ic.bigIcon || !ic.smallIcon) {
        if (ic.bigIcon) DestroyIcon(ic.bigIcon);
        if (ic.smallIcon) DestroyIcon(ic.smallIcon);
        return nullptr;
    }
    return &(m_icons[key] = ic);
}

void WindowIconKeeper::Apply(HWND hwnd)
{
    if (!HasTaskbarButton(hwnd)) return;
    auto it = m_applied.find(hwnd);
    // Packaged apps (e.g. Windows Terminal) get their taskbar identity from the package: a
    // foreign app ID plus a relaunch command into WindowsApps (which can't be started
    // directly) breaks their button and any pin made from it. Also stops older saved rules.
    if (it == m_applied.end() && WindowIsPackaged(hwnd)) return;
    std::wstring exe = it != m_applied.end() ? it->second.exe : WindowExePath(hwnd);
    if (exe.empty()) return;
    const std::wstring* ico = m_rules ? m_rules->Get(exe) : nullptr;
    if (ico && IsPinnedProcess(hwnd)) ico = nullptr; // a rule made while it wasn't pinned
    const bool iconOnly = !ico; // a pinned app: the pin's identity must stay
    if (!ico) {
        auto p = m_pinned.find(WindowIconRules::Key(exe));
        if (p == m_pinned.end()) return;
        ico = &p->second;
    }
    const Icons* ic = IconsFor(*ico, GetDpiForWindow(hwnd));
    if (!ic) return;
    const std::wstring appId = AppIdFor(exe, *ico);
    Identity current;
    const bool haveIdentity = ReadIdentity(hwnd, current);
    if (it != m_applied.end() && it->second.bigIcon == ic->bigIcon && CurrentIcon(hwnd, ICON_BIG) == ic->bigIcon &&
        (iconOnly || !haveIdentity || current.id == appId))
        return; // still ours

    Applied a;
    if (it != m_applied.end()) {
        a = it->second; // keep the true originals when re-applying...
        // ...unless the app put up an icon of its own since: it may have freed the old one,
        // so that's the one to give back
        const HICON nowBig = CurrentIcon(hwnd, ICON_BIG);
        auto ours = [&](HICON h) {
            return std::any_of(m_icons.begin(), m_icons.end(), [h](const auto& kv) {
                return kv.second.bigIcon == h || kv.second.smallIcon == h; });
        };
        if (nowBig && !ours(nowBig)) {
            a.origBig = nowBig;
            const HICON nowSmall = CurrentIcon(hwnd, ICON_SMALL);
            a.origSmall = ours(nowSmall) ? nullptr : nowSmall;
        }
    } else {
        a.exe = WindowIconRules::Key(exe);
        a.origBig = CurrentIcon(hwnd, ICON_BIG);
        a.origSmall = CurrentIcon(hwnd, ICON_SMALL);
        if (haveIdentity) a.origIdentity = current;
    }
    DWORD_PTR r;
    SetLastError(0);
    if (!SendMessageTimeoutW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)ic->bigIcon, SMTO_ABORTIFHUNG, 200, &r)) {
        // Windows won't let a normal program change the windows of one running as administrator
        if (GetLastError() == ERROR_ACCESS_DENIED &&
            std::find(m_blocked.begin(), m_blocked.end(), a.exe) == m_blocked.end())
            m_blocked.push_back(a.exe);
        return;
    }
    SendMessageTimeoutW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)ic->smallIcon, SMTO_ABORTIFHUNG, 200, &r);
    a.bigIcon = ic->bigIcon;
    a.smallIcon = ic->smallIcon;
    // the taskbar button: give the window an identity of its own that carries the icon
    if (iconOnly) {
        // (an ungrouped button shows the window icon set above)
    } else if (haveIdentity && current.id != appId) {
        Identity ours;
        ours.id = appId;
        ours.icon = *ico + L",0";
        ours.command = L"\"" + exe + L"\"";
        ours.name = ExeDisplayName(exe);
        if (WriteIdentity(hwnd, ours)) a.appId = appId;
    } else if (haveIdentity) {
        a.appId = appId;
    }
    m_applied[hwnd] = a;
}

void WindowIconKeeper::ApplyAll()
{
    if ((!m_rules || m_rules->All().empty()) && m_pinned.empty()) return;
    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        reinterpret_cast<WindowIconKeeper*>(lp)->Apply(hwnd);
        return TRUE;
    }, reinterpret_cast<LPARAM>(this));
}

void WindowIconKeeper::SetPinnedIcons(std::map<std::wstring, std::wstring> icons)
{
    for (const auto& [exe, ico] : m_pinned) {
        auto now = icons.find(exe);
        if (now == icons.end() || now->second != ico) RestoreApp(exe); // gone or changed (re-applied below)
    }
    m_pinned = std::move(icons);
    if (m_hook) ApplyAll();
}

bool WindowIconKeeper::IsPinnedProcess(HWND hwnd) const
{
    if (m_pinnedIds.empty()) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    const std::wstring id = Lower(TaskbarAppIdForProcess(pid));
    return !id.empty() && std::find(m_pinnedIds.begin(), m_pinnedIds.end(), id) != m_pinnedIds.end();
}

void WindowIconKeeper::SetPinnedAppIds(const std::vector<std::wstring>& ids)
{
    m_pinnedIds.clear();
    for (const auto& id : ids) m_pinnedIds.push_back(Lower(id));
    // windows a rule gave an identity of their own while their app wasn't seen as pinned
    for (auto it = m_applied.begin(); it != m_applied.end();) {
        if (it->second.appId.empty() || !IsPinnedProcess(it->first)) { ++it; continue; }
        RestoreWindow(it->first, it->second);
        it = m_applied.erase(it);
    }
    if (m_hook) ApplyAll();
}

void WindowIconKeeper::RestoreApp(const std::wstring& exe)
{
    std::wstring key = WindowIconRules::Key(exe);
    for (auto it = m_applied.begin(); it != m_applied.end();) {
        if (it->second.exe != key) { ++it; continue; }
        RestoreWindow(it->first, it->second);
        it = m_applied.erase(it);
    }
    m_blocked.erase(std::remove(m_blocked.begin(), m_blocked.end(), key), m_blocked.end());
}

void WindowIconKeeper::Tick()
{
    if (!m_hook) return;
    for (auto it = m_applied.begin(); it != m_applied.end();)
        it = IsWindow(it->first) ? std::next(it) : m_applied.erase(it);
    // Re-applies where an app set its own icon again, and catches windows that got
    // their taskbar button after the "shown" event (e.g. untitled at first).
    ApplyAll();
}

// ============================================================================
// Start with Windows
// ============================================================================

bool SetStartWithWindows(bool enable, const std::wstring& exe)
{
    if (!enable) {
        LSTATUS s = RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunValue);
        return s == ERROR_SUCCESS || s == ERROR_FILE_NOT_FOUND;
    }
    std::wstring cmd = L"\"" + exe + L"\" --background";
    return RegSetKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, REG_SZ, cmd.c_str(),
                           (DWORD)((cmd.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

bool StartsWithWindows()
{
    DWORD size = 0;
    return RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, RRF_RT_REG_SZ, nullptr, nullptr, &size) == ERROR_SUCCESS;
}
