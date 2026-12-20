// ==WindhawkMod==
// @id              task-desktop-view-styler
// @name            Task View / Desktop View Styler
// @description     Restyles the native Windows 11 Task View (Desktop View) — rounded corners, cleaner backdrop, transparent desktops bar — by editing its live XAML tree, no overlay, non-invasive
// @version         4.6.0
// @author          mahtab-ali
// @github          https://github.com/mahtab-ali
// @include         explorer.exe
// @compilerOptions -lole32 -loleaut32 -lruntimeobject
// ==/WindhawkMod==

// ==WindhawkModReadme==
/*
# Task View / Desktop View Styler

![Styled Task View preview](https://raw.githubusercontent.com/mahtab-ali/taskview-clean-styler/main/screenshot.png)

Restyle the Windows 11 **Task View** (the **Desktop View** / virtual-desktops
switcher you get with `Win+Tab`) to give the window cards and desktop
thumbnails rounded corners, a cleaner backdrop, and an optional transparent
desktops bar.

Instead of drawing its own window, this mod **restyles the real Windows Task
View in place**. It attaches to Explorer's live XAML visual tree through
`InitializeXamlDiagnosticsEx` and, as Task View's elements are created, sets
`CornerRadius` / `Background` on the ones you target.

Works out of the box: rounds the thumbnail cards (and their hover/selection
backplates, so corners never conflict), optionally flattens borders, and can
clear the desktops bar's background. Only elements inside Task View / Alt+Tab
are touched — the taskbar and File Explorer are left alone.

## Using it together with Windows 11 Taskbar Styler

Explorer allows **one** XAML Diagnostics consumer. *Windows 11 Taskbar Styler*
and *Windows 11 File Explorer Styler* are consumers too, so when either of them
is running this mod stands down (nothing breaks, it just does nothing) and logs
why. In that case, put the Task View rules into Taskbar Styler instead — the
project README has a ready-made set of `controlStyles`. If you really want this
mod to take over, enable **Attach even if another XAML styler is running**
(that styler will then stop receiving updates).

## Tuning for your Windows build

The XAML element class names inside Task View change between builds, so the
target lists are configurable:

1. Turn on **Log element types (diagnostics)**.
2. Open Task View (Win+Tab) and read `%TEMP%\taskview-styler.log` (or the
   Windhawk log). You'll see `XAML + <Type>  name=<...>` for each element.
3. Add a distinctive substring of the element you want to style to **Round-corner
   targets** or **Clear-background targets** (matching is case-insensitive and
   checks both the type and the x:Name).
4. Turn diagnostics **off** for daily use — it's verbose and slows Task View.

This only *sets properties* on existing elements — no windows, no input hooks.
Disabling the mod reverts on the next Task View open (or Explorer restart).
*/
// ==/WindhawkModReadme==

// ==WindhawkModSettings==
/*
- cornerRadius: 8
  $name: Corner radius
  $description: Rounded-corner radius (px) applied to matched elements AND their hover/selection backplates, so the corners never conflict.
- removeBorders: true
  $name: Remove borders
  $description: Also zero the border thickness on rounded elements for a flatter, cleaner look.
- background: ""
  $name: Background tint (optional)
  $description: Hex color like #202024 or #CC202024 (AARRGGBB) painted on matched Panels/Borders/Controls. Empty = leave as-is.
- targets:
  - "SwitchItemListViewItem"
  - "VirtualDesktopThumbnailButton"
  - "BackgroundBorder"
  - "ListViewItemPresenter"
  - "ThumbnailBorderHighlight"
  $name: Round-corner targets
  $description: Round the corners of elements whose XAML type name or x_Name contains any of these substrings (case-insensitive). The card AND its hover/selection backplate are both listed so their radii match.
- clearBackground:
  - "VirtualDesktopBarBackground"
  $name: Clear-background targets
  $description: Make the background/backplate transparent on elements matching these substrings. VirtualDesktopBarBackground is the desktops-bar backplate, so only the clean desktops show.
- hideElements:
  - ""
  $name: Hide-element targets
  $description: Collapse (hide) elements matching these substrings. Use it to remove an extra overlay/backplate that draws on top of the default one. Find its name with diagnostics logging.
- moveDesktopsToTop:
  - ""
  $name: Move-to-top targets (EXPERIMENTAL)
  $description: Pin matching elements to the TOP via VerticalAlignment=Top + Grid row 0. WARNING — this fights Task View's layout animation, so the desktops slide up from the bottom and dragging gets jagged. Leave empty for the clean native fade.
- limitToTaskView: true
  $name: Only style Task View / Alt+Tab
  $description: Only match elements inside the Task View / Alt+Tab switcher (WindowsInternal.ComposableShell.Experiences.Switcher.*). Turning this off lets generic targets like BackgroundBorder also hit the taskbar and File Explorer.
- allowWithOtherStylers: false
  $name: Attach even if another XAML styler is running
  $description: Explorer supports only one XAML Diagnostics consumer. By default this mod stands down when Windows 11 Taskbar Styler or File Explorer Styler is loaded. Enable to take over anyway — the other styler stops receiving updates.
- logElementTypes: false
  $name: Log element types (diagnostics)
  $description: Write every created Task View XAML element's type/name to the log so you can discover what to target. Turn OFF for normal use — it is verbose and slows Task View.
*/
// ==/WindhawkModSettings==

#include <windows.h>
#include <ocidl.h>   // IObjectWithSite
#include <psapi.h>   // K32EnumProcessModules
#include <xamlom.h>

// The Win32 GetCurrentTime() macro (-> GetTickCount) collides with a WinRT XAML
// method of the same name; undefine it before pulling in the projections.
#undef GetCurrentTime

#include <winrt/Windows.UI.h>
#include <winrt/Windows.UI.Xaml.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Media.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cwctype>
#include <memory>
#include <new>
#include <string>
#include <unordered_set>
#include <vector>

namespace xaml = winrt::Windows::UI::Xaml;
namespace xc   = winrt::Windows::UI::Xaml::Controls;
namespace xm   = winrt::Windows::UI::Xaml::Media;

static constexpr wchar_t kSwitcherNamespace[] =
    L"WindowsInternal.ComposableShell.Experiences.Switcher.";

// ===================== Diagnostics → plain text file ===================
// Mirrored to %TEMP%\taskview-styler.log (only while diagnostics are on) so you
// can open it in Notepad instead of hunting through Windhawk's log viewer.
static std::wstring       g_logPath;
static std::atomic<bool>  g_fileLogEnabled{false};

static void FileLog(const wchar_t* line) {
    if (!g_fileLogEnabled || g_logPath.empty()) return;
    HANDLE h = CreateFileW(g_logPath.c_str(), FILE_APPEND_DATA,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    std::wstring l = std::wstring(line) + L"\r\n";
    int n = WideCharToMultiByte(CP_UTF8, 0, l.c_str(), (int)l.size(), nullptr, 0, nullptr, nullptr);
    if (n > 0) {
        std::string s((size_t)n, '\0');
        WideCharToMultiByte(CP_UTF8, 0, l.c_str(), (int)l.size(), s.data(), n, nullptr, nullptr);
        DWORD written = 0;
        WriteFile(h, s.data(), (DWORD)s.size(), &written, nullptr);
    }
    CloseHandle(h);
}

static void LogF(const wchar_t* fmt, ...) {
    wchar_t buf[1200];
    va_list ap;
    va_start(ap, fmt);
    vswprintf(buf, ARRAYSIZE(buf), fmt, ap);
    va_end(ap);
    Wh_Log(L"%s", buf);
    FileLog(buf);
}

// CLSID for our TAP (Tools-Assisted-Platform) object. Arbitrary but unique.
// {7C9D4B21-3E5A-4F18-9C2B-1A6E0F3D5B72}
static const CLSID CLSID_WindhawkTAP =
    { 0x7c9d4b21, 0x3e5a, 0x4f18, { 0x9c, 0x2b, 0x1a, 0x6e, 0x0f, 0x3d, 0x5b, 0x72 } };

// ============================ Settings =================================
// Read on the XAML UI thread(s) from OnVisualTreeChange and rewritten from the
// Windhawk thread in Wh_ModSettingsChanged, so every access goes through the
// lock (shared for readers, exclusive for the swap).

struct Settings {
    double            cornerRadius = 8.0;
    bool              removeBorders = true;
    bool              haveBg = false;
    winrt::Windows::UI::Color bgColor{};
    bool              logTypes = false;
    bool              limitToTaskView = true;
    bool              allowWithOtherStylers = false;
    std::vector<std::wstring> targets;       // round corners
    std::vector<std::wstring> clearTargets;  // strip background
    std::vector<std::wstring> hideTargets;   // collapse (hide)
    std::vector<std::wstring> topTargets;    // pin to top

    bool AnyRule() const {
        return !targets.empty() || !clearTargets.empty() ||
               !hideTargets.empty() || !topTargets.empty();
    }
};

// Immutable snapshots: readers copy the pointer under the lock and release it
// before touching XAML (property sets can re-enter OnVisualTreeChange).
static std::shared_ptr<const Settings> g_settings = std::make_shared<Settings>();
static SRWLOCK  g_settingsLock = SRWLOCK_INIT;

static std::shared_ptr<const Settings> GetSettings() {
    AcquireSRWLockShared(&g_settingsLock);
    auto s = g_settings;
    ReleaseSRWLockShared(&g_settingsLock);
    return s;
}
static std::atomic<bool> g_unloading{false};

// Read a Windhawk array setting (key[0], key[1], ...) into `out`, skipping
// blank entries (the settings UI stores an empty list as [""]).
static void LoadStringList(PCWSTR key, std::vector<std::wstring>& out) {
    out.clear();
    for (int i = 0; ; i++) {
        PCWSTR t = Wh_GetStringSetting(L"%s[%d]", key, i);
        if (!t) break;
        bool end = !*t;
        if (!end) out.emplace_back(t);
        Wh_FreeStringSetting(t);
        if (end) break;
    }
}

static bool ParseHexColor(const std::wstring& s, winrt::Windows::UI::Color& out) {
    std::wstring h = s;
    if (!h.empty() && h[0] == L'#') h.erase(0, 1);
    if (h.size() != 6 && h.size() != 8) return false;
    auto hx = [&](size_t i) -> int {
        wchar_t c = h[i];
        if (c >= L'0' && c <= L'9') return c - L'0';
        if (c >= L'a' && c <= L'f') return c - L'a' + 10;
        if (c >= L'A' && c <= L'F') return c - L'A' + 10;
        return -1;
    };
    int v[8];
    for (size_t i = 0; i < h.size(); i++) { v[i] = hx(i); if (v[i] < 0) return false; }
    int idx = 0;
    BYTE a = 255;
    if (h.size() == 8) { a = (BYTE)(v[0] * 16 + v[1]); idx = 2; }
    BYTE r = (BYTE)(v[idx] * 16 + v[idx + 1]);
    BYTE g = (BYTE)(v[idx + 2] * 16 + v[idx + 3]);
    BYTE b = (BYTE)(v[idx + 4] * 16 + v[idx + 5]);
    out = winrt::Windows::UI::Color{ a, r, g, b };
    return true;
}

static void LoadSettings() {
    auto sp = std::make_shared<Settings>();
    Settings& s = *sp;
    s.cornerRadius          = (double)std::max(0, Wh_GetIntSetting(L"cornerRadius"));
    s.removeBorders         = Wh_GetIntSetting(L"removeBorders") != 0;
    s.logTypes              = Wh_GetIntSetting(L"logElementTypes") != 0;
    s.limitToTaskView       = Wh_GetIntSetting(L"limitToTaskView") != 0;
    s.allowWithOtherStylers = Wh_GetIntSetting(L"allowWithOtherStylers") != 0;

    if (PCWSTR bg = Wh_GetStringSetting(L"background")) {
        std::wstring str = bg;
        Wh_FreeStringSetting(bg);
        if (!str.empty()) {
            s.haveBg = ParseHexColor(str, s.bgColor);
            if (!s.haveBg) LogF(L"Ignoring invalid background color '%s'", str.c_str());
        }
    }

    LoadStringList(L"targets", s.targets);
    LoadStringList(L"clearBackground", s.clearTargets);
    LoadStringList(L"hideElements", s.hideTargets);
    LoadStringList(L"moveDesktopsToTop", s.topTargets);

    g_fileLogEnabled = s.logTypes;
    std::shared_ptr<const Settings> fresh = std::move(sp);
    AcquireSRWLockExclusive(&g_settingsLock);
    g_settings.swap(fresh);  // the old snapshot is freed outside the lock
    ReleaseSRWLockExclusive(&g_settingsLock);
}

static bool MatchesList(const std::wstring& text, const std::vector<std::wstring>& list) {
    for (auto& t : list) {
        if (t.empty()) continue;
        auto it = std::search(
            text.begin(), text.end(), t.begin(), t.end(),
            [](wchar_t a, wchar_t b) { return towlower(a) == towlower(b); });
        if (it != text.end()) return true;
    }
    return false;
}

// ===================== Apply style to one element ======================

static void ApplyStyle(const winrt::Windows::Foundation::IInspectable& obj, const Settings& s) {
    try {
        double r = s.cornerRadius;
        xaml::CornerRadius cr{ r, r, r, r };
        xaml::Thickness zero{ 0, 0, 0, 0 };
        bool bg = s.haveBg;

        if (auto border = obj.try_as<xc::Border>()) {
            border.CornerRadius(cr);
            if (s.removeBorders) border.BorderThickness(zero);
            if (bg) border.Background(xm::SolidColorBrush(s.bgColor));
        } else if (auto ctrl = obj.try_as<xc::Control>()) {
            // GridViewItem / ListViewItem / buttons, etc.
            ctrl.CornerRadius(cr);
            if (s.removeBorders) ctrl.BorderThickness(zero);
            if (bg) ctrl.Background(xm::SolidColorBrush(s.bgColor));
        } else if (auto cp = obj.try_as<xc::ContentPresenter>()) {
            // ListViewItemPresenter / GridViewItemPresenter derive from
            // ContentPresenter and draw the resting + hover + selection
            // backplates from ONE CornerRadius — matching it here is what stops
            // the hover highlight showing a second, differently-rounded layer.
            cp.CornerRadius(cr);
            if (s.removeBorders) cp.BorderThickness(zero);
            if (bg) cp.Background(xm::SolidColorBrush(s.bgColor));
        } else if (auto grid = obj.try_as<xc::Grid>()) {
            grid.CornerRadius(cr);
            if (bg) grid.Background(xm::SolidColorBrush(s.bgColor));
        } else if (auto panel = obj.try_as<xc::Panel>()) {
            // Other panels have no CornerRadius; only a tint applies.
            if (bg) panel.Background(xm::SolidColorBrush(s.bgColor));
        }
    } catch (...) {
        // try_as / property set can throw during teardown; ignore.
    }
}

// Strip the background/backplate off an element so only its children show —
// used on the virtual-desktops bar to leave just the clean desktops.
static void ClearBackground(const winrt::Windows::Foundation::IInspectable& obj) {
    try {
        xm::Brush nullBrush{ nullptr };  // null brush = transparent / no fill
        xaml::Thickness zero{ 0, 0, 0, 0 };
        if (auto border = obj.try_as<xc::Border>()) {
            border.Background(nullBrush);
            border.BorderThickness(zero);
        } else if (auto ctrl = obj.try_as<xc::Control>()) {
            ctrl.Background(nullBrush);
            ctrl.BorderThickness(zero);
        } else if (auto cp = obj.try_as<xc::ContentPresenter>()) {
            cp.Background(nullBrush);
            cp.BorderThickness(zero);
        } else if (auto panel = obj.try_as<xc::Panel>()) {
            panel.Background(nullBrush);
        }
    } catch (...) {
    }
}

static void HideElement(const winrt::Windows::Foundation::IInspectable& obj) {
    try {
        if (auto ui = obj.try_as<xaml::UIElement>())
            ui.Visibility(xaml::Visibility::Collapsed);
    } catch (...) {
    }
}

static void MoveToTop(const winrt::Windows::Foundation::IInspectable& obj) {
    try {
        if (auto fe = obj.try_as<xaml::FrameworkElement>()) {
            fe.VerticalAlignment(xaml::VerticalAlignment::Top);
            xc::Grid::SetRow(fe, 0);
        }
    } catch (...) {
    }
}

// ===================== Task View scoping ===============================
// XAML diagnostics reports every element in Explorer (taskbar, File Explorer,
// Task View...). Track the handles that live under a Switcher element so that
// generic targets like "BackgroundBorder" only ever hit Task View / Alt+Tab.
// Parents are reported before their children, so one parent lookup suffices.

static std::unordered_set<InstanceHandle> g_scopeHandles;
static SRWLOCK g_scopeLock = SRWLOCK_INIT;

static bool EnterScope(InstanceHandle parent, InstanceHandle self, const std::wstring& type) {
    bool isSwitcher = type.rfind(kSwitcherNamespace, 0) == 0;
    AcquireSRWLockExclusive(&g_scopeLock);
    bool in = isSwitcher || (parent && g_scopeHandles.count(parent));
    if (in) g_scopeHandles.insert(self);
    ReleaseSRWLockExclusive(&g_scopeLock);
    return in;
}

static void LeaveScope(InstanceHandle self) {
    AcquireSRWLockExclusive(&g_scopeLock);
    g_scopeHandles.erase(self);
    ReleaseSRWLockExclusive(&g_scopeLock);
}

// ===================== Visual-tree watcher (COM) =======================
// Implements the TAP contract: IObjectWithSite (so XAML diagnostics can hand us
// the IXamlDiagnostics site) + IVisualTreeServiceCallback2 (element add/remove).

class VisualTreeWatcher;
static VisualTreeWatcher* g_watcher = nullptr;  // owned ref, guarded by g_watcherLock
static SRWLOCK g_watcherLock = SRWLOCK_INIT;

class VisualTreeWatcher : public IObjectWithSite, public IVisualTreeServiceCallback2 {
public:
    VisualTreeWatcher() : m_ref(1) {}
    virtual ~VisualTreeWatcher() = default;

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IObjectWithSite)) {
            *ppv = static_cast<IObjectWithSite*>(this);
        } else if (riid == __uuidof(IVisualTreeServiceCallback) ||
                   riid == __uuidof(IVisualTreeServiceCallback2)) {
            *ppv = static_cast<IVisualTreeServiceCallback2*>(this);
        } else {
            *ppv = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&m_ref); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = InterlockedDecrement(&m_ref);
        if (!r) delete this;
        return r;
    }

    // IObjectWithSite
    HRESULT STDMETHODCALLTYPE SetSite(IUnknown* site) override {
        if (m_vts) Unadvise();
        m_diag = nullptr;
        m_vts = nullptr;
        m_site = nullptr;
        if (!site) {
            LogF(L">>> SetSite(nullptr) — diagnostics disconnected.");
            return S_OK;
        }

        // InitializeXamlDiagnosticsEx LoadLibrary'd this DLL; drop that extra
        // reference so Windhawk can unload the mod when it is disabled.
        HMODULE self = nullptr;
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                   GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCWSTR>(&g_watcher), &self))
            FreeLibrary(self);

        m_site.copy_from(site);
        HRESULT h1 = site->QueryInterface(__uuidof(IXamlDiagnostics), m_diag.put_void());
        HRESULT h2 = site->QueryInterface(__uuidof(IVisualTreeService3), m_vts.put_void());
        LogF(L">>> SetSite: IXamlDiagnostics=0x%08X IVisualTreeService3=0x%08X",
             (unsigned)h1, (unsigned)h2);
        if (!m_vts) return S_OK;

        AcquireSRWLockExclusive(&g_watcherLock);
        VisualTreeWatcher* prev = g_watcher;
        g_watcher = this;
        AddRef();
        ReleaseSRWLockExclusive(&g_watcherLock);
        if (prev && prev != this) { prev->Unadvise(); prev->Release(); }
        else if (prev) prev->Release();

        // Advising from the calling thread can hang in Advising::RunOnUIThread
        // (same workaround as the official stylers): do it from a new thread.
        AddRef();
        HANDLE t = CreateThread(nullptr, 0, [](LPVOID p) WINAPI -> DWORD {
            auto* w = static_cast<VisualTreeWatcher*>(p);
            if (!g_unloading && w->m_vts) {
                HRESULT hr = w->m_vts->AdviseVisualTreeChange(
                    static_cast<IVisualTreeServiceCallback2*>(w));
                LogF(L">>> AdviseVisualTreeChange hr=0x%08X", (unsigned)hr);
                if (SUCCEEDED(hr)) w->m_advised = true;
            }
            w->Release();
            return 0;
        }, this, 0, nullptr);
        if (t) CloseHandle(t); else Release();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetSite(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (m_site) return m_site->QueryInterface(riid, ppv);
        *ppv = nullptr;
        return E_FAIL;
    }

    void Unadvise() {
        if (m_advised.exchange(false) && m_vts) {
            HRESULT hr = m_vts->UnadviseVisualTreeChange(
                static_cast<IVisualTreeServiceCallback2*>(this));
            LogF(L">>> UnadviseVisualTreeChange hr=0x%08X", (unsigned)hr);
        }
    }

    // IVisualTreeServiceCallback / 2
    HRESULT STDMETHODCALLTYPE OnVisualTreeChange(ParentChildRelation relation,
                                                 VisualElement element,
                                                 VisualMutationType mutationType) override {
        if (g_unloading) return S_OK;
        if (mutationType == Remove) {
            LeaveScope(element.Handle);
            return S_OK;
        }
        if (mutationType != Add || !element.Type) return S_OK;

        auto snapshot = GetSettings();
        const Settings& s = *snapshot;
        // Fast path: nothing configured and not logging → ignore immediately.
        if (!s.logTypes && !s.AnyRule()) return S_OK;

        std::wstring type = element.Type;
        bool inScope = EnterScope(relation.Parent, element.Handle, type);
        if (s.limitToTaskView && !inScope) return S_OK;

        std::wstring name = element.Name ? element.Name : L"";
        if (s.logTypes)
            LogF(L"XAML + %s  name=%s", type.c_str(), name.c_str());

        // Match against both the type name and the element's x:Name.
        auto hit = [&](const std::vector<std::wstring>& list) {
            return MatchesList(type, list) || (!name.empty() && MatchesList(name, list));
        };
        bool doRound = hit(s.targets);
        bool doClear = hit(s.clearTargets);
        bool doHide  = hit(s.hideTargets);
        bool doTop   = hit(s.topTargets);

        if (m_diag && (doRound || doClear || doHide || doTop)) {
            IInspectable* raw = nullptr;
            if (SUCCEEDED(m_diag->GetIInspectableFromHandle(element.Handle, &raw)) && raw) {
                winrt::Windows::Foundation::IInspectable obj{ nullptr };
                winrt::attach_abi(obj, raw);  // take ownership of the +1 ref
                if (doRound) ApplyStyle(obj, s);
                if (doClear) ClearBackground(obj);
                if (doHide)  HideElement(obj);
                if (doTop)   MoveToTop(obj);
            }
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnElementStateChanged(InstanceHandle, VisualElementState,
                                                    LPCWSTR) override {
        return S_OK;
    }

private:
    LONG m_ref;
    std::atomic<bool>                    m_advised{false};
    winrt::com_ptr<IXamlDiagnostics>     m_diag;
    winrt::com_ptr<IVisualTreeService3>  m_vts;
    winrt::com_ptr<IUnknown>             m_site;
};

// ===================== Class factory + DLL exports =====================
// InitializeXamlDiagnosticsEx LoadLibrary's this DLL and calls its exported
// DllGetClassObject to create the TAP — no COM registration is needed. The
// explicit dllexport is required: lld leaves Dll* entry points out of
// --export-all-symbols.

class TAPFactory : public IClassFactory {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IClassFactory)) {
            *ppv = static_cast<IClassFactory*>(this);
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }

    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        auto* w = new (std::nothrow) VisualTreeWatcher();
        if (!w) return E_OUTOFMEMORY;
        HRESULT hr = w->QueryInterface(riid, ppv);
        w->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL) override { return S_OK; }
};

static TAPFactory g_factory;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdll-attribute-on-redeclaration"
extern "C" __declspec(dllexport) HRESULT STDAPICALLTYPE
DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if (rclsid == CLSID_WindhawkTAP) return g_factory.QueryInterface(riid, ppv);
    *ppv = nullptr;
    return CLASS_E_CLASSNOTAVAILABLE;
}
extern "C" __declspec(dllexport) HRESULT STDAPICALLTYPE DllCanUnloadNow() { return S_FALSE; }
#pragma clang diagnostic pop

// ===================== Other XAML styler detection =====================
// Explorer supports a single XAML Diagnostics consumer. If one of the official
// stylers is loaded in this process we'd steal (or be denied) its connection.

static std::wstring FindOtherXamlStyler() {
    static const wchar_t* kPrefixes[] = {
        L"windows-11-taskbar-styler_",
        L"windows-11-file-explorer-styler_",
    };
    HMODULE mods[1024];
    DWORD needed = 0;
    if (!K32EnumProcessModules(GetCurrentProcess(), mods, sizeof(mods), &needed))
        return L"";
    DWORD count = std::min<DWORD>(needed / sizeof(HMODULE), ARRAYSIZE(mods));
    for (DWORD i = 0; i < count; i++) {
        wchar_t path[MAX_PATH];
        if (!GetModuleFileNameW(mods[i], path, MAX_PATH)) continue;
        const wchar_t* file = wcsrchr(path, L'\\');
        file = file ? file + 1 : path;
        for (auto* p : kPrefixes)
            if (_wcsnicmp(file, p, wcslen(p)) == 0) return file;
    }
    return L"";
}

// ===================== Inject the TAP into this process ================

using InitXamlDiagFn = HRESULT(WINAPI*)(LPCWSTR, DWORD, LPCWSTR, LPCWSTR, CLSID, LPCWSTR);

static std::atomic<bool> g_injected{false};
static std::atomic<bool> g_injecting{false};

static void InjectTAP() {
    if (g_unloading || g_injected || g_injecting.exchange(true)) return;

    bool allowOthers = GetSettings()->allowWithOtherStylers;

    if (!allowOthers) {
        std::wstring other = FindOtherXamlStyler();
        if (!other.empty()) {
            LogF(L"Standing down: %s is already the XAML Diagnostics consumer in this "
                 L"process. Style Task View through it, or enable 'Attach even if "
                 L"another XAML styler is running'.", other.c_str());
            g_injected = true;  // don't retry on every window
            g_injecting = false;
            return;
        }
    }

    HMODULE self = nullptr;
    wchar_t path[MAX_PATH] = {};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&InjectTAP), &self) ||
        !GetModuleFileNameW(self, path, MAX_PATH)) {
        g_injecting = false;
        return;
    }

    HMODULE wux = LoadLibraryExW(L"Windows.UI.Xaml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto pInit = wux ? (InitXamlDiagFn)GetProcAddress(wux, "InitializeXamlDiagnosticsEx") : nullptr;
    if (!pInit) {
        LogF(L"InitializeXamlDiagnosticsEx unavailable");
        g_injecting = false;
        return;
    }

    // The endpoint must name an existing XAML core; there is no API to list
    // them, so probe VisualDiagConnectionN until one isn't ERROR_NOT_FOUND.
    HRESULT hr = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    int i = 0;
    for (; i < 10000 && hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND); i++) {
        wchar_t endpoint[64];
        swprintf(endpoint, ARRAYSIZE(endpoint), L"VisualDiagConnection%d", i + 1);
        hr = pInit(endpoint, GetCurrentProcessId(), L"", path, CLSID_WindhawkTAP, nullptr);
    }
    LogF(L"InitializeXamlDiagnosticsEx hr=0x%08X (endpoint #%d)", (unsigned)hr, i);
    if (SUCCEEDED(hr)) g_injected = true;
    g_injecting = false;
}

// Task View is hosted in an XamlExplorerHostIslandWindow; by the time one is
// created the XAML core exists and the endpoint can be found.
static bool IsXamlHostClass(LPCWSTR cls) {
    return ((ULONG_PTR)cls & ~(ULONG_PTR)0xFFFF) != 0 &&
           _wcsicmp(cls, L"XamlExplorerHostIslandWindow") == 0;
}

using CreateWindowExW_t = decltype(&CreateWindowExW);
static CreateWindowExW_t CreateWindowExW_Original;
static HWND WINAPI CreateWindowExW_Hook(DWORD exStyle, LPCWSTR cls, LPCWSTR name, DWORD style,
                                        int x, int y, int w, int h, HWND parent, HMENU menu,
                                        HINSTANCE inst, LPVOID param) {
    HWND hwnd = CreateWindowExW_Original(exStyle, cls, name, style, x, y, w, h,
                                         parent, menu, inst, param);
    if (hwnd && !g_injected && IsXamlHostClass(cls)) InjectTAP();
    return hwnd;
}

using CreateWindowInBand_t = HWND(WINAPI*)(DWORD, LPCWSTR, LPCWSTR, DWORD, int, int, int, int,
                                           HWND, HMENU, HINSTANCE, LPVOID, DWORD);
static CreateWindowInBand_t CreateWindowInBand_Original;
static HWND WINAPI CreateWindowInBand_Hook(DWORD exStyle, LPCWSTR cls, LPCWSTR name, DWORD style,
                                           int x, int y, int w, int h, HWND parent, HMENU menu,
                                           HINSTANCE inst, LPVOID param, DWORD band) {
    HWND hwnd = CreateWindowInBand_Original(exStyle, cls, name, style, x, y, w, h,
                                            parent, menu, inst, param, band);
    if (hwnd && !g_injected && IsXamlHostClass(cls)) InjectTAP();
    return hwnd;
}

// Mod enabled while Explorer is already running: inject on the thread that
// owns an existing XAML host window.
static void InjectViaExistingHostWindow() {
    HWND host = FindWindowW(L"XamlExplorerHostIslandWindow", nullptr);
    if (!host) return;
    DWORD tid = GetWindowThreadProcessId(host, nullptr);
    if (!tid) return;
    if (tid == GetCurrentThreadId()) { InjectTAP(); return; }

    static const UINT msg = RegisterWindowMessageW(L"Windhawk_RunFromWindowThread_" WH_MOD_ID);
    HHOOK hook = SetWindowsHookExW(WH_CALLWNDPROC, [](int code, WPARAM wp, LPARAM lp) CALLBACK -> LRESULT {
        if (code == HC_ACTION && ((const CWPSTRUCT*)lp)->message == msg) InjectTAP();
        return CallNextHookEx(nullptr, code, wp, lp);
    }, nullptr, tid);
    if (!hook) return;
    DWORD_PTR result;
    SendMessageTimeoutW(host, msg, 0, 0, SMTO_NORMAL, 5000, &result);
    UnhookWindowsHookEx(hook);
}

// ============================ Mod lifecycle ============================

BOOL Wh_ModInit() {
    wchar_t tmp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tmp);
    g_logPath = std::wstring(tmp) + L"taskview-styler.log";
    DeleteFileW(g_logPath.c_str());

    LoadSettings();
    LogF(L"=== Task View Styler 4.6.0 init (pid %u) ===", (unsigned)GetCurrentProcessId());

    Wh_SetFunctionHook((void*)CreateWindowExW, (void*)CreateWindowExW_Hook,
                       (void**)&CreateWindowExW_Original);
    if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
        if (void* p = (void*)GetProcAddress(user32, "CreateWindowInBand"))
            Wh_SetFunctionHook(p, (void*)CreateWindowInBand_Hook,
                               (void**)&CreateWindowInBand_Original);
    }
    return TRUE;
}

void Wh_ModAfterInit() {
    InjectViaExistingHostWindow();
}

void Wh_ModSettingsChanged() {
    LoadSettings();
    // New rules apply to elements created from now on (re-open Task View).
    if (!g_injected) InjectViaExistingHostWindow();
}

void Wh_ModUninit() {
    Wh_Log(L"Task View Styler uninit");
    g_unloading = true;

    AcquireSRWLockExclusive(&g_watcherLock);
    VisualTreeWatcher* w = g_watcher;
    g_watcher = nullptr;
    ReleaseSRWLockExclusive(&g_watcherLock);
    if (w) { w->Unadvise(); w->Release(); }

    AcquireSRWLockExclusive(&g_scopeLock);
    g_scopeHandles.clear();
    ReleaseSRWLockExclusive(&g_scopeLock);
}
