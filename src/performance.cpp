// SPDX-FileCopyrightText: 2026 IamFelix1111
// SPDX-License-Identifier: LGPL-3.0-or-later
// performance.cpp - the Performance tab: see performance.h.
#include "performance.h"
#include "resource.h"
#include "strings.h"
#include "util.h"

using namespace perf;

namespace {

constexpr COLORREF kGraphBackground = RGB(14, 20, 60);
constexpr COLORREF kGraphGrid = RGB(40, 52, 120);
constexpr COLORREF kCpuColor = RGB(60, 190, 255);
constexpr COLORREF kMemoryColor = RGB(255, 170, 40);
constexpr COLORREF kDiskColor = RGB(60, 150, 255);
constexpr COLORREF kNetColor = RGB(80, 210, 220);

// Smallest "nice" number (1, 2 or 5 times a power of ten) that is at least value.
float NiceScale(float value) {
    if (value <= 0.0f) return 1.0f;
    float base = 0.01f;
    while (base * 5.0f < value) base *= 10.0f;
    if (base >= value) return base;
    if (base * 2.0f >= value) return base * 2.0f;
    return base * 5.0f;
}

COLORREF SeriesColor(SeriesKind kind) {
    switch (kind) {
    case SeriesMemory: return kMemoryColor;
    case SeriesDisk: return kDiskColor;
    case SeriesNetwork: return kNetColor;
    default: return kCpuColor;
    }
}

HFONT UiFont(const App& app) { return app.font ? app.font : static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT)); }

} // namespace

void PerfTab::UpdateFont() {
    if (boldFont_) DeleteObject(boldFont_);
    boldFont_ = nullptr;
    LOGFONTW logFont{};
    GetObjectW(UiFont(app_), sizeof(logFont), &logFont);
    logFont.lfWeight = FW_SEMIBOLD;
    boldFont_ = CreateFontIndirectW(&logFont);
}

PerfTab::~PerfTab() {
    DiscardBitmap();
    if (boldFont_) DeleteObject(boldFont_);
}

// Defined here, where PerfTab is complete: App owns it through a unique_ptr.
App::~App() {
    StopThreads();
    if (listTheme) CloseThemeData(listTheme);
    if (accelerators_) DestroyAcceleratorTable(accelerators_);
    if (font) DeleteObject(font);
}

PerfTab* CreatePerfTab(App& app, HWND parent, HINSTANCE inst) {
    std::unique_ptr<PerfTab> tab(new PerfTab(app));
    if (!tab->Create(parent, inst)) return nullptr;
    return tab.release();
}

bool PerfTab::Create(HWND parent, HINSTANCE inst) {
    WNDCLASSEXW wc{ sizeof(wc) };
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &PerfTab::WindowProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"FastTaskManager.Perf";
    RegisterClassExW(&wc);
    hwnd = CreateWindowExW(0, wc.lpszClassName, nullptr, WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, 10, 10, parent, nullptr, inst, this);
    // The list on the left gets a real scroll bar as soon as its items do not all fit
    // (a machine with a few virtual or VPN adapters has more entries than a small window shows).
    scrollbar_ = CreateWindowExW(0, WC_SCROLLBARW, nullptr, WS_CHILD | SBS_VERT, 0, 0, ScrollbarWidth(), 10, hwnd, nullptr, inst, nullptr);
    UpdateScrollbar();
    PlaceScrollbar();

    LOGFONTW logFont{};
    GetObjectW(UiFont(app_), sizeof(logFont), &logFont);
    logFont.lfWeight = FW_SEMIBOLD;
    boldFont_ = CreateFontIndirectW(&logFont);
    return hwnd != nullptr;
}

void PerfTab::OnSnapshot(const LiveSnapshot& snap) {
    std::vector<Series> next;
    // CPU and memory always exist; disks and adapters follow in the order the snapshot lists them.
    // A series that is already known keeps its history.
    auto carry = [&](SeriesKind kind, const std::wstring& name) -> Series& {
        for (auto& old : items_) {
            if (old.kind != kind || old.name != name) continue;
            next.push_back(std::move(old));
            return next.back();
        }
        Series fresh;
        fresh.kind = kind;
        fresh.name = name;
        next.push_back(std::move(fresh));
        return next.back();
    };

    Series& cpu = carry(SeriesCpu, Tr(Str::PerfCpu));
    cpu.Push(float(snap.sys.cpu));
    Series& memory = carry(SeriesMemory, Tr(Str::PerfMemory));
    memory.Push(snap.sys.physTotal ? float(double(snap.sys.physTotal - snap.sys.physAvail) / double(snap.sys.physTotal)) : 0.0f);
    for (const auto& disk : snap.sys.disks) {
        Series& series = carry(SeriesDisk, disk.name);
        series.Push(float(disk.readBps + disk.writeBps));
        series.read = disk.readBps;
        series.write = disk.writeBps;
        series.active = disk.active;
        series.capacity = disk.capacity;
    }
    for (const auto& net : snap.sys.nets) {
        Series& series = carry(SeriesNetwork, net.name);
        series.Push(float(net.recvBps + net.sendBps));
        series.recv = net.recvBps;
        series.send = net.sendBps;
        series.ipv4 = net.ipv4;
        series.ipv6 = net.ipv6;
    }
    items_ = std::move(next);
    if (selected_ >= int(items_.size())) selected_ = int(items_.size()) - 1;
    if (cores_.size() < snap.sys.coreCpu.size()) cores_.resize(snap.sys.coreCpu.size());   // cores never reorder
    for (size_t i = 0; i < snap.sys.coreCpu.size(); ++i) cores_[i].Push(float(snap.sys.coreCpu[i]));
    UpdateScrollbar();              // clamps the range only: where the user scrolled stays where it is
    if (IsWindowVisible(hwnd)) InvalidateRect(hwnd, nullptr, FALSE);
}

int PerfTab::VisibleItems() const {
    return (std::max)(1, (clientHeight_ - app_.Scale(6)) / ItemHeight());
}

void PerfTab::SetScroll(int first) {
    const int limit = (std::max)(0, int(items_.size()) - VisibleItems());
    first = (std::min)((std::max)(0, first), limit);
    if (first == scroll_) return;
    scroll_ = first;
    UpdateScrollbar();
    InvalidateRect(hwnd, nullptr, FALSE);
}

void PerfTab::MakeSelectionVisible() {
    const int visible = VisibleItems();
    if (selected_ < scroll_) scroll_ = (std::max)(0, selected_);
    else if (selected_ >= scroll_ + visible) scroll_ = selected_ - visible + 1;
}

void PerfTab::UpdateScrollbar() {
    if (!scrollbar_) return;
    const int visible = VisibleItems(), count = int(items_.size());
    scroll_ = (std::min)((std::max)(0, scroll_), (std::max)(0, count - visible));
    SCROLLINFO info{};
    info.cbSize = sizeof(info);
    info.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    info.nMin = 0;
    info.nMax = (std::max)(0, count - 1);
    info.nPage = UINT(visible);
    info.nPos = scroll_;
    SetScrollInfo(scrollbar_, SB_CTL, &info, TRUE);
    const bool needed = count > visible;
    const bool shown = (GetWindowLongW(scrollbar_, GWL_STYLE) & WS_VISIBLE) != 0;
    if (needed != shown) {
        ShowWindow(scrollbar_, needed ? SW_SHOWNA : SW_HIDE);
        InvalidateRect(hwnd, nullptr, FALSE);       // the area the bar gave back
    }
}

// The bar sits at the right edge of the left pane and is as tall as the window.
void PerfTab::PlaceScrollbar() {
    if (scrollbar_) MoveWindow(scrollbar_, app_.Scale(210) - ScrollbarWidth(), 0, ScrollbarWidth(), clientHeight_, TRUE);
}

// The item under a point of the list; a partly visible item at the bottom still counts.
int PerfTab::ItemAt(int y) const {
    const int top = app_.Scale(6);
    if (items_.empty() || y < top) return -1;
    const int index = scroll_ + (y - top) / ItemHeight();
    return index < int(items_.size()) ? index : -1;
}

bool PerfTab::StatHitRect(int index, RECT* rc) const {
    if (index < 0 || index >= int(statHits_.size()) || !rc) return false;
    *rc = statHits_[index].rect;
    return true;
}

const std::wstring& PerfTab::StatHitText(int index) const {
    static const std::wstring empty;
    return index >= 0 && index < int(statHits_.size()) ? statHits_[index].value : empty;
}

bool PerfTab::CopyStatValue(const std::wstring& text) {
    if (!OpenClipboard(hwnd)) return false;
    const HGLOBAL block = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t));
    bool ok = false;
    if (block) {
        if (wchar_t* chars = static_cast<wchar_t*>(GlobalLock(block))) {
            wcscpy_s(chars, text.size() + 1, text.c_str());
            GlobalUnlock(block);
            ok = SetClipboardData(CF_UNICODETEXT, block) != nullptr;   // the clipboard owns the block on success
        }
    }
    if (!ok && block) GlobalFree(block);
    CloseClipboard();
    return ok;
}

bool PerfTab::CopyStatAt(POINT pt) {
    for (size_t i = 0; i < statHits_.size(); ++i) {
        if (!PtInRect(&statHits_[i].rect, pt)) continue;
        if (CopyStatValue(statHits_[i].value)) {
            copiedStatIndex_ = int(i);
            SetTimer(hwnd, kCopyFlashTimer, 500, nullptr);      // the flash fades out by itself
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return true;        // the click was on a value, copied or not: never a device selection
    }
    return false;
}

LRESULT PerfTab::HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        if (rc.right > 0 && rc.bottom > 0) Paint(dc, rc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_SIZE:
        clientHeight_ = HIWORD(lp);
        UpdateScrollbar();
        PlaceScrollbar();
        return 0;
    case WM_VSCROLL: {                // from the scroll bar control of the list on the left
        const int request = LOWORD(wp);
        if (request == SB_LINEUP) SetScroll(scroll_ - 1);
        else if (request == SB_LINEDOWN) SetScroll(scroll_ + 1);
        else if (request == SB_PAGEUP) SetScroll(scroll_ - VisibleItems());
        else if (request == SB_PAGEDOWN) SetScroll(scroll_ + VisibleItems());
        else if (request == SB_THUMBPOSITION || request == SB_THUMBTRACK) SetScroll(HIWORD(wp));
        return 0;
    }
    case WM_MOUSEWHEEL: {
        wheelCarry_ += GET_WHEEL_DELTA_WPARAM(wp);
        const int notches = wheelCarry_ / WHEEL_DELTA;      // wheel up: earlier items
        wheelCarry_ -= notches * WHEEL_DELTA;
        if (notches) SetScroll(scroll_ - notches);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        const POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        if (CopyStatAt(pt)) return 0;               // clicking a value (an address, a figure) copies it
        // Only the list on the left is a click target: the graph and figures on the right must not
        // switch the selected device (the y position alone would land on one).
        if (pt.x >= app_.Scale(210)) return 0;
        const int index = ItemAt(pt.y);
        if (index >= 0 && index != selected_) {
            selected_ = index;
            copiedStatIndex_ = -1;
            SetFocus(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_CONTEXTMENU: {                       // the CPU graph can be split per logical processor
        if (selected_ >= 0 && selected_ < int(items_.size()) && items_[selected_].kind == SeriesCpu) {
            HMENU modes = CreatePopupMenu();
            AppendMenuW(modes, MF_STRING | (app_.cpuPerCore ? 0 : MF_CHECKED), ID_GRAPH_OVERALL, Tr(Str::GraphOverall));
            AppendMenuW(modes, MF_STRING | (app_.cpuPerCore ? MF_CHECKED : 0), ID_GRAPH_PERCORE, Tr(Str::GraphPerCore));
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(modes), Tr(Str::GraphChange));
            TrackPopupMenu(menu, TPM_RIGHTBUTTON, GET_X_LPARAM(lp), GET_Y_LPARAM(lp), 0, hwnd, nullptr);
            DestroyMenu(menu);
        }
        return 0;
    }
    case WM_COMMAND:                              // the choice of the graph mode menu
        if (LOWORD(wp) == ID_GRAPH_OVERALL || LOWORD(wp) == ID_GRAPH_PERCORE) {
            app_.cpuPerCore = LOWORD(wp) == ID_GRAPH_PERCORE;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        return 0;
    case WM_TIMER:
        if (wp == kCopyFlashTimer) {
            KillTimer(hwnd, kCopyFlashTimer);
            copiedStatIndex_ = -1;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_SETCURSOR: {                           // a hand over the values, the arrow everywhere else
        if (LOWORD(lp) != HTCLIENT) break;
        const DWORD pos = GetMessagePos();
        POINT pt{ GET_X_LPARAM(pos), GET_Y_LPARAM(pos) };
        ScreenToClient(hwnd, &pt);
        for (const auto& hit : statHits_)
            if (PtInRect(&hit.rect, pt)) { SetCursor(LoadCursorW(nullptr, IDC_HAND)); return TRUE; }
        break;
    }
    case WM_KEYDOWN: {
        int step = 0;
        if (wp == VK_DOWN) step = 1;
        else if (wp == VK_UP) step = -1;
        else if (wp == VK_NEXT) step = VisibleItems();
        else if (wp == VK_PRIOR) step = -VisibleItems();
        if (!step || items_.empty()) break;
        selected_ = (std::min)(int(items_.size()) - 1, (std::max)(0, selected_ + step));
        MakeSelectionVisible();
        UpdateScrollbar();
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_NCDESTROY:
        DiscardBitmap();
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void PerfTab::EnsureBitmap(HDC reference, int width, int height) {
    if (bitmap_ && bitmapWidth_ == width && bitmapHeight_ == height) return;
    DiscardBitmap();
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;              // top-down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    bitmap_ = CreateDIBSection(reference, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    memoryDc_ = CreateCompatibleDC(reference);
    SelectObject(memoryDc_, bitmap_);
    bitmapWidth_ = width;
    bitmapHeight_ = height;
}

// One small graph per logical processor, like Task Manager's split CPU view: a grid of
// near-square cells, each filled like the big graph and numbered by its core.
void PerfTab::DrawCoreGrid(HDC dc, const RECT& area) {
    const int count = int(cores_.size());
    int columns = int(std::ceil(std::sqrt(double(count))));
    if (columns < 1) columns = 1;
    const int rows = (count + columns - 1) / columns;
    const int gap = app_.Scale(4);
    const int cellWidth = (area.right - area.left - (columns - 1) * gap) / columns;
    const int cellHeight = (area.bottom - area.top - (rows - 1) * gap) / rows;
    const HGDIOBJ oldFont = SelectObject(dc, UiFont(app_));
    for (int i = 0; i < count; ++i) {
        const int column = i % columns, row = i / columns;
        RECT cell{ area.left + column * (cellWidth + gap), area.top + row * (cellHeight + gap),
                   area.left + column * (cellWidth + gap) + cellWidth, area.top + row * (cellHeight + gap) + cellHeight };
        DrawGraph(dc, cell, cores_[i], 1.0f);
        RECT number{ cell.left + app_.Scale(3), cell.top + app_.Scale(2), cell.right, cell.top + app_.Scale(18) };
        SetTextColor(dc, kCpuColor);
        DrawTextW(dc, std::to_wstring(i).c_str(), -1, &number, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    }
    SelectObject(dc, oldFont);
}

// Filled columns like Task Manager's graphs; the newest sample touches the right edge.
void PerfTab::DrawGraph(HDC dc, const RECT& rc, const Series& series, float scale) {
    HBRUSH background = CreateSolidBrush(kGraphBackground);
    FillRect(dc, &rc, background);
    DeleteObject(background);

    const int grid = app_.Scale(12);
    HPEN gridPen = CreatePen(PS_SOLID, 1, kGraphGrid);
    const HGDIOBJ oldPen = SelectObject(dc, gridPen);
    for (int x = rc.right - grid; x > rc.left; x -= grid) { MoveToEx(dc, x, rc.top, nullptr); LineTo(dc, x, rc.bottom); }
    for (int y = rc.bottom - grid; y > rc.top; y -= grid) { MoveToEx(dc, rc.left, y, nullptr); LineTo(dc, rc.right, y); }
    SelectObject(dc, oldPen);
    DeleteObject(gridPen);

    HBRUSH brush = CreateSolidBrush(SeriesColor(series.kind));
    const int width = rc.right - rc.left, height = rc.bottom - rc.top;
    const float step = float(width) / float(kHistory);
    for (int i = 0; i < series.count; ++i) {
        const float value = series.At(i);
        const int column = kHistory - series.count + i;
        const int x0 = rc.left + int(column * step), x1 = rc.left + int((column + 1) * step);
        const int filled = int(value / scale * float(height - 1)) + (value > 0.0f ? 1 : 0);
        RECT bar{ x0, rc.bottom - filled, (std::max)(x1, x0 + 1), rc.bottom };
        FillRect(dc, &bar, brush);
    }
    DeleteObject(brush);
}

void PerfTab::StatsFor(const Series& series, const SysLive& sys, float& scale, std::wstring& headline, std::vector<Stat>& stats) const {
    const auto number = [](unsigned long long value) { return util::GroupThousands(std::to_wstring(value)); };
    stats.clear();
    switch (series.kind) {
    case SeriesMemory: {
        scale = 1.0f;
        const unsigned long long used = sys.physTotal - sys.physAvail;
        const double fraction = sys.physTotal ? double(used) / double(sys.physTotal) : 0.0;
        headline = util::Format(L"{0} ({1})", util::BytesText(used), util::CpuText(fraction));
        stats.push_back({ Str::PerfInUse, headline });
        stats.push_back({ Str::PerfAvailable, util::BytesText(sys.physAvail) });
        stats.push_back({ Str::PerfCommitted, util::Format(L"{0} / {1}", util::BytesText(sys.commit), util::BytesText(sys.commitLimit)) });
        stats.push_back({ Str::PerfCached, util::BytesText(sys.cached) });
        stats.push_back({ Str::PerfPagedPool, util::BytesText(sys.pagedPool) });
        stats.push_back({ Str::PerfNonPagedPool, util::BytesText(sys.nonPagedPool) });
        break;
    }
    case SeriesDisk:
        scale = NiceScale(series.Max());
        headline = util::ByteRateText(series.read + series.write);
        stats.push_back({ Str::PerfActiveTime, util::CpuText(series.active) });
        stats.push_back({ Str::PerfCapacity, util::BytesText(series.capacity) });
        stats.push_back({ Str::PerfRead, util::ByteRateText(series.read) });
        stats.push_back({ Str::PerfWrite, util::ByteRateText(series.write) });
        break;
    case SeriesNetwork:
        scale = NiceScale(series.Max());
        headline = util::BitRateText((std::max)(series.recv, series.send));
        stats.push_back({ Str::PerfIpv4, series.ipv4 });
        stats.push_back({ Str::PerfIpv6, series.ipv6 });
        stats.push_back({ Str::PerfReceive, util::BitRateText(series.recv) });
        stats.push_back({ Str::PerfSend, util::BitRateText(series.send) });
        break;
    default:
        scale = 1.0f;
        headline = util::CpuText(sys.cpu);
        wchar_t ghz[32] = L"";
        if (sys.mhz > 0) swprintf_s(ghz, L"%.2f GHz", sys.mhz / 1000.0);
        stats.push_back({ Str::PerfUtilization, util::CpuText(sys.cpu) });
        stats.push_back({ Str::PerfSpeed, ghz });
        stats.push_back({ Str::PerfProcesses, number(sys.processCount) });
        stats.push_back({ Str::PerfUptime, util::UptimeText(GetTickCount64() / 1000) });
        stats.push_back({ Str::PerfThreads, number(sys.threadCount) });
        stats.push_back({ Str::PerfHandles, number(sys.handleCount) });
        stats.push_back({ Str::PerfLogical, number((std::max)(sys.coreCpu.size(), cores_.size())) });
        break;
    }
}

void PerfTab::Paint(HDC dc, const RECT& rc) {
    statHits_.clear();                              // refilled below, while the values are laid out
    EnsureBitmap(dc, rc.right, rc.bottom);
    HDC mem = memoryDc_;
    const HFONT font = UiFont(app_);
    const HGDIOBJ oldFont = SelectObject(mem, font);
    SetBkMode(mem, TRANSPARENT);

    clientHeight_ = rc.bottom;
    const int count = int(items_.size()), visible = VisibleItems();
    scroll_ = (std::min)((std::max)(0, scroll_), (std::max)(0, count - visible));
    const int leftWidth = app_.Scale(210);
    const int listRight = leftWidth - (count > visible ? ScrollbarWidth() : 0);
    RECT left{ 0, 0, leftWidth, rc.bottom };
    FillRect(mem, &left, GetSysColorBrush(COLOR_BTNFACE));
    RECT right{ leftWidth, 0, rc.right, rc.bottom };
    FillRect(mem, &right, GetSysColorBrush(COLOR_WINDOW));

    static const SysLive empty;
    const SysLive& sys = app_.snap ? app_.snap->sys : empty;

    // ---- left: one entry per device ----
    const int itemHeight = ItemHeight();
    int y = app_.Scale(6);
    for (int i = scroll_; i < count && y < rc.bottom; ++i, y += itemHeight) {
        const Series& series = items_[i];
        RECT item{ app_.Scale(4), y, listRight - app_.Scale(4), y + itemHeight - app_.Scale(4) };
        if (i == selected_) {
            HBRUSH brush = CreateSolidBrush(RGB(204, 232, 255));
            FillRect(mem, &item, brush);
            DeleteObject(brush);
        }
        RECT name{ item.left + app_.Scale(8), item.top + app_.Scale(2), item.right - app_.Scale(8), item.top + app_.Scale(22) };
        SetTextColor(mem, GetSysColor(COLOR_WINDOWTEXT));
        DrawTextW(mem, series.name.c_str(), -1, &name, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        float scale = 1.0f;
        std::wstring headline;
        std::vector<Stat> stats;
        StatsFor(series, sys, scale, headline, stats);
        RECT graph{ item.left + app_.Scale(8), item.top + app_.Scale(26), item.right - app_.Scale(8), item.bottom - app_.Scale(2) };
        DrawGraph(mem, graph, series, scale);
    }

    // ---- right: the selected device ----
    if (selected_ >= 0 && selected_ < int(items_.size())) {
        const Series& series = items_[selected_];
        float scale = 1.0f;
        std::wstring headline;
        std::vector<Stat> stats;
        StatsFor(series, sys, scale, headline, stats);

        const int x0 = leftWidth + app_.Scale(14), x1 = rc.right - app_.Scale(14);
        const int graphBottom = (std::max)(app_.Scale(14) + app_.Scale(60), int(rc.bottom) * 55 / 100);
        RECT graph{ x0, app_.Scale(14), x1, graphBottom };
        if (series.kind == SeriesCpu && app_.cpuPerCore && !cores_.empty()) DrawCoreGrid(mem, graph);
        else DrawGraph(mem, graph, series, scale);

        std::wstring scaleText;
        if (series.kind == SeriesCpu && app_.cpuPerCore && !cores_.empty()) scaleText.clear();
        else switch (series.kind) {
        case SeriesCpu: scaleText = L"100%"; break;
        case SeriesMemory: scaleText = util::BytesText(sys.physTotal); break;
        case SeriesDisk: scaleText = util::ByteRateText(scale); break;
        default: scaleText = util::BitRateText(scale); break;
        }
        RECT scaleRect{ graph.left + app_.Scale(6), graph.top + app_.Scale(4), graph.right - app_.Scale(6), graph.top + app_.Scale(22) };
        SetTextColor(mem, SeriesColor(series.kind));
        DrawTextW(mem, scaleText.c_str(), -1, &scaleRect, DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);

        int textY = graph.bottom + app_.Scale(10);
        RECT title{ x0, textY, x1, textY + app_.Scale(24) };
        SetTextColor(mem, GetSysColor(COLOR_WINDOWTEXT));
        SelectObject(mem, boldFont_ ? boldFont_ : font);
        const std::wstring titleText = series.name + L"    " + headline;
        DrawTextW(mem, titleText.c_str(), -1, &title, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(mem, font);
        textY += app_.Scale(30);

        const int labelWidth = app_.Scale(140), valueWidth = app_.Scale(230), columnWidth = app_.Scale(400), lineHeight = app_.Scale(22);
        for (size_t i = 0; i < stats.size(); ++i) {
            const int column = int(i % 2), line = int(i / 2);
            const int top = textY + line * lineHeight, cx = x0 + column * columnWidth;
            RECT label{ cx, top, cx + labelWidth, top + lineHeight };
            RECT value{ label.right, top, label.right + valueWidth, top + lineHeight };
            if (int(i) == copiedStatIndex_) {        // the flash that says "copied"
                HBRUSH brush = CreateSolidBrush(RGB(204, 232, 255));
                FillRect(mem, &value, brush);
                DeleteObject(brush);
            }
            SetTextColor(mem, RGB(96, 96, 96));
            DrawTextW(mem, Tr(stats[i].label), -1, &label, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
            SetTextColor(mem, GetSysColor(COLOR_WINDOWTEXT));
            DrawTextW(mem, stats[i].value.c_str(), -1, &value, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
            statHits_.push_back({ value, stats[i].value });
        }
    }

    SelectObject(mem, oldFont);
    BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
    paintedSnapshot_ = app_.snapshotCount_;
}
