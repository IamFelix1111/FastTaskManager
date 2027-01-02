// SPDX-FileCopyrightText: 2026 IamFelix1111
// SPDX-License-Identifier: LGPL-3.0-or-later
// main.cpp - entry point, frame window, tab strip, footer, worker thread.
#include "performance.h"
#include <psapi.h>
#include "resource.h"
#include "strings.h"
#include "util.h"

std::vector<ServiceInfo> EnumerateServices();     // services.cpp; runs on the worker thread

namespace {

constexpr wchar_t kWindowClass[] = L"FastTaskManager.MainWindow";
constexpr wchar_t kTabsClass[] = L"FastTaskManager.Tabs";
constexpr wchar_t kSingleInstance[] = L"Local\\FastTaskManager.SingleInstance";
constexpr wchar_t kSettingsKey[] = L"Software\\FastTaskManager";
constexpr int kTabStripHeight = 32;
constexpr int kFooterHeight = 30;
constexpr int kDefaultWidth = 980;
constexpr int kDefaultHeight = 660;
constexpr COLORREF kAccent = RGB(0, 120, 215);

struct TabStripState {
    int hover = -1;
    bool tracking = false;
    HDC mem = nullptr;                  // back buffer kept across paints
    HBITMAP bitmap = nullptr;
    HBITMAP oldBitmap = nullptr;        // whatever the DC had before our bitmap
    int width = 0, height = 0;
};
TabStripState g_tabs;

int UpdateIntervalMs(int speed) {
    switch (speed) {
    case 1: return 2000;      // low
    case 3: return 500;       // high
    default: return 1000;     // normal
    }
}

Str TabTitle(int index) { return static_cast<Str>(int(Str::TabProcesses) + index); }

void MeasureTabs(HDC dc, RECT* rects) {
    App& app = App::Get();
    const HGDIOBJ old = SelectObject(dc, app.font ? app.font : GetStockObject(DEFAULT_GUI_FONT));
    int x = app.Scale(10);
    for (int i = 0; i < int(Tab::Count); ++i) {
        const PCWSTR text = Tr(TabTitle(i));
        SIZE size{};
        GetTextExtentPoint32W(dc, text, lstrlenW(text), &size);
        const int width = size.cx + app.Scale(26);
        rects[i] = RECT{ x, 0, x + width, app.Scale(kTabStripHeight) };
        x += width;
    }
    SelectObject(dc, old);
}

int HitTestTab(HWND hwnd, int x) {
    RECT rects[int(Tab::Count)];
    HDC dc = GetDC(hwnd);
    MeasureTabs(dc, rects);
    ReleaseDC(hwnd, dc);
    for (int i = 0; i < int(Tab::Count); ++i) if (x >= rects[i].left && x < rects[i].right) return i;
    return -1;
}

// The strip content, drawn onto any DC.  Used by the double-buffered paint below and by WM_PRINT.
void PaintStripContent(HDC dc, const RECT& rc) {
    FillRect(dc, &rc, GetSysColorBrush(COLOR_BTNFACE));

    App& app = App::Get();
    const HGDIOBJ oldFont = SelectObject(dc, app.font ? app.font : GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(dc, TRANSPARENT);
    RECT rects[int(Tab::Count)];
    MeasureTabs(dc, rects);
    for (int i = 0; i < int(Tab::Count); ++i) {
        const bool selected = i == int(app.tab);
        if (selected || i == g_tabs.hover) {
            HBRUSH brush = CreateSolidBrush(selected ? RGB(229, 229, 229) : RGB(238, 238, 238));
            FillRect(dc, &rects[i], brush);
            DeleteObject(brush);
        }
        SetTextColor(dc, selected || i == g_tabs.hover ? GetSysColor(COLOR_WINDOWTEXT) : RGB(50, 50, 50));
        RECT text = rects[i];
        DrawTextW(dc, Tr(TabTitle(i)), -1, &text, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        if (selected) {
            RECT line{ rects[i].left + app.Scale(10), rc.bottom - app.Scale(3), rects[i].right - app.Scale(10), rc.bottom };
            HBRUSH brush = CreateSolidBrush(kAccent);
            FillRect(dc, &line, brush);
            DeleteObject(brush);
        }
    }
    SelectObject(dc, oldFont);
}

void PaintTabStrip(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const int width = (std::max)(1L, rc.right), height = (std::max)(1L, rc.bottom);

    // The back buffer lives as long as the window: a paint never depends on a fresh
    // CreateCompatibleBitmap succeeding, so the strip cannot come out blank.
    if (!g_tabs.mem) {
        g_tabs.mem = CreateCompatibleDC(dc);
        g_tabs.bitmap = CreateCompatibleBitmap(dc, width, height);
        g_tabs.oldBitmap = g_tabs.bitmap ? static_cast<HBITMAP>(SelectObject(g_tabs.mem, g_tabs.bitmap)) : nullptr;
        g_tabs.width = width;
        g_tabs.height = height;
    } else if (g_tabs.width != width || g_tabs.height != height) {
        SelectObject(g_tabs.mem, g_tabs.oldBitmap);
        DeleteObject(g_tabs.bitmap);
        g_tabs.bitmap = CreateCompatibleBitmap(dc, width, height);
        g_tabs.oldBitmap = g_tabs.bitmap ? static_cast<HBITMAP>(SelectObject(g_tabs.mem, g_tabs.bitmap)) : nullptr;
        g_tabs.width = width;
        g_tabs.height = height;
    }

    if (g_tabs.bitmap) {
        PaintStripContent(g_tabs.mem, rc);
        BitBlt(dc, 0, 0, rc.right, rc.bottom, g_tabs.mem, 0, 0, SRCCOPY);
    } else {
        PaintStripContent(dc, rc);      // fallback: straight to the window, still complete
    }
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK TabStripProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT:
        PaintTabStrip(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PRINTCLIENT: {                    // PrintWindow captures the strip through this path
        RECT rc{};
        GetClientRect(hwnd, &rc);
        PaintStripContent(reinterpret_cast<HDC>(wp), rc);
        return 0;
    }
    case WM_NCDESTROY:
        if (g_tabs.mem) {
            SelectObject(g_tabs.mem, g_tabs.oldBitmap);
            DeleteObject(g_tabs.bitmap);
            DeleteDC(g_tabs.mem);
            g_tabs.mem = nullptr;
            g_tabs.bitmap = nullptr;
            g_tabs.oldBitmap = nullptr;
        }
        return 0;
    case WM_MOUSEMOVE:
    case WM_LBUTTONUP: {
        const int index = HitTestTab(hwnd, GET_X_LPARAM(lp));
        if (msg == WM_LBUTTONUP) {
            if (index >= 0) App::Get().ShowTab(static_cast<Tab>(index));
            return 0;
        }
        if (index != g_tabs.hover) {
            g_tabs.hover = index;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        if (!g_tabs.tracking) {
            TRACKMOUSEEVENT track{ sizeof(track), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&track);
            g_tabs.tracking = true;
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        g_tabs.hover = -1;
        g_tabs.tracking = false;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

LRESULT CALLBACK MainProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    App* app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        if (app) app->hwnd = hwnd;      // messages arrive while CreateWindowEx is still running
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    return app ? app->HandleMessage(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

// The Processes list needs a few things the control does not do by itself:
// skipping the group header rows with the keyboard and swallowing clicks on them.
LRESULT CALLBACK ProcListSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    App& app = App::Get();
    switch (msg) {
    case WM_KEYDOWN:
        if (app.OnProcKeyDown(wp)) return 0;
        break;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        if (app.OnProcMouseButton(msg, lp)) return 0;
        break;
    case WM_CONTEXTMENU:
        app.ShowProcContextMenu();
        return 0;
    case WM_NCDESTROY:
        RemoveWindowSubclass(hwnd, ProcListSubclassProc, 1);
        break;
    default:
        break;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

// The other two lists only need their context menu.
LRESULT CALLBACK ListMenuSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (msg == WM_CONTEXTMENU) {
        App& app = App::Get();
        if (id == 2) app.ShowDetailContextMenu(); else app.ShowServiceContextMenu();
        return 0;
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, ListMenuSubclassProc, id);
    return DefSubclassProc(hwnd, msg, wp, lp);
}

bool IsElevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION elevation{};
    DWORD cb = 0;
    const BOOL ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &cb);
    CloseHandle(token);
    return ok && elevation.TokenIsElevated;
}

void LoadSettings(App& app) {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kSettingsKey, 0, KEY_READ, &key) != ERROR_SUCCESS) return;
    auto read = [&](PCWSTR name, DWORD fallback) -> DWORD {
        DWORD value = 0, cb = sizeof(value), type = 0;
        if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE*>(&value), &cb) == ERROR_SUCCESS && type == REG_DWORD) return value;
        return fallback;
    };
    app.alwaysOnTop = read(L"AlwaysOnTop", 0) != 0;
    app.minimizeOnUse = read(L"MinimizeOnUse", 1) != 0;
    const int speed = int(read(L"UpdateSpeed", 2));
    app.updateSpeed = speed >= 0 && speed <= 3 ? speed : 2;
    app.procSortCol = int(read(L"ProcSortCol", 0));
    app.procSortAsc = read(L"ProcSortAsc", 1) != 0;
    app.detailSortCol = int(read(L"DetailSortCol", 0));
    app.detailSortAsc = read(L"DetailSortAsc", 1) != 0;
    app.startTab = int(read(L"Tab", 0));
    app.cpuPerCore = read(L"CpuPerCore", 0) != 0;
    app.startMaximized = read(L"Maximized", 0) != 0;

    RECT rc{};
    rc.left = LONG(read(L"X", 0x7FFFFFFF));
    rc.top = LONG(read(L"Y", 0x7FFFFFFF));
    rc.right = rc.left + LONG(read(L"W", 0));
    rc.bottom = rc.top + LONG(read(L"H", 0));
    app.startRectValid = rc.left != 0x7FFFFFFF && rc.right - rc.left >= 300 && rc.bottom - rc.top >= 200
                         && MonitorFromRect(&rc, MONITOR_DEFAULTTONULL) != nullptr;
    app.startRect = rc;
    RegCloseKey(key);
}

void SaveSettings(const App& app) {
    HKEY key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kSettingsKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS) return;
    auto write = [&](PCWSTR name, DWORD value) { RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value)); };
    write(L"AlwaysOnTop", app.alwaysOnTop);
    write(L"MinimizeOnUse", app.minimizeOnUse);
    write(L"UpdateSpeed", DWORD(app.updateSpeed.load()));
    write(L"ProcSortCol", DWORD(app.procSortCol));
    write(L"ProcSortAsc", app.procSortAsc);
    write(L"DetailSortCol", DWORD(app.detailSortCol));
    write(L"DetailSortAsc", app.detailSortAsc);
    write(L"Tab", DWORD(app.tab));
    write(L"CpuPerCore", app.cpuPerCore);
    const bool maximized = !IsIconic(app.hwnd) && (GetWindowLongW(app.hwnd, GWL_STYLE) & WS_MAXIMIZE) != 0;
    write(L"Maximized", maximized);
    if (!IsIconic(app.hwnd) && !maximized) {
        WINDOWPLACEMENT placement{ sizeof(placement) };
        if (GetWindowPlacement(app.hwnd, &placement)) {
            write(L"X", DWORD(placement.rcNormalPosition.left));
            write(L"Y", DWORD(placement.rcNormalPosition.top));
            write(L"W", DWORD(placement.rcNormalPosition.right - placement.rcNormalPosition.left));
            write(L"H", DWORD(placement.rcNormalPosition.bottom - placement.rcNormalPosition.top));
        }
    }
    RegCloseKey(key);
}

void AddColumn(HWND list, int column, PCWSTR text, int width, bool rightAligned, UINT dpi) {
    LVCOLUMNW col{};
    col.mask = LVCF_FMT | LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
    col.fmt = rightAligned ? LVCFMT_RIGHT : LVCFMT_LEFT;
    col.cx = MulDiv(width, int(dpi), 96);
    col.pszText = const_cast<PWSTR>(text);
    col.iSubItem = column;
    ListView_InsertColumn(list, column, &col);
}

HWND CreateList(HWND parent, HINSTANCE inst) {
    // LVS_OWNERDATA: the control never stores items; it asks for the text of the rows it paints.
    const HWND list = CreateWindowExW(0, WC_LISTVIEWW, nullptr,
                                      WS_CHILD | WS_CLIPSIBLINGS | LVS_REPORT | LVS_OWNERDATA | LVS_SHOWSELALWAYS,
                                      0, 0, 10, 10, parent, reinterpret_cast<HMENU>(IDC_LIST), inst, nullptr);
    ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    ListView_SetBkColor(list, GetSysColor(COLOR_WINDOW));
    ListView_SetTextBkColor(list, GetSysColor(COLOR_WINDOW));
    return list;
}

std::wstring Hex(LONG value);        // defined next to App::Trace

} // namespace

App& App::Get() {
    static App app;
    return app;
}

DWORD App::MillisSinceStart() const {
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    const ULONGLONG nowValue = (ULONGLONG(now.dwHighDateTime) << 32) | now.dwLowDateTime;
    return DWORD((nowValue - processStartFileTime_) / 10000);
}

int App::TabHitTest(int x) const {
    return hwndTabs ? HitTestTab(hwndTabs, x) : -1;
}

// ---- small helpers shared by the tabs ---------------------------------------

const ProcRow* App::Proc(int index) const {
    if (!snap || index < 0 || index >= int(snap->procs.size())) return nullptr;
    return &snap->procs[index];
}

const PathMeta* App::MetaFor(const ProcRow& p) const {
    const auto it = pathMeta.find(MetaKeyFor(p));
    return it == pathMeta.end() ? nullptr : &it->second;
}

const KeyMeta* App::KeyMetaFor(const ProcKey& key) const {
    const auto it = keyMeta.find(key);
    return it == keyMeta.end() ? nullptr : &it->second;
}

std::wstring App::FriendlyName(int procIndex) const {
    const ProcRow* p = Proc(procIndex);
    if (!p) return L"?";
    const PathMeta* meta = MetaFor(*p);
    if (meta && !meta->description.empty()) return meta->description;
    return util::ExeBaseName(p->name.c_str());
}

int App::IconFor(const ProcRow& p) const {
    const PathMeta* meta = MetaFor(p);
    return meta ? meta->iconIndex : I_IMAGENONE;
}

std::wstring App::ServiceNamesFor(ULONG_PTR pid) const {
    std::wstring names;
    for (const auto& service : services) {
        if (service.pid != pid || service.displayName.empty()) continue;
        if (!names.empty()) names += L", ";
        names += service.displayName;
    }
    return names;
}

void App::ShowError(const std::wstring& text) {
    MessageBoxW(hwnd, text.c_str(), Tr(Str::AppName), MB_OK | MB_ICONERROR);
}

void App::Trace(const std::wstring& text) {
    if (traceFile_.empty()) return;
    static LONGLONG first = [] { LARGE_INTEGER now{}; QueryPerformanceCounter(&now); return now.QuadPart; }();
    static LONGLONG frequency = [] { LARGE_INTEGER f{}; QueryPerformanceFrequency(&f); return f.QuadPart; }();
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    const unsigned long ms = unsigned long((now.QuadPart - first) * 1000 / frequency);
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), int(text.size()), nullptr, 0, nullptr, nullptr);
    std::string utf8(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), int(text.size()), utf8.data(), size, nullptr, nullptr);
    if (FILE* file = _wfopen(traceFile_.c_str(), L"a")) {
        fprintf(file, "%7lu ms  thread %4lu  %s\n", ms, GetCurrentThreadId(), utf8.c_str());
        fclose(file);
    }
}

namespace {
std::wstring Hex(LONG value) {
    wchar_t text[16];
    swprintf_s(text, L"%08lX", ULONG(value));
    return text;
}
} // namespace

void App::RefreshNow() {
    refreshNow_ = true;
    wakeCv_.notify_all();
}

void App::ScheduleRebuild() {
    if (rebuildPending_) return;
    rebuildPending_ = true;
    SetTimer(hwnd, TIMER_REBUILD, 60, nullptr);
}

void App::UpdateEndTaskState() {
    if (hwndEndTask) EnableWindow(hwndEndTask, hwndProc ? ListView_GetSelectedCount(hwndProc) > 0 : FALSE);
}

void App::InvalidateFooter() {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    rc.top = (std::max)(0L, rc.bottom - Scale(kFooterHeight));
    InvalidateRect(hwnd, &rc, FALSE);
}

// ---- frame window ------------------------------------------------------------

void App::RecreateFont() {
    if (font) DeleteObject(font);
    wchar_t face[LF_FACESIZE] = L"Segoe UI";
    NONCLIENTMETRICSW metrics{ sizeof(metrics) };
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0) && metrics.lfMessageFont.lfFaceName[0])
        wcscpy_s(face, metrics.lfMessageFont.lfFaceName);
    // Same face and size the system uses for dialogs and common controls, scaled for the window's DPI.
    font = CreateFontW(-MulDiv(9, int(dpi), 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
    for (HWND child : { hwndTabs, hwndProc, hwndDetails, hwndServices, hwndEndTask })
        if (child) SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    if (perf) perf->UpdateFont();
}

void App::RefreshSystemImages() {
    // The shell's shared image list: every icon is extracted once per file, system-wide.
    IImageList* images = nullptr;
    if (SUCCEEDED(SHGetImageList(SHIL_SMALL, IID_IImageList, reinterpret_cast<void**>(&images))) && images) {
        sysIcons = reinterpret_cast<HIMAGELIST>(images);   // the reference is kept on purpose: the list must outlive the controls
    } else {
        SHFILEINFOW info{};
        sysIcons = reinterpret_cast<HIMAGELIST>(SHGetFileInfoW(nullptr, 0, &info, sizeof(info), SHGFI_SYSICONINDEX | SHGFI_SMALLICON));
    }
    ListView_SetImageList(hwndProc, sysIcons, LVSIL_SMALL);
    ListView_SetImageList(hwndDetails, sysIcons, LVSIL_SMALL);
}

void App::CreateControls() {
    hwndTabs = CreateWindowExW(0, kTabsClass, nullptr, WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, hwnd, nullptr, inst, nullptr);

    hwndProc = CreateList(hwnd, inst);
    AddColumn(hwndProc, 0, Tr(Str::ColName), 400, false, dpi);
    AddColumn(hwndProc, 1, Tr(Str::ColStatus), 100, false, dpi);
    AddColumn(hwndProc, 2, Tr(Str::ColCpu), 70, true, dpi);
    AddColumn(hwndProc, 3, Tr(Str::ColMemory), 100, true, dpi);
    AddColumn(hwndProc, 4, Tr(Str::ColDisk), 100, true, dpi);
    SetWindowSubclass(hwndProc, ProcListSubclassProc, 1, 0);

    hwndDetails = CreateList(hwnd, inst);
    AddColumn(hwndDetails, 0, Tr(Str::ColName), 240, false, dpi);
    AddColumn(hwndDetails, 1, Tr(Str::ColPid), 70, true, dpi);
    AddColumn(hwndDetails, 2, Tr(Str::ColStatus), 85, false, dpi);
    AddColumn(hwndDetails, 3, Tr(Str::ColUser), 140, false, dpi);
    AddColumn(hwndDetails, 4, Tr(Str::ColCpu), 65, true, dpi);
    AddColumn(hwndDetails, 5, Tr(Str::ColMemActivePrivate), 170, true, dpi);
    AddColumn(hwndDetails, 6, Tr(Str::ColDisk), 90, true, dpi);
    AddColumn(hwndDetails, 7, Tr(Str::ColDescription), 220, false, dpi);   // widened to the window edge by Layout()
    SetWindowSubclass(hwndDetails, ListMenuSubclassProc, 2, 0);

    hwndServices = CreateList(hwnd, inst);
    AddColumn(hwndServices, 0, Tr(Str::ColName), 240, false, dpi);
    AddColumn(hwndServices, 1, Tr(Str::ColPid), 75, true, dpi);
    AddColumn(hwndServices, 2, Tr(Str::ColDescription), 420, false, dpi);
    AddColumn(hwndServices, 3, Tr(Str::ColStatus), 100, false, dpi);
    SetWindowSubclass(hwndServices, ListMenuSubclassProc, 3, 0);

    perf.reset(CreatePerfTab(*this, hwnd, inst));   // defined in performance.cpp

    // Like the Vista/7 Task Manager: a button in the bottom right corner of the Processes page.
    hwndEndTask = CreateWindowExW(0, WC_BUTTONW, Tr(Str::CtxEndTask), WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
                                  0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(IDC_END_TASK), inst, nullptr);
    UpdateEndTaskState();
}

void App::CreateMenuBar() {
    HMENU file = CreatePopupMenu();
    AppendMenuW(file, MF_STRING, ID_FILE_RUN, Tr(Str::MenuRunNew));
    if (!elevated) AppendMenuW(file, MF_STRING, ID_FILE_RESTART_ELEVATED, Tr(Str::MenuRestartElevated));
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, ID_FILE_EXIT, Tr(Str::MenuExit));

    HMENU optionsMenu = CreatePopupMenu();
    AppendMenuW(optionsMenu, MF_STRING, ID_OPT_ONTOP, Tr(Str::MenuAlwaysOnTop));
    AppendMenuW(optionsMenu, MF_STRING, ID_OPT_MINIMIZE_ON_USE, Tr(Str::MenuMinimizeOnUse));

    HMENU speed = CreatePopupMenu();
    AppendMenuW(speed, MF_STRING, ID_VIEW_SPEED_HIGH, Tr(Str::SpeedHigh));
    AppendMenuW(speed, MF_STRING, ID_VIEW_SPEED_NORMAL, Tr(Str::SpeedNormal));
    AppendMenuW(speed, MF_STRING, ID_VIEW_SPEED_LOW, Tr(Str::SpeedLow));
    AppendMenuW(speed, MF_STRING, ID_VIEW_SPEED_PAUSED, Tr(Str::SpeedPaused));
    HMENU view = CreatePopupMenu();
    AppendMenuW(view, MF_STRING, ID_VIEW_REFRESH, Tr(Str::MenuRefreshNow));
    AppendMenuW(view, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(view, MF_POPUP, reinterpret_cast<UINT_PTR>(speed), Tr(Str::MenuUpdateSpeed));

    HMENU help = CreatePopupMenu();
    AppendMenuW(help, MF_STRING, ID_HELP_ABOUT, Tr(Str::MenuAbout));

    HMENU bar = CreateMenu();
    AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(file), Tr(Str::MenuFile));
    AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(optionsMenu), Tr(Str::MenuOptions));
    AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(view), Tr(Str::MenuView));
    AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(help), Tr(Str::MenuHelp));
    SetMenu(hwnd, bar);
}

void App::UpdateMenuChecks() {
    const HMENU bar = GetMenu(hwnd);
    CheckMenuItem(bar, ID_OPT_ONTOP, MF_BYCOMMAND | (alwaysOnTop ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(bar, ID_OPT_MINIMIZE_ON_USE, MF_BYCOMMAND | (minimizeOnUse ? MF_CHECKED : MF_UNCHECKED));
    static const UINT speedIds[4] = { ID_VIEW_SPEED_PAUSED, ID_VIEW_SPEED_LOW, ID_VIEW_SPEED_NORMAL, ID_VIEW_SPEED_HIGH };
    CheckMenuRadioItem(bar, ID_VIEW_SPEED_HIGH, ID_VIEW_SPEED_PAUSED, speedIds[updateSpeed.load()], MF_BYCOMMAND);
}

void App::OnCommand(int id) {
    switch (id) {
    case ID_FILE_RUN:
    case ID_ACC_NEW_TASK:
        ShowRunDialog();
        break;
    case ID_FILE_RESTART_ELEVATED: RestartElevated(); break;
    case ID_FILE_EXIT: DestroyWindow(hwnd); break;
    case ID_OPT_ONTOP:
        alwaysOnTop = !alwaysOnTop;
        SetWindowPos(hwnd, alwaysOnTop ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        UpdateMenuChecks();
        break;
    case ID_OPT_MINIMIZE_ON_USE:
        minimizeOnUse = !minimizeOnUse;
        UpdateMenuChecks();
        break;
    case ID_VIEW_REFRESH: RefreshNow(); break;
    case ID_VIEW_SPEED_HIGH: updateSpeed = 3; wakeCv_.notify_all(); UpdateMenuChecks(); break;
    case ID_VIEW_SPEED_NORMAL: updateSpeed = 2; wakeCv_.notify_all(); UpdateMenuChecks(); break;
    case ID_VIEW_SPEED_LOW: updateSpeed = 1; wakeCv_.notify_all(); UpdateMenuChecks(); break;
    case ID_VIEW_SPEED_PAUSED: updateSpeed = 0; UpdateMenuChecks(); break;
    case ID_HELP_ABOUT: ShowAboutDialog(); break;
    case ID_ACC_NEXT_TAB: ShowTab(Tab((int(tab) + 1) % int(Tab::Count))); break;
    case ID_ACC_PREV_TAB: ShowTab(Tab((int(tab) + int(Tab::Count) - 1) % int(Tab::Count))); break;
    case ID_ACC_END_TASK:
    case IDC_END_TASK: EndSelectedTasks(false); break;       // the button in the footer of the Processes page
    case ID_CTX_END_TASK: EndSelectedTasks(false); break;
    case ID_CTX_END_TREE: EndSelectedTasks(true); break;
    case ID_CTX_SWITCH_TO: {
        const auto keys = SelectedProcKeys();
        if (!keys.empty()) SwitchTo(keys.front().pid);
        break;
    }
    case ID_CTX_GO_DETAILS: {
        ULONG_PTR pid = 0;
        if (tab == Tab::Services) {
            const auto chosen = SelectedServices();
            if (!chosen.empty()) pid = chosen.front().pid;
        } else {
            const auto keys = SelectedProcKeys();
            if (!keys.empty()) pid = keys.front().pid;
        }
        if (pid) SelectDetailsByPid(pid);
        break;
    }
    case ID_CTX_GO_SERVICES: {
        const auto keys = SelectedProcKeys();
        if (!keys.empty()) SelectServicesByPid(keys.front().pid);
        break;
    }
    case ID_CTX_OPEN_LOCATION:
    case ID_CTX_PROPERTIES:
    case ID_CTX_SEARCH_ONLINE: {
        const auto keys = SelectedProcKeys();
        const ProcRow* target = nullptr;
        if (snap && !keys.empty())
            for (const auto& p : snap->procs) if (p.key == keys.front()) { target = &p; break; }
        if (!target) break;
        if (id == ID_CTX_OPEN_LOCATION) OpenFileLocation(*target);
        else if (id == ID_CTX_PROPERTIES) ShowProperties(*target);
        else SearchOnline(*target);
        break;
    }
    default:
        if (id >= ID_TAB_FIRST && id <= ID_TAB_LAST) ShowTab(Tab(id - ID_TAB_FIRST));
        else if (id >= ID_CTX_PRIORITY_FIRST && id <= ID_CTX_PRIORITY_LAST) SetPriority(SelectedProcKeys(), id);
        else if (id >= ID_SVC_START && id <= ID_SVC_RESTART) ControlService(id);
        break;
    }
}

// Like Task Manager, one column of each list takes exactly the width the others leave: the name
// column of the Processes list, the description column of the other two, never narrower than a
// readable minimum.  It runs whenever the window or the row count changes, because a scroll bar
// that appears or disappears changes the width that is available.
void App::FitColumns() {
    const auto fill = [](HWND list, int column, int columns, int minimum) {
        RECT client{};
        if (!list || !GetClientRect(list, &client)) return;
        int others = 0;
        for (int i = 0; i < columns; ++i) if (i != column) others += ListView_GetColumnWidth(list, i);
        const int width = (std::max)(minimum, int(client.right) - others);
        if (width != ListView_GetColumnWidth(list, column)) ListView_SetColumnWidth(list, column, width);
    };
    fill(hwndProc, 0, 5, Scale(300));
    fill(hwndDetails, 7, 8, Scale(200));
    fill(hwndServices, 2, 4, Scale(300));
}

void App::Layout() {
    if (!hwnd || !hwndTabs) return;
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const int strip = Scale(kTabStripHeight);
    const int contentHeight = (std::max)(0L, rc.bottom - strip - Scale(kFooterHeight));
    MoveWindow(hwndTabs, 0, 0, rc.right, strip, FALSE);
    MoveWindow(hwndProc, 0, strip, rc.right, contentHeight, TRUE);
    MoveWindow(hwndDetails, 0, strip, rc.right, contentHeight, TRUE);
    MoveWindow(hwndServices, 0, strip, rc.right, contentHeight, TRUE);
    if (perf) perf->Resize(0, strip, rc.right, contentHeight);

    if (hwndEndTask) {                 // the button sits in the footer, flush right
        const int footerTop = (std::max)(0L, rc.bottom - Scale(kFooterHeight));
        HDC dc = GetDC(hwnd);
        SIZE text{};
        const PCWSTR label = Tr(Str::CtxEndTask);
        if (dc) {
            const HGDIOBJ old = SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
            GetTextExtentPoint32W(dc, label, lstrlenW(label), &text);
            SelectObject(dc, old);
            ReleaseDC(hwnd, dc);
        }
        const int width = (std::max)(Scale(70), int(text.cx) + Scale(20));
        const int height = Scale(24);
        MoveWindow(hwndEndTask, rc.right - Scale(12) - width, footerTop + (Scale(kFooterHeight) - height) / 2, width, height, TRUE);
    }

    FitColumns();
    InvalidateRect(hwnd, nullptr, FALSE);
}

void App::PaintFooter(HDC dc) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const int top = (std::max)(0L, rc.bottom - Scale(kFooterHeight));
    const HGDIOBJ old = SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(dc, TRANSPARENT);

    double disk = 0.0, network = 0.0;
    if (snap) {
        for (const auto& d : snap->sys.disks) disk = (std::max)(disk, d.active);
        for (const auto& n : snap->sys.nets) network = (std::max)(network, n.util);
    }
    const double memory = snap && snap->sys.physTotal ? double(snap->sys.physTotal - snap->sys.physAvail) / double(snap->sys.physTotal) : 0.0;
    const std::pair<Str, std::wstring> stats[] = {
        { Str::FooterCpu, util::CpuText(snap ? snap->sys.cpu : 0.0) },
        { Str::FooterMemory, util::CpuText(memory) },
        { Str::FooterDisk, util::CpuText(disk) },
        { Str::FooterNetwork, util::CpuText(network) },
    };

    int x = Scale(12);
    for (const auto& stat : stats) {
        const PCWSTR label = Tr(stat.first);
        SIZE size{};
        GetTextExtentPoint32W(dc, label, lstrlenW(label), &size);
        RECT text{ x, top, x + size.cx, rc.bottom };
        SetTextColor(dc, RGB(96, 96, 96));
        DrawTextW(dc, label, -1, &text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        x += size.cx + Scale(8);
        GetTextExtentPoint32W(dc, stat.second.c_str(), int(stat.second.size()), &size);
        text = RECT{ x, top, x + size.cx, rc.bottom };
        SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
        DrawTextW(dc, stat.second.c_str(), -1, &text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        x += size.cx + Scale(36);
    }
    SelectObject(dc, old);
}

void App::ShowTab(Tab t) {
    if (t < Tab::Processes || t >= Tab::Count) t = Tab::Processes;
    tab = t;
    ShowWindow(hwndProc, t == Tab::Processes ? SW_SHOW : SW_HIDE);
    if (perf) ShowWindow(perf->hwnd, t == Tab::Performance ? SW_SHOW : SW_HIDE);
    ShowWindow(hwndDetails, t == Tab::Details ? SW_SHOW : SW_HIDE);
    ShowWindow(hwndServices, t == Tab::Services ? SW_SHOW : SW_HIDE);
    if (hwndEndTask) ShowWindow(hwndEndTask, t == Tab::Processes ? SW_SHOW : SW_HIDE);
    if (t == Tab::Processes) UpdateProcessList();
    else if (t == Tab::Details) UpdateDetailList();
    else if (!services.empty()) UpdateServiceList();
    else {
        servicesWanted_ = true;
        RefreshNow();
    }
    InvalidateRect(hwndTabs, nullptr, FALSE);
    if (IsWindowVisible(hwnd)) SetFocus(TabWindow(t));     // arrow keys belong to the visible list
}

HWND App::TabWindow(Tab t) const {
    switch (t) {
    case Tab::Performance: return perf ? perf->hwnd : hwndProc;
    case Tab::Details: return hwndDetails;
    case Tab::Services: return hwndServices;
    default: return hwndProc;
    }
}

// ---- data flow: worker thread -> UI thread ------------------------------------

void App::StartThreads() {
    meta_.Start(hwnd);
    worker_ = std::thread(&App::WorkerMain, this);
}

void App::StopThreads() {
    {
        std::lock_guard<std::mutex> lock(wakeMx_);
        stop_ = true;
    }
    wakeCv_.notify_all();
    if (worker_.joinable()) worker_.join();
    meta_.Stop();
    std::lock_guard<std::mutex> lock(slotMx_);
    delete pendingSnap_;
    delete pendingServices_;
    pendingSnap_ = nullptr;
    pendingServices_ = nullptr;
}

void App::WorkerMain() {
    Snapshotter snapshotter;
    ULONGLONG lastServices = GetTickCount64() - 10000;    // services are due at once
    bool first = true;
    for (;;) {
        if (!first) {
            std::unique_lock<std::mutex> lock(wakeMx_);
            const int speed = updateSpeed;
            if (speed == 0) wakeCv_.wait(lock, [&] { return stop_ || refreshNow_ || updateSpeed != 0; });
            else wakeCv_.wait_for(lock, std::chrono::milliseconds(UpdateIntervalMs(speed)), [&] { return stop_ || refreshNow_ || updateSpeed == 0; });
            if (stop_) return;
            // paused: only an explicit refresh produces a snapshot
            if (updateSpeed == 0 && !refreshNow_) continue;
            refreshNow_ = false;
        }
        first = false;

        // The process list comes first: it is what the window is opened for.  Services are slower
        // to enumerate and only needed for the Services tab and the names of the service hosts.
        if (auto snapshot = snapshotter.Capture()) {
            {
                std::lock_guard<std::mutex> lock(slotMx_);
                delete pendingSnap_;
                pendingSnap_ = snapshot.get();
            }
            if (!snapPosted_.exchange(true) && !PostMessageW(hwnd, WM_APP_SNAPSHOT, 0, 0)) snapPosted_ = false;
            snapshot.release();
        } else {
            Trace(L"Capture() failed, status=0x" + Hex(snapshotter.lastStatus) + L" (attempt " + std::to_wstring(++failedCaptures_) + L")");
            if (failedCaptures_ > 20) { failedCaptures_ = 0; std::this_thread::sleep_for(std::chrono::milliseconds(500)); }
        }

        const ULONGLONG now = GetTickCount64();
        if (now - lastServices > 5000 || servicesWanted_) {
            servicesWanted_ = false;
            lastServices = now;
            auto serviceList = std::make_unique<std::vector<ServiceInfo>>(EnumerateServices());
            {
                std::lock_guard<std::mutex> lock(slotMx_);
                delete pendingServices_;
                pendingServices_ = serviceList.get();
            }
            if (!servicesPosted_.exchange(true) && !PostMessageW(hwnd, WM_APP_SERVICES, 0, 0)) servicesPosted_ = false;
            serviceList.release();
        }
    }
}

void App::ApplyServices(std::vector<ServiceInfo>&& list) {
    services = std::move(list);
    if (tab == Tab::Services) UpdateServiceList();
    else if (tab == Tab::Processes) UpdateProcessList();     // service hosts get their names from this list
}

void App::RequestMeta() {
    if (!snap) return;
    for (const auto& p : snap->procs) {
        const std::wstring key = MetaKeyFor(p);
        if (pathMeta.find(key) == pathMeta.end()) {
            pathMeta[key] = PathMeta{};
            meta_.RequestPath(key, p.name, p.path);
        }
        if (p.key.pid > 4 && keyMeta.find(p.key) == keyMeta.end()) {
            keyMeta[p.key] = KeyMeta{};
            meta_.RequestKey(p.key);
        }
    }
    // Drop user names of processes that are gone once the map has grown well past the process count.
    if (keyMeta.size() > snap->procs.size() * 2 + 64) {
        for (auto it = keyMeta.begin(); it != keyMeta.end();) {
            bool alive = false;
            for (const auto& p : snap->procs) if (p.key == it->first) { alive = true; break; }
            it = alive ? std::next(it) : keyMeta.erase(it);
        }
    }
}

void App::ApplySnapshot(std::unique_ptr<LiveSnapshot> s) {
    snap = std::move(s);
    RequestMeta();
    if (perf) perf->OnSnapshot(*snap);     // the graphs keep their history whatever page is open, like Task Manager
    switch (tab) {
    case Tab::Processes: UpdateProcessList(); break;
    case Tab::Performance: break;
    case Tab::Details: UpdateDetailList(); break;
    default: break;
    }
    InvalidateFooter();
    UpdateWindow(hwnd);
    ++snapshotCount_;
    if (!firstDataMs_) {
        firstDataMs_ = MillisSinceStart();
        Trace(L"first snapshot applied after " + std::to_wstring(firstDataMs_) + L" ms: " + std::to_wstring(snap->procs.size()) + L" processes");
    }
}

LRESULT App::HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_SIZE:
        Layout();
        return 0;
    case WM_DPICHANGED: {
        dpi = HIWORD(wp);
        const RECT* suggested = reinterpret_cast<const RECT*>(lp);
        SetWindowPos(hwnd, nullptr, suggested->left, suggested->top, suggested->right - suggested->left, suggested->bottom - suggested->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        RecreateFont();
        RefreshSystemImages();
        return 0;
    }
    case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(lp);
        info->ptMinTrackSize = POINT{ Scale(460), Scale(320) };
        return 0;
    }
    case WM_ERASEBKGND:
        if (hwndTabs) {                 // the strip is painted here and now: its own WM_PAINT can arrive late after a restore
            RECT rc{};
            GetClientRect(hwndTabs, &rc);
            PaintStripContent(reinterpret_cast<HDC>(wp), rc);
        }
        return 1;                       // the rest is painted in WM_PAINT; no flicker while values change
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        FillRect(dc, &rc, GetSysColorBrush(COLOR_BTNFACE));
        PaintFooter(dc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_SETFOCUS:                     // the frame itself has nothing to type into: forward to the active tab
        SetFocus(TabWindow(tab));
        return 0;
    case WM_COMMAND:
        OnCommand(LOWORD(wp));
        return 0;
    case WM_NOTIFY: {
        auto* nm = reinterpret_cast<NMHDR*>(lp);
        if (nm->hwndFrom == hwndProc || nm->hwndFrom == ListView_GetHeader(hwndProc)) return OnProcNotify(nm);
        if (nm->hwndFrom == hwndDetails || nm->hwndFrom == ListView_GetHeader(hwndDetails)) return OnDetailNotify(nm);
        if (nm->hwndFrom == hwndServices || nm->hwndFrom == ListView_GetHeader(hwndServices)) return OnServiceNotify(nm);
        return 0;
    }
    case WM_APP_SNAPSHOT: {
        LiveSnapshot* raw = nullptr;
        {
            std::lock_guard<std::mutex> lock(slotMx_);
            raw = pendingSnap_;
            pendingSnap_ = nullptr;
            snapPosted_ = false;
        }
        if (raw) ApplySnapshot(std::unique_ptr<LiveSnapshot>(raw));
        return 0;
    }
    case WM_APP_SERVICES: {
        std::vector<ServiceInfo>* raw = nullptr;
        {
            std::lock_guard<std::mutex> lock(slotMx_);
            raw = pendingServices_;
            pendingServices_ = nullptr;
            servicesPosted_ = false;
        }
        if (raw) ApplyServices(std::move(*raw));
        delete raw;
        return 0;
    }
    case WM_APP_META_PATH: {
        std::unique_ptr<PathMetaResult> result(reinterpret_cast<PathMetaResult*>(lp));
        if (!result) return 0;
        PathMeta& meta = pathMeta[result->key];
        meta.iconIndex = result->iconIndex;
        meta.description = result->description;
        meta.company = result->company;
        meta.loaded = true;
        ScheduleRebuild();
        return 0;
    }
    case WM_APP_META_KEY: {
        std::unique_ptr<KeyMetaResult> result(reinterpret_cast<KeyMetaResult*>(lp));
        if (!result) return 0;
        KeyMeta& meta = keyMeta[result->key];
        meta.user = result->user;
        meta.loaded = true;
        ScheduleRebuild();
        return 0;
    }
    case WM_TIMER:
        if (wp == TIMER_REBUILD) {
            KillTimer(hwnd, TIMER_REBUILD);
            rebuildPending_ = false;
            if (tab == Tab::Processes) UpdateProcessList();
            else if (tab == Tab::Details) UpdateDetailList();
        } else if (wp == TIMER_ENDTASK_CHECK) {
            KillTimer(hwnd, TIMER_ENDTASK_CHECK);
            // Applications were asked to close; those that are still alive are ended now.
            for (const auto& key : pendingEnd_) {
                bool alive = false;
                if (snap) for (const auto& p : snap->procs) if (p.key == key) { alive = true; break; }
                if (alive) { DWORD error = ERROR_SUCCESS; TerminateOne(key, error); }
            }
            pendingEnd_.clear();
        } else if (wp == TIMER_SELFTEST) {
            if (SelfTestTick() != 0) KillTimer(hwnd, TIMER_SELFTEST);
        } else if (wp == TIMER_EXIT) {
            KillTimer(hwnd, TIMER_EXIT);
            DestroyWindow(hwnd);
        }
        return 0;
    case WM_CLOSE:
        if (options.selfTestDir.empty()) SaveSettings(*this);
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY: {
        PROCESS_MEMORY_COUNTERS_EX memory{};
        memory.cb = sizeof(memory);
        GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory));
        Trace(L"WM_DESTROY: selftest=" + std::wstring(options.selfTestDir.empty() ? L"no" : L"yes") + L" step=" + std::to_wstring(selfTestStep_)
              + L" failures=" + std::to_wstring(selfTestFailures_) + L" snapshots=" + std::to_wstring(snapshotCount_)
              + L" private=" + std::to_wstring(memory.PrivateUsage >> 20) + L" MB, gdi=" + std::to_wstring(GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS))
              + L" user=" + std::to_wstring(GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS)));
        StopThreads();
        PostQuitMessage(!options.selfTestDir.empty() && selfTestFailures_ ? 1 : 0);
        return 0;
    }
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---- start-up -------------------------------------------------------------------

int App::Run(HINSTANCE instance, int, const LaunchOptions& launch) {
    inst = instance;
    options = launch;
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    dpi = GetDpiForSystem();

    FILETIME created{}, exited{}, kernel{}, user{};
    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    processStartFileTime_ = (ULONGLONG(created.dwHighDateTime) << 32) | created.dwLowDateTime;

    elevated = IsElevated();
    if (elevated) EnableDebugPrivilege();

    INITCOMMONCONTROLSEX controls{ sizeof(controls), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&controls);
    if (options.selfTestDir.empty()) {                // the self-test always starts from the default settings
        LoadSettings(*this);
        Trace(L"settings loaded: tab=" + std::to_wstring(startTab) + L" rect=" + std::to_wstring(startRect.left) + L"," + std::to_wstring(startRect.top) + L" "
              + std::to_wstring(startRect.right - startRect.left) + L"x" + std::to_wstring(startRect.bottom - startRect.top)
              + (startRectValid ? L" valid" : L" (none)") + L", always on top=" + std::wstring(alwaysOnTop ? L"yes" : L"no") + L", speed=" + std::to_wstring(updateSpeed.load()));
    }

    WNDCLASSEXW wc{ sizeof(wc) };
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = MainProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(IDI_APP));
    wc.hIconSm = wc.hIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    wc.lpszClassName = kWindowClass;
    RegisterClassExW(&wc);

    WNDCLASSEXW tabs = wc;
    tabs.style |= CS_HREDRAW | CS_VREDRAW;      // the strip repaints fully when the frame resizes
    tabs.lpfnWndProc = TabStripProc;
    tabs.hIcon = nullptr;
    tabs.hIconSm = nullptr;
    tabs.lpszClassName = kTabsClass;
    RegisterClassExW(&tabs);

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int workWidth = work.right - work.left, workHeight = work.bottom - work.top;
    int x, y, width, height;
    if (startRectValid) {
        x = startRect.left;
        y = startRect.top;
        width = (std::min)(LONG(startRect.right - startRect.left), LONG(workWidth));
        height = (std::min)(LONG(startRect.bottom - startRect.top), LONG(workHeight));
    } else {
        width = (std::min)(Scale(kDefaultWidth), workWidth);
        height = (std::min)(Scale(kDefaultHeight), workHeight);
        x = work.left + (workWidth - width) / 2;
        y = work.top + (workHeight - height) / 2;
    }

    hwnd = CreateWindowExW(0, kWindowClass, Tr(Str::AppName), WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, x, y, width, height, nullptr, nullptr, inst, this);
    if (!hwnd) {
        Trace(L"CreateWindowEx failed, error " + std::to_wstring(GetLastError()));
        return 1;
    }
    Trace(L"main window created, elevated=" + std::wstring(elevated ? L"yes" : L"no"));
    CreateControls();
    RecreateFont();                     // also hands the font to every control
    RefreshSystemImages();
    Trace(L"controls created, system image list=" + std::wstring(sysIcons ? L"ok" : L"none"));
    listTheme = OpenThemeData(hwndProc, L"Explorer::ListView");
    CreateMenuBar();
    UpdateMenuChecks();

    tab = options.tab >= 0 && options.tab < int(Tab::Count) ? Tab(options.tab)
          : startTab >= 0 && startTab < int(Tab::Count) ? Tab(startTab) : Tab::Processes;
    Layout();
    ShowTab(tab);

    ShowWindow(hwnd, !options.selfTestDir.empty() ? SW_SHOWNORMAL : startMaximized ? SW_SHOWMAXIMIZED : options.showCmd);
    if (alwaysOnTop) SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);   // after the first show, so it sticks
    Trace(L"start always-on-top=" + std::wstring(GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST ? L"yes" : L"no"));
    UpdateWindow(hwnd);
    SetFocus(TabWindow(tab));
    firstFrameMs_ = MillisSinceStart();
    Trace(L"window shown after " + std::to_wstring(firstFrameMs_) + L" ms");
    StartThreads();
    Trace(L"worker and meta threads started, entering the message loop");

    if (!options.selfTestDir.empty()) SetTimer(hwnd, TIMER_SELFTEST, 250, nullptr);
    if (options.exitAfterMs) SetTimer(hwnd, TIMER_EXIT, options.exitAfterMs, nullptr);

    ACCEL accelerators[] = {                           // Ctrl+1..4 jump to a page, like the other shortcuts this is checked in the message loop
        { FVIRTKEY | FCONTROL, '1', ID_TAB_FIRST },
        { FVIRTKEY | FCONTROL, '2', ID_TAB_FIRST + 1 },
        { FVIRTKEY | FCONTROL, '3', ID_TAB_FIRST + 2 },
        { FVIRTKEY | FCONTROL, '4', ID_TAB_FIRST + 3 },
        { FVIRTKEY | FCONTROL, VK_TAB, ID_ACC_NEXT_TAB },
        { FVIRTKEY | FCONTROL | FSHIFT, VK_TAB, ID_ACC_PREV_TAB },
        { FVIRTKEY | FALT, 'E', ID_ACC_END_TASK },
        { FVIRTKEY | FALT, 'N', ID_ACC_NEW_TASK },
        { FVIRTKEY, VK_F5, ID_VIEW_REFRESH },
    };
    accelerators_ = CreateAcceleratorTableW(accelerators, ARRAYSIZE(accelerators));

    int exitCode = 0;
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (accelerators_ && TranslateAcceleratorW(hwnd, accelerators_, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    StopThreads();
    exitCode = int(msg.wParam);
    Trace(L"message loop ended, Run returns " + std::to_wstring(exitCode));
    if (SUCCEEDED(com)) CoUninitialize();
    return exitCode;
}

int APIENTRY wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCmd) {
    LaunchOptions options;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; argv && i < argc; ++i) {
        if (!wcscmp(argv[i], L"--tab") && i + 1 < argc) options.tab = _wtoi(argv[++i]);
        else if (!wcscmp(argv[i], L"--selftest") && i + 1 < argc) options.selfTestDir = argv[++i];
        else if (!wcscmp(argv[i], L"--exit-after") && i + 1 < argc) options.exitAfterMs = DWORD(_wtoi(argv[++i]));
        else if (!wcscmp(argv[i], L"--trace") && i + 1 < argc) options.traceFile = argv[++i];
    }
    LocalFree(argv);

    options.showCmd = showCmd;
    App::Get().traceFile_ = options.traceFile;
    App::Get().Trace(L"wWinMain: start");
    // Whatever kills the process ends up in the trace file.
    SetUnhandledExceptionFilter([](EXCEPTION_POINTERS* info) -> LONG {
        wchar_t line[160];
        swprintf_s(line, L"UNHANDLED EXCEPTION code=0x%08lX flags=%lu address=%p thread=%lu", info->ExceptionRecord->ExceptionCode,
                    info->ExceptionRecord->ExceptionFlags, info->ExceptionRecord->ExceptionAddress, GetCurrentThreadId());
        App::Get().Trace(line);
        return EXCEPTION_CONTINUE_SEARCH;
    });
    set_terminate([] { App::Get().Trace(L"std::terminate called (uncaught C++ exception or a joinable std::thread was destroyed)"); });
    _set_purecall_handler([] { App::Get().Trace(L"pure virtual function called"); });
    _set_invalid_parameter_handler([](const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t) {
        App::Get().Trace(L"invalid CRT parameter");
    });

    // One instance, like Task Manager itself: a second launch brings the first one forward.
    // (A self-test run is a second instance by design and does not touch the one that is open.)
    const HANDLE single = CreateMutexW(nullptr, TRUE, kSingleInstance);
    if (options.selfTestDir.empty() && single && GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND other = FindWindowW(kWindowClass, nullptr)) {
            ShowWindow(other, IsIconic(other) ? SW_RESTORE : SW_SHOW);
            SetForegroundWindow(other);
        }
        App::Get().Trace(L"another instance is already running: brought it to the front and left");
        return 0;
    }
    App& app = App::Get();
    const int exitCode = app.Run(instance, showCmd, options);
    if (app.restartElevated_) app.LaunchElevated();
    if (single) {
        ReleaseMutex(single);
        CloseHandle(single);
    }
    return exitCode;
}
