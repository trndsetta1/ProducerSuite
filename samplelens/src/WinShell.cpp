#include "WinShell.h"

#if defined (_WIN32)
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
 #define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <ole2.h>
#include <shlobj.h>
#include <exdisp.h>
#include <shlguid.h>
#include <shobjidl.h>
#include <servprov.h>

namespace winshell
{
namespace
{
    template <class T> struct Com
    {
        T* p = nullptr;
        Com() = default;
        Com (const Com&) = delete;
        Com& operator= (const Com&) = delete;
        ~Com() { if (p != nullptr) p->Release(); }
        T** operator&() { return &p; }
        T* operator->() const { return p; }
        explicit operator bool() const { return p != nullptr; }
    };

    HHOOK gHook = nullptr;
    Callbacks gCb;
    bool gSwallowing = false;
    const ULONG_PTR kMarker = 0x534C4E53;   // marks the Space presses we inject ourselves

    bool classIs (HWND h, const char* name)
    {
        char c[128] {};
        if (h == nullptr || GetClassNameA (h, c, (int) sizeof (c)) == 0) return false;
        return lstrcmpiA (c, name) == 0;
    }

    bool modifierDown()
    {
        for (int vk : { VK_CONTROL, VK_MENU, VK_LWIN, VK_RWIN, VK_SHIFT })
            if (GetAsyncKeyState (vk) & 0x8000) return true;
        return false;
    }

    LRESULT CALLBACK hookProc (int code, WPARAM wp, LPARAM lp)
    {
        if (code == HC_ACTION)
        {
            const auto* k = reinterpret_cast<const KBDLLHOOKSTRUCT*> (lp);
            if (k->dwExtraInfo != kMarker)
            {
                const bool down = wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN;
                const bool up = wp == WM_KEYUP || wp == WM_SYSKEYUP;
                if (k->vkCode == VK_SPACE)
                {
                    if (down)
                    {
                        if (gSwallowing) return 1;      // auto-repeat while held
                        if ((! gCb.enabled || gCb.enabled()) && ! modifierDown() && explorerHasFocus())
                        {
                            gSwallowing = true;
                            if (gCb.onSpace) gCb.onSpace();
                            return 1;
                        }
                    }
                    else if (up && gSwallowing)
                    {
                        gSwallowing = false;
                        return 1;
                    }
                }
                else if (k->vkCode == VK_ESCAPE && down && gCb.previewVisible && gCb.previewVisible() && explorerHasFocus())
                {
                    if (gCb.onEscape) gCb.onEscape();
                }
            }
        }
        return CallNextHookEx (gHook, code, wp, lp);
    }

    std::wstring itemPath (IShellItem* it)
    {
        if (it == nullptr) return {};
        PWSTR s = nullptr;
        if (FAILED (it->GetDisplayName (SIGDN_FILESYSPATH, &s)) || s == nullptr) return {};
        std::wstring r (s);
        CoTaskMemFree (s);
        return r;
    }

    std::wstring pathFromBrowser (IShellBrowser* sb)
    {
        Com<IShellView> sv;
        if (FAILED (sb->QueryActiveShellView (&sv)) || ! sv) return {};
        Com<IFolderView2> fv;
        if (FAILED (sv->QueryInterface (IID_PPV_ARGS (&fv))) || ! fv) return {};
        // the focused item, if it is selected (that's the one the user is "on")
        int focus = -1;
        if (SUCCEEDED (fv->GetFocusedItem (&focus)) && focus >= 0)
        {
            PITEMID_CHILD pidl = nullptr;
            if (SUCCEEDED (fv->Item (focus, &pidl)) && pidl != nullptr)
            {
                DWORD st = 0;
                const bool selected = SUCCEEDED (fv->GetSelectionState (pidl, &st)) && (st & SVSI_SELECT) != 0;
                CoTaskMemFree (pidl);
                if (selected)
                {
                    Com<IShellItem> it;
                    if (SUCCEEDED (fv->GetItem (focus, IID_PPV_ARGS (&it))) && it)
                    {
                        auto r = itemPath (it.p);
                        if (! r.empty()) return r;
                    }
                }
            }
        }
        Com<IShellItemArray> sel;
        if (SUCCEEDED (fv->GetSelection (FALSE, &sel)) && sel)
        {
            DWORD n = 0;
            if (SUCCEEDED (sel->GetCount (&n)) && n > 0)
            {
                Com<IShellItem> it;
                if (SUCCEEDED (sel->GetItemAt (0, &it)) && it) return itemPath (it.p);
            }
        }
        return {};
    }
}

void initCom() { CoInitializeEx (nullptr, COINIT_APARTMENTTHREADED); }

bool installHook (Callbacks cb)
{
    gCb = std::move (cb);
    if (gHook == nullptr) gHook = SetWindowsHookExW (WH_KEYBOARD_LL, hookProc, GetModuleHandleW (nullptr), 0);
    return gHook != nullptr;
}

void removeHook()
{
    if (gHook != nullptr) UnhookWindowsHookEx (gHook);
    gHook = nullptr;
    gCb = {};
}

bool explorerHasFocus()
{
    HWND fg = GetForegroundWindow();
    if (fg == nullptr) return false;
    const bool explorer = classIs (fg, "CabinetWClass") || classIs (fg, "ExploreWClass");
    const bool desktop = classIs (fg, "Progman") || classIs (fg, "WorkerW");
    if (! explorer && ! desktop) return false;
    GUITHREADINFO gti {};
    gti.cbSize = sizeof (gti);
    if (! GetGUIThreadInfo (GetWindowThreadProcessId (fg, nullptr), &gti)) return false;
    if (gti.flags & (GUI_CARETBLINKING | GUI_INMENUMODE | GUI_POPUPMENUMODE | GUI_INMOVESIZE)) return false;   // renaming, typing, menus
    HWND f = gti.hwndFocus;
    if (classIs (f, "SysListView32")) return true;                                  // desktop / classic list view
    if (classIs (f, "DirectUIHWND")) return classIs (GetParent (f), "SHELLDLL_DefView");   // the items view, not the ribbon
    return false;
}

std::wstring selectedFile()
{
    HWND fg = GetForegroundWindow();
    if (fg == nullptr) return {};
    const bool desktop = classIs (fg, "Progman") || classIs (fg, "WorkerW");
    Com<IShellWindows> sw;
    if (FAILED (CoCreateInstance (CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_PPV_ARGS (&sw))) || ! sw) return {};

    if (desktop)
    {
        VARIANT loc; VariantInit (&loc); loc.vt = VT_I4; loc.lVal = CSIDL_DESKTOP;
        VARIANT root; VariantInit (&root);
        long hwnd = 0;
        Com<IDispatch> disp;
        if (sw->FindWindowSW (&loc, &root, SWC_DESKTOP, &hwnd, SWFO_NEEDDISPATCH, &disp) == S_OK && disp)
        {
            Com<IServiceProvider> sp;
            if (SUCCEEDED (disp->QueryInterface (IID_PPV_ARGS (&sp))) && sp)
            {
                Com<IShellBrowser> sb;
                if (SUCCEEDED (sp->QueryService (SID_STopLevelBrowser, IID_PPV_ARGS (&sb))) && sb) return pathFromBrowser (sb.p);
            }
        }
        return {};
    }

    // Windows 11 tabs: the visible tab is the first ShellTabWindowClass child
    HWND activeTab = FindWindowExW (fg, nullptr, L"ShellTabWindowClass", nullptr);
    long count = 0;
    if (FAILED (sw->get_Count (&count))) return {};
    for (long i = 0; i < count; ++i)
    {
        VARIANT v; VariantInit (&v); v.vt = VT_I4; v.lVal = i;
        Com<IDispatch> disp;
        if (FAILED (sw->Item (v, &disp)) || ! disp) continue;
        Com<IWebBrowserApp> app;
        if (FAILED (disp->QueryInterface (IID_PPV_ARGS (&app))) || ! app) continue;
        SHANDLE_PTR h = 0;
        if (FAILED (app->get_HWND (&h)) || reinterpret_cast<HWND> (h) != fg) continue;
        Com<IServiceProvider> sp;
        if (FAILED (app->QueryInterface (IID_PPV_ARGS (&sp))) || ! sp) continue;
        Com<IShellBrowser> sb;
        if (FAILED (sp->QueryService (SID_STopLevelBrowser, IID_PPV_ARGS (&sb))) || ! sb) continue;
        if (activeTab != nullptr)
        {
            HWND tab = nullptr;
            if (SUCCEEDED (sb->GetWindow (&tab)) && tab != nullptr && tab != activeTab && tab != fg) continue;   // a background tab
        }
        auto r = pathFromBrowser (sb.p);
        if (! r.empty()) return r;
    }
    return {};
}

void resendSpace()
{
    INPUT in[2] {};
    in[0].type = INPUT_KEYBOARD;
    in[0].ki.wVk = VK_SPACE;
    in[0].ki.dwExtraInfo = kMarker;
    in[1] = in[0];
    in[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput (2, in, sizeof (INPUT));
}

void showNoActivate (void* w, bool topmost)
{
    auto h = static_cast<HWND> (w);
    if (h == nullptr) return;
    ShowWindow (h, SW_SHOWNOACTIVATE);
    SetWindowPos (h, topmost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void bringToFront (void* w)
{
    auto h = static_cast<HWND> (w);
    if (h == nullptr) return;
    if (IsIconic (h)) ShowWindow (h, SW_RESTORE);
    SetForegroundWindow (h);
}

static const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

bool getRunAtLogin (const std::wstring& name)
{
    DWORD size = 0;
    return RegGetValueW (HKEY_CURRENT_USER, kRunKey, name.c_str(), RRF_RT_REG_SZ, nullptr, nullptr, &size) == ERROR_SUCCESS;
}

void setRunAtLogin (const std::wstring& name, const std::wstring& command, bool enable)
{
    if (enable)
        RegSetKeyValueW (HKEY_CURRENT_USER, kRunKey, name.c_str(), REG_SZ, command.c_str(), (DWORD) ((command.size() + 1) * sizeof (wchar_t)));
    else
        RegDeleteKeyValueW (HKEY_CURRENT_USER, kRunKey, name.c_str());
}
} // namespace winshell

#else   // not Windows: the feature does not exist
namespace winshell
{
void initCom() {}
bool installHook (Callbacks) { return false; }
void removeHook() {}
bool explorerHasFocus() { return false; }
std::wstring selectedFile() { return {}; }
void resendSpace() {}
void showNoActivate (void*, bool) {}
bool getRunAtLogin (const std::wstring&) { return false; }
void setRunAtLogin (const std::wstring&, const std::wstring&, bool) {}
void bringToFront (void*) {}
}
#endif
