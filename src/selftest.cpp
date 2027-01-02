// SPDX-FileCopyrightText: 2026 IamFelix1111
// SPDX-License-Identifier: LGPL-3.0-or-later
// selftest.cpp - the scripted check that runs inside Windows Sandbox.
//
//   FastTaskManager.exe --selftest <dir>
//
// Opens the real window, lets it fill with live data, captures every tab to
// <dir>, exercises the grouping logic on a synthetic process list, measures the
// cost of a snapshot and of a list refresh, writes <dir>\report.txt and exits
// with 1 when a check failed.
#include "app.h"
#include "performance.h"
#include "resource.h"
#include "strings.h"
#include "util.h"

#include <wincodec.h>
#include <psapi.h>
#include <filesystem>
#include <fstream>

namespace {

double MillisecondsSince(LONGLONG start) {
    LARGE_INTEGER now{}, frequency{};
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    return double(now.QuadPart - start) * 1000.0 / double(frequency.QuadPart);
}

LONGLONG Now() {
    LARGE_INTEGER value{};
    QueryPerformanceCounter(&value);
    return value.QuadPart;
}

bool SavePng(HBITMAP bitmap, const std::wstring& path) {
    IWICImagingFactory* factory = nullptr;
    IWICBitmap* source = nullptr;
    IWICStream* stream = nullptr;
    IWICBitmapEncoder* encoder = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    IPropertyBag2* properties = nullptr;
    bool ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))
              && SUCCEEDED(factory->CreateBitmapFromHBITMAP(bitmap, nullptr, WICBitmapIgnoreAlpha, &source))
              && SUCCEEDED(factory->CreateStream(&stream))
              && SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))
              && SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))
              && SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache))
              && SUCCEEDED(encoder->CreateNewFrame(&frame, &properties))
              && SUCCEEDED(frame->Initialize(properties))
              && SUCCEEDED(frame->WriteSource(source, nullptr))
              && SUCCEEDED(frame->Commit())
              && SUCCEEDED(encoder->Commit());
    if (properties) properties->Release();
    if (frame) frame->Release();
    if (encoder) encoder->Release();
    if (stream) stream->Release();
    if (source) source->Release();
    if (factory) factory->Release();
    return ok;
}

// A made-up process list with the situations the grouping has to get right.
int CheckGrouping(std::wstring& log) {
    int failures = 0;
    auto expect = [&](bool ok, PCWSTR what) {
        log += ok ? L"ok   " : L"FAIL ";
        log += what;
        log += L"\n";
        if (!ok) ++failures;
    };

    LiveSnapshot fake;
    auto add = [&](ULONG_PTR pid, ULONG_PTR parent, LONGLONG created, PCWSTR name, PCWSTR path) {
        ProcRow p;
        p.key.pid = pid;
        p.key.createTime = created;
        p.parentPid = parent;
        p.name = name;
        p.path = path ? path : L"";
        fake.procs.push_back(p);
        return int(fake.procs.size()) - 1;
    };
    add(0, 0, 0, L"System Idle Process", nullptr);
    const int browser = add(1000, 500, 1000, L"browser.exe", L"C:\\App\\browser.exe");
    const int renderer = add(1001, 1000, 1001, L"browser.exe", L"C:\\App\\browser.exe");
    const int crashpad = add(1002, 1000, 1002, L"crashpad.exe", L"C:\\App\\crashpad.exe");   // another image, child of an app
    const int host1 = add(1100, 600, 1100, L"svchost.exe", L"C:\\Windows\\System32\\svchost.exe");
    const int host2 = add(1101, 600, 1101, L"svchost.exe", L"C:\\Windows\\System32\\svchost.exe");
    const int node1 = add(1200, 700, 1200, L"node.exe", L"C:\\Tools\\node.exe");
    const int node2 = add(1201, 700, 1201, L"node.exe", L"C:\\Tools\\node.exe");
    const int orphan = add(1300, 999, 1300, L"tool.exe", L"C:\\Tools\\tool.exe");                // parent is gone
    const int reused = add(1003, 1200, 900, L"old.exe", L"C:\\Tools\\old.exe");                  // "parent" is younger: PID was reused
    AppWindow window;
    window.pid = 1000;
    window.title = L"Test";
    fake.windows.push_back(window);

    GroupingInput input;
    input.snap = &fake;
    input.friendlyName = [&](int index) { return util::ExeBaseName(fake.procs[index].name.c_str()); };
    input.serviceNames = [](ULONG_PTR pid) { return pid == 1100 ? L"A, B" : pid == 1101 ? L"C" : L""; };
    const std::vector<ProcGroup> groups = BuildProcessGroups(input);

    auto groupOf = [&](int index) { for (size_t g = 0; g < groups.size(); ++g) for (int member : groups[g].procs) if (member == index) return int(g); return -1; };
    expect(groups.size() == 6, L"synthetic list yields six rows (browser, svchost x2, node, tool, old)");
    const int app = groupOf(browser);
    expect(app >= 0 && groups[app].category == CatApp && groupOf(renderer) == app && groupOf(crashpad) == app && groups[app].procs.size() == 3,
           L"a window makes an app; its window-less children join its row");
    expect(groupOf(host1) >= 0 && groupOf(host1) != groupOf(host2) && groups[groupOf(host1)].serviceHost && groups[groupOf(host1)].displayName == util::Format(Tr(Str::ServiceHost), L"A, B"),
           L"every svchost is its own row, named after its services");
    expect(groups[groupOf(host1)].category == CatWindows, L"system images are Windows processes");
    expect(groupOf(node1) >= 0 && groupOf(node1) == groupOf(node2) && groups[groupOf(node1)].category == CatBackground && groups[groupOf(node1)].procs.size() == 2,
           L"instances of one image share a background row");
    expect(groupOf(orphan) >= 0 && groupOf(orphan) != groupOf(node1) && groups[groupOf(orphan)].category == CatBackground, L"a process whose parent is gone is a background process");
    expect(groupOf(reused) >= 0 && groupOf(reused) != groupOf(node1), L"a PID that was reused does not make a child of the new owner");
    expect(groupOf(0) < 0, L"System Idle Process is not listed");
    int members = 0;
    for (const auto& g : groups) members += int(g.procs.size());
    expect(members == int(fake.procs.size()) - 1, L"every other process is in exactly one row");

    fake.procs[node1].cpu = 0.1;
    fake.procs[node2].cpu = 0.5;
    const std::function<std::wstring(int)> none;
    expect(CompareProcRows(fake, node1, node2, 2, none) < 0, L"rows compare by CPU");
    fake.procs[node2].suspended = true;
    expect(CompareProcRows(fake, node1, node2, 1, none) < 0, L"rows compare by status");
    expect(CompareProcRows(fake, node1, node2, 0, none) < 0, L"rows with the same name keep a stable order");

    expect(util::MemoryText(51000000) == L"48.6 MB" && util::MemoryText(225000000) == L"215 MB", L"memory is formatted like Task Manager (48.6 MB, 215 MB)");
    expect(util::CpuText(0.034) == L"3%" && util::GroupThousands(L"1234567") == L"1,234,567", L"percent and thousands formatting");
    return failures;
}

} // namespace

bool App::CaptureToPng(HWND window, const std::wstring& path) {
    RECT bounds{};
    GetWindowRect(window, &bounds);
    const int width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
    if (width <= 0 || height <= 0) return false;

    HDC screen = GetDC(nullptr);
    HDC memory = CreateCompatibleDC(screen);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    const HGDIOBJ old = SelectObject(memory, bitmap);
    RedrawWindow(window, nullptr, nullptr, RDW_UPDATENOW | RDW_ALLCHILDREN | RDW_ERASENOW);
    constexpr UINT kRenderFullContent = 0x00000002;   // PW_RENDERFULLCONTENT: themed, DWM-composed children included
    if (!PrintWindow(window, memory, kRenderFullContent)) BitBlt(memory, 0, 0, width, height, screen, bounds.left, bounds.top, SRCCOPY);
    GdiFlush();
    const bool ok = SavePng(bitmap, path);
    SelectObject(memory, old);
    DeleteObject(bitmap);
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    return ok;
}

namespace {

std::wstring Num2(double value) {
    wchar_t text[32];
    swprintf_s(text, L"%.2f", value);
    return text;
}

std::string ToUtf8(const std::wstring& text) {
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), int(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), int(text.size()), out.data(), size, nullptr, nullptr);
    return out;
}

// Simulated input: the very messages a mouse click produces, so the real handlers run.
void ClickAt(HWND target, int x, int y) {
    const LPARAM pos = MAKELPARAM(x, y);
    SendMessageW(target, WM_LBUTTONDOWN, MK_LBUTTON, pos);
    SendMessageW(target, WM_LBUTTONUP, 0, pos);
}

void ClickHeaderColumn(HWND list, int column) {
    const HWND header = ListView_GetHeader(list);
    RECT rc{};
    if (header && Header_GetItemRect(header, column, &rc)) ClickAt(header, (rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2);
}

int GroupRowOfPid(const App& app, ULONG_PTR pid) {
    for (size_t i = 0; i < app.rows.size(); ++i) {
        const ProcListRow& r = app.rows[i];
        if (r.kind != ProcRowGroup) continue;
        for (int member : app.groups[r.group].procs) if (app.snap->procs[member].key.pid == pid) return int(i);
    }
    return -1;
}

int ServiceHostRow(const App& app) {
    for (size_t i = 0; i < app.rows.size(); ++i) {
        const ProcListRow& r = app.rows[i];
        if (r.kind != ProcRowGroup) continue;
        const ULONG_PTR pid = app.snap->procs[app.groups[r.group].procs.front()].key.pid;
        for (const auto& service : app.services) if (service.pid == pid && service.state == SERVICE_RUNNING) return int(i);
    }
    return -1;
}

// A copy of the current snapshot with one more process in front of the others, so that every
// process index moves: what really happens whenever a process starts or ends.
std::unique_ptr<LiveSnapshot> ShiftedCopy(const LiveSnapshot& snap) {
    auto copy = std::make_unique<LiveSnapshot>(snap);
    ProcRow extra;
    extra.key.pid = 0x7ffffffe;
    extra.key.createTime = 1;
    extra.name = L"index-shift.exe";
    copy->procs.insert(copy->procs.begin() + (copy->procs.empty() ? 0 : 1), extra);
    return copy;
}

void SelectRow(HWND list, int row) {
    ListView_SetItemState(list, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    if (row >= 0) ListView_SetItemState(list, row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
}

// A popup of this thread that is being shown: a context menu ("#32768") or a dialog ("#32770").
HWND FindThreadWindow(const wchar_t* className) {
    struct Ctx {
        const wchar_t* cls;
        HWND found;
    } ctx{ className, nullptr };
    EnumThreadWindows(GetCurrentThreadId(), [](HWND w, LPARAM p) -> BOOL {
        auto* c = reinterpret_cast<Ctx*>(p);
        wchar_t name[64]{};
        if (GetClassNameW(w, name, ARRAYSIZE(name)) && !wcscmp(name, c->cls)) {
            c->found = w;
            return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
    return ctx.found;
}

} // namespace

// Driven by a 250 ms timer; returns 1 when the test is over.
int App::SelfTestTick() {
    const int step = selfTestStep_++;
    Trace(L"selftest step " + std::to_wstring(step) + L", snapshots so far " + std::to_wstring(snapshotCount_));
    static int snapshotsAt39 = 0;                      // for the "one snapshot per interval" check at the end
    static int snapshotsAt14 = 0, paintedAt14 = 0;     // for the Performance page repaint check at step 18
    auto note = [&](bool ok, const std::wstring& what) {
        selfTestLog_ += ok ? L"ok   " : L"FAIL ";
        selfTestLog_ += what;
        selfTestLog_ += L"\n";
        if (!ok) ++selfTestFailures_;
    };
    auto info = [&](const std::wstring& line) { selfTestLog_ += std::wstring(L"     ") + line + L"\n"; };
    const std::wstring dir = options.selfTestDir.back() == L'\\' ? options.selfTestDir : options.selfTestDir + L"\\";

    switch (step) {
    case 0: {
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        info(util::Format(L"elevated={0}, window dpi={1}, work area {2} x {3}, update speed {4}", elevated ? L"yes" : L"no", std::to_wstring(dpi),
                          std::to_wstring(work.right - work.left), std::to_wstring(work.bottom - work.top)) + L", " + std::to_wstring(updateSpeed.load()));
        note(firstFrameMs_ < 3000, L"window painted " + std::to_wstring(firstFrameMs_) + L" ms after process start");
        return 0;
    }
    case 9: {                                      // the Processes tab has had time to fill and load icons
        note(snap != nullptr, std::wstring(L"a live snapshot arrived ") + std::to_wstring(firstDataMs_) + L" ms after process start");
        if (!snap) {
            selfTestLog_ += L"FAIL no snapshot arrived within 2.25 s (see trace.txt)\nRESULT: FAILED\n";
            ++selfTestFailures_;
            std::ofstream report(std::filesystem::path(dir + L"report.txt"), std::ios::binary);
            report << ToUtf8(selfTestLog_);
            std::ofstream result(std::filesystem::path(dir + L"result.txt"), std::ios::binary);
            result << "FAILED\n";
            DestroyWindow(hwnd);
            return 1;
        }
        int categories[3] = { 0, 0, 0 };
        for (const auto& g : groups) ++categories[g.category];
        info(util::Format(L"{0} processes in {1} rows: {2} apps, {3} background processes, {4} Windows processes; {5} application windows",
                          std::to_wstring(snap->procs.size()), std::to_wstring(rows.size()), std::to_wstring(categories[CatApp]),
                          std::to_wstring(categories[CatBackground]), std::to_wstring(categories[CatWindows]), std::to_wstring(snap->windows.size())));
        note(ListView_GetItemCount(hwndProc) == int(rows.size()), L"the list shows exactly the built rows");
        int headers = 0;                                    // each group header names its category, with the count where Task Manager shows one
        bool headerTextOk = true;
        std::unordered_set<std::wstring> headerTexts;
        for (size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].kind != ProcRowHeader) continue;
            ++headers;
            const std::wstring text = ProcCellText(int(i), 0);
            if (rows[i].group == CatWindows ? text != Tr(Str::GroupWindows) : text.find(std::to_wstring(rows[i].proc)) == std::wstring::npos) headerTextOk = false;
            headerTexts.insert(text);
        }
        note(headerTextOk && int(headerTexts.size()) == headers, L"the group headers name their categories (" + std::to_wstring(headers) + L" groups)");
        int columnsWidth = 0;                               // the name column fills the window, like Task Manager
        RECT listRect{};
        GetClientRect(hwndProc, &listRect);
        for (int column = 0; column < 5; ++column) columnsWidth += ListView_GetColumnWidth(hwndProc, column);
        note(columnsWidth - listRect.right <= 2 && listRect.right - columnsWidth <= 2, L"the columns of the Processes list fill the width of the window");
        int covered = 0;
        for (const auto& g : groups) covered += int(g.procs.size());
        note(covered == int(snap->procs.size()) - 1, L"every process except System Idle is in exactly one row");
        int loaded = 0, icons = 0;
        for (const auto& entry : pathMeta) {
            if (entry.second.loaded) ++loaded;
            if (entry.second.iconIndex != I_IMAGENONE) ++icons;
        }
        size_t users = 0;
        for (const auto& entry : keyMeta) if (entry.second.loaded && !entry.second.user.empty()) ++users;
        info(util::Format(L"icons/descriptions loaded for {0} of {1} images ({2} have an icon); user names known for {3} processes",
                          std::to_wstring(loaded), std::to_wstring(pathMeta.size()), std::to_wstring(icons), std::to_wstring(users)));
        note(CaptureToPng(hwnd, dir + L"processes.png"), L"captured processes.png");
        note(hwndEndTask && IsWindowVisible(hwndEndTask), L"the Processes page shows the End task button in the bottom right corner");
        return 0;
    }
    case 10:
        ShowTab(Tab::Details);
        return 0;
    case 13:
        note(snap && ListView_GetItemCount(hwndDetails) == int(snap->procs.size()), L"Details lists every process instance");
        note(CaptureToPng(hwnd, dir + L"details.png"), L"captured details.png");
        if (snap && !detailRows.empty()) {
            const auto sortedMatches = [&](bool ascending) {
                for (int i = 1; i < int(detailRows.size()); ++i) {
                    const int c = CompareStringOrdinal(snap->procs[detailRows[i - 1]].name.c_str(), -1, snap->procs[detailRows[i]].name.c_str(), -1, TRUE);
                    if (ascending ? c > 2 : c < 2) return false;      // ascending wants <=, descending >=
                }
                return true;
            };
            ClickHeaderColumn(hwndDetails, 0);                 // Name is the default column, so the first click reverses it
            const bool firstPass = sortedMatches(detailSortAsc);
            ClickHeaderColumn(hwndDetails, 0);
            const bool secondPass = sortedMatches(detailSortAsc);
            note(firstPass && secondPass, L"clicking the Name header sorts the Details list by name and reverses it on the next click");
        }
        return 0;
    case 14:
        ShowTab(Tab::Performance);
        snapshotsAt14 = snapshotCount_;                 // the page must repaint when new data arrives while it is visible
        paintedAt14 = perf ? perf->PaintedSnapshot() : 0;
        return 0;
    case 17: {                                      // the list of devices on the left scrolls when it must
        const int items = perf ? perf->ItemCount() : 0, visible = perf ? perf->VisibleItemCount() : 0;
        if (perf && items > visible) {
            SendMessageW(perf->hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0, -WHEEL_DELTA), 0);
            const int first = perf->FirstVisibleItem();
            CaptureToPng(hwnd, dir + L"performance-scrolled.png");
            SendMessageW(perf->hwnd, WM_VSCROLL, MAKEWPARAM(SB_THUMBPOSITION, 0), 0);
            note(first == 1 && perf->FirstVisibleItem() == 0,
                 L"the device list on the left scrolls by wheel and scroll bar (" + std::to_wstring(items) + L" devices, " + std::to_wstring(visible) + L" fit)");
            SendMessageW(perf->hwnd, WM_VSCROLL, MAKEWPARAM(SB_THUMBPOSITION, items - visible), 0);
            const int bottom = perf->FirstVisibleItem();
            if (snap) ApplySnapshot(ShiftedCopy(*snap));   // a new snapshot must not scroll back to the selection
            note(perf->FirstVisibleItem() == bottom, L"a snapshot keeps the device list scrolled where it was");
            SendMessageW(perf->hwnd, WM_VSCROLL, MAKEWPARAM(SB_THUMBPOSITION, 0), 0);
        } else {
            note(items > 0, L"all " + std::to_wstring(items) + L" devices fit into the list on the left, nothing to scroll");
        }
        if (perf && items > 0) {                        // the graph area on the right is not a click target
            const int was = perf->SelectedItem();
            RECT prc{};
            GetClientRect(perf->hwnd, &prc);
            const int rowY = Scale(6) + Scale(78) / 2;  // the middle of the first device
            SendMessageW(perf->hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM((prc.right + Scale(210)) / 2, rowY));
            const bool rightInert = perf->SelectedItem() == was;
            SendMessageW(perf->hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(Scale(100), Scale(6) + Scale(78) + Scale(78) / 2));
            const bool leftSelects = perf->SelectedItem() == (items > 1 ? 1 : 0);
            note(rightInert && leftSelects, L"clicking the graph area does not change the selected device; clicking a device on the left does");
        }
        return 0;
    }
    case 18:
        note(CaptureToPng(hwnd, dir + L"performance.png"), L"captured performance.png");
        note(perf && perf->PaintedSnapshot() > paintedAt14 && snapshotCount_ > snapshotsAt14 && perf->PaintedSnapshot() >= snapshotCount_ - 1,
             L"every new snapshot repaints the visible Performance page (painted " + std::to_wstring(perf ? perf->PaintedSnapshot() : 0)
             + L" of " + std::to_wstring(snapshotCount_) + L" snapshots)");
        if (perf && snap) {                                     // every logical processor has its own sample
            const int cores = perf->CoreCount();
            note(cores == int(snap->sys.coreCpu.size()) && cores > 0,
                 L"every logical processor has its own CPU sample (" + std::to_wstring(cores) + L" cores)");
            SendMessageW(perf->hwnd, WM_COMMAND, MAKEWPARAM(ID_GRAPH_PERCORE, 0), 0);
            note(cpuPerCore && CaptureToPng(hwnd, dir + L"performance-cores.png"), L"the CPU graph splits into one small graph per logical processor; captured performance-cores.png");
            SendMessageW(perf->hwnd, WM_COMMAND, MAKEWPARAM(ID_GRAPH_OVERALL, 0), 0);
            note(!cpuPerCore, L"and back to the overall utilization graph");
        }
        if (perf && perf->StatHitCount() > 0) {                 // clicking a value copies it to the clipboard
            int hit = -1;
            for (int i = 0; i < perf->StatHitCount() && hit < 0; ++i)
                if (!perf->StatHitText(i).empty()) hit = i;
            RECT rc{};
            if (hit >= 0 && perf->StatHitRect(hit, &rc)) {
                const int was = perf->SelectedItem();
                SendMessageW(perf->hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM((rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2));
                std::wstring clipboardText;
                if (OpenClipboard(hwnd)) {
                    if (const HANDLE data = GetClipboardData(CF_UNICODETEXT)) {
                        if (const wchar_t* chars = static_cast<const wchar_t*>(GlobalLock(data))) {
                            clipboardText = chars;
                            GlobalUnlock(data);
                        }
                    }
                    CloseClipboard();
                }
                note(clipboardText == perf->StatHitText(hit) && perf->SelectedItem() == was,
                     L"clicking a value on the right copies it to the clipboard and leaves the selected device alone");
            }
        }
        return 0;
    case 19:
        ShowTab(Tab::Services);
        return 0;
    case 22:
        note(!services.empty(), std::wstring(L"the service list arrived (") + std::to_wstring(services.size()) + L" services)");
        note(CaptureToPng(hwnd, dir + L"services.png"), L"captured services.png");
        return 0;
    case 23: {
        ShowTab(Tab::Processes);
        Snapshotter snapshotter;
        double captureMs = 0.0;
        constexpr int kRuns = 12;
        for (int i = 0; i < kRuns; ++i) {
            const LONGLONG started = Now();
            snapshotter.Capture();
            if (i >= 2) captureMs += MillisecondsSince(started);     // the first calls warm up
        }
        captureMs /= kRuns - 2;
        const LONGLONG t1 = Now();
        for (int i = 0; i < 20; ++i) BuildProcessRows();
        const double buildMs = MillisecondsSince(t1) / 20.0;
        const LONGLONG t2 = Now();
        for (int i = 0; i < 10; ++i) UpdateProcessList();
        const double refreshMs = MillisecondsSince(t2) / 10.0;
        SendMessageW(hwndProc, WM_SETREDRAW, FALSE, 0);         // the same update with painting switched off
        const LONGLONG t3 = Now();
        for (int i = 0; i < 10; ++i) UpdateProcessList();
        const double updateMs = MillisecondsSince(t3) / 10.0;
        SendMessageW(hwndProc, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(hwndProc, nullptr, FALSE);
        info(L"one snapshot " + Num2(captureMs) + L" ms; rebuild rows " + Num2(buildMs) + L" ms; list update " + Num2(updateMs)
             + L" ms; the same with repainting the visible rows " + Num2(refreshMs) + L" ms");
        note(captureMs < 50.0, L"a snapshot costs less than 50 ms");
        note(updateMs < 4.0, L"updating the list costs less than 4 ms");
        note(refreshMs < 50.0, L"a full refresh with repaint stays far below the update interval");
        const auto firstSelectable = [&] {
            for (int i = 0; i < int(rows.size()); ++i) if (rows[i].kind != ProcRowHeader) return i;
            return -1;
        };
        const int scrollTest = firstSelectable();
        if (scrollTest >= 0) {
            SelectRow(hwndProc, scrollTest);
            ListView_Scroll(hwndProc, 0, 6000);            // scroll the selected row out of sight
            const int topBefore = ListView_GetTopIndex(hwndProc);
            UpdateProcessList();                           // same row count ...
            const int topSame = ListView_GetTopIndex(hwndProc);
            if (snap) ApplySnapshot(ShiftedCopy(*snap));   // ... and a changed row count, which is what used to pull the list back
            const int topChanged = ListView_GetTopIndex(hwndProc);
            const int selectedStill = ListView_GetNextItem(hwndProc, -1, LVNI_SELECTED);
            const int perPage = ListView_GetCountPerPage(hwndProc);
            note(topSame == topBefore && topChanged >= topBefore - 2
                     && (selectedStill < 0 || selectedStill < topChanged - 1 || selectedStill > topChanged + perPage + 1),
                 L"updates keep the scroll position, also when the row count changes; the selection stays (top "
                 + std::to_wstring(topBefore) + L" -> " + std::to_wstring(topSame) + L" -> " + std::to_wstring(topChanged)
                 + L", selected " + std::to_wstring(selectedStill) + L", page " + std::to_wstring(perPage) + L")");
            ListView_Scroll(hwndProc, 0, -6000);
        }
        selfTestFailures_ += CheckGrouping(selfTestLog_);
        return 0;
    }
    // ---- interaction: the messages and commands real input produces -------------
    case 24: {
        ClickHeaderColumn(hwndProc, 2);                     // a numeric column starts with the strongest value
        bool ordered = procSortCol == 2 && !procSortAsc;
        double last[3] = { 1e9, 1e9, 1e9 };
        for (const auto& r : rows) {
            if (r.kind != ProcRowGroup) continue;
            const int category = groups[r.group].category;
            if (groupView[r.group].cpu > last[category] + 1e-9) ordered = false;
            last[category] = groupView[r.group].cpu;
        }
        note(ordered, L"clicking the CPU header sorts every group by CPU, strongest first");
        note(CaptureToPng(hwnd, dir + L"sorted-cpu.png"), L"captured sorted-cpu.png");
        // A real application for the steps below; the program itself ends it again.
        wchar_t command[] = L"notepad.exe";
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        const BOOL started = CreateProcessW(nullptr, command, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi);
        if (started) {
            selfTestProc_ = pi.hProcess;
            selfTestPid_ = pi.dwProcessId;
            CloseHandle(pi.hThread);
        }
        note(started != FALSE, L"started notepad.exe as a test application");
        return 0;
    }
    case 25: case 26: case 27: case 28: case 29:
        return 0;                                           // one update interval
    case 30: {
        const int row = GroupRowOfPid(*this, selfTestPid_);
        note(row >= 0 && groups[rows[row].group].category == CatApp, L"a process with a window of its own is listed under Apps");
        note(CaptureToPng(hwnd, dir + L"apps.png"), L"captured apps.png");
        // expand the first group with several processes by clicking its chevron
        int target = -1;
        for (size_t i = 0; i < rows.size(); ++i) if (rows[i].kind == ProcRowGroup && groups[rows[i].group].procs.size() > 1) { target = int(i); break; }
        RECT cell{};
        if (target >= 0) ListView_EnsureVisible(hwndProc, target, FALSE);
        if (target >= 0 && ListView_GetSubItemRect(hwndProc, target, 0, LVIR_BOUNDS, &cell)) ClickAt(hwndProc, cell.left + Scale(8), (cell.top + cell.bottom) / 2);
        int children = 0;
        for (int i = target + 1; target >= 0 && i < int(rows.size()) && rows[i].kind == ProcRowChild; ++i) ++children;
        note(target >= 0 && expanded.count(groups[rows[target].group].key) && children == int(groups[rows[target].group].procs.size()),
             L"clicking a chevron expands the group and lists its processes beneath it");
        note(CaptureToPng(hwnd, dir + L"expanded.png"), L"captured expanded.png");
        int child = -1;                                    // a selected child process survives new process indexes
        for (int i = target + 1; target >= 0 && i < int(rows.size()) && rows[i].kind == ProcRowChild; ++i) if (child < 0) child = i;
        if (child >= 0 && snap) {
            SelectRow(hwndProc, child);
            const auto before = SelectedProcKeys();
            ApplySnapshot(ShiftedCopy(*snap));
            const auto after = SelectedProcKeys();
            note(before.size() == 1 && after.size() == 1 && after.front() == before.front(),
                 L"a new snapshot that shifts the process indexes keeps the selected child process selected");
        }
        return 0;
    }
    case 31: {
        // "Go to service(s)" is offered exactly for a process that hosts running services
        const int serviceRow = ServiceHostRow(*this);
        int plainRow = -1;
        for (size_t i = 0; i < rows.size() && plainRow < 0; ++i) {
            if (rows[i].kind != ProcRowGroup || groups[rows[i].group].category == CatWindows) continue;
            const ULONG_PTR pid = snap->procs[groups[rows[i].group].procs.front()].key.pid;
            bool hosts = false;
            for (const auto& service : services) if (service.pid == pid && service.state == SERVICE_RUNNING) hosts = true;
            if (!hosts) plainRow = int(i);
        }
        SelectRow(hwndProc, plainRow);
        HMENU menu = plainRow >= 0 ? BuildProcContextMenu(plainRow) : nullptr;
        const UINT plainFlags = menu ? GetMenuState(menu, ID_CTX_GO_SERVICES, MF_BYCOMMAND) : 0xFFFFFFFFu;
        const int plainCount = menu ? GetMenuItemCount(menu) : 0;
        if (menu) DestroyMenu(menu);
        SelectRow(hwndProc, serviceRow);
        menu = serviceRow >= 0 ? BuildProcContextMenu(serviceRow) : nullptr;
        const UINT serviceFlags = menu ? GetMenuState(menu, ID_CTX_GO_SERVICES, MF_BYCOMMAND) : 0xFFFFFFFFu;
        if (menu) DestroyMenu(menu);
        note(serviceRow >= 0 && !(serviceFlags & MF_GRAYED) && plainRow >= 0 && plainCount >= 8 && (plainFlags & MF_GRAYED),
             L"the context menu enables \"Go to service(s)\" exactly for a service host");
        return 0;
    }
    case 32: {
        const int serviceRow = ServiceHostRow(*this);
        ULONG_PTR pid = 0;
        if (serviceRow >= 0) pid = snap->procs[groups[rows[serviceRow].group].procs.front()].key.pid;
        SelectRow(hwndProc, serviceRow);
        OnCommand(ID_CTX_GO_DETAILS);
        int detail = ListView_GetNextItem(hwndDetails, -1, LVNI_SELECTED);
        note(tab == Tab::Details && detail >= 0 && detailRows[detail] < int(snap->procs.size()) && snap->procs[detailRows[detail]].key.pid == pid,
             L"\"Go to details\" opens the Details tab with that process selected");
        note(!IsWindowVisible(hwndEndTask), L"the End task button is hidden on the other pages");
        ShowTab(Tab::Processes);
        SelectRow(hwndProc, serviceRow);
        OnCommand(ID_CTX_GO_SERVICES);
        const auto chosen = SelectedServices();
        bool all = !chosen.empty();
        for (const auto& service : chosen) if (service.pid != pid) all = false;
        note(tab == Tab::Services && all, L"\"Go to service(s)\" opens the Services tab with that host's services selected");
        UpdateServiceList();                               // what every refresh of the service list does
        const auto kept = SelectedServices();
        note(!chosen.empty() && kept.size() == chosen.size(), L"refreshing the Services list keeps the selected services selected");
        return 0;
    }
    case 33: {
        SelectDetailsByPid(selfTestPid_);
        const int detail = ListView_GetNextItem(hwndDetails, -1, LVNI_SELECTED);
        note(tab == Tab::Details && detail >= 0 && detailRows[detail] < int(snap->procs.size()) && snap->procs[detailRows[detail]].key.pid == selfTestPid_,
             L"Notepad is selected in the Details tab");
        if (snap) {                                        // and it stays selected when the process indexes move
            ApplySnapshot(ShiftedCopy(*snap));
            const auto keys = SelectedProcKeys();
            note(keys.size() == 1 && keys.front().pid == selfTestPid_, L"a new snapshot that shifts the process indexes keeps Notepad selected in the Details tab");
        }
        OnCommand(ID_CTX_PRIORITY_FIRST + 1);              // High
        return 0;
    }
    case 34: {
        note(selfTestProc_ && GetPriorityClass(selfTestProc_) == HIGH_PRIORITY_CLASS, L"the context menu sets the priority class (High)");
        OnCommand(ID_CTX_PRIORITY_FIRST + 3);              // Normal
        return 0;
    }
    case 35: {
        note(selfTestProc_ && GetPriorityClass(selfTestProc_) == NORMAL_PRIORITY_CLASS, L"the priority class is back to Normal");
        SendMessageW(hwndEndTask, BM_CLICK, 0, 0);         // Notepad owns a window, so it is asked to close
        return 0;
    }
    case 36: case 37:
        return 0;                                           // time for WM_CLOSE to do its work
    case 38:
        note(selfTestProc_ && WaitForSingleObject(selfTestProc_, 0) == WAIT_OBJECT_0, L"the End task button closed Notepad");
        return 0;
    case 39: {
        snapshotsAt39 = snapshotCount_;                 // from here to the end no step feeds snapshots of its own
        OnCommand(ID_VIEW_SPEED_HIGH);
        OnCommand(ID_OPT_ONTOP);
        HMENU view = nullptr;                               // whichever sub-menu holds the update speeds
        const HMENU bar = GetMenu(hwnd);
        for (int i = 0; bar && i < GetMenuItemCount(bar); ++i) {
            const HMENU sub = GetSubMenu(bar, i);
            if (sub && GetMenuState(sub, ID_VIEW_SPEED_HIGH, MF_BYCOMMAND) != 0xFFFFFFFFu) view = sub;
        }
        const UINT checked = view ? GetMenuState(view, ID_VIEW_SPEED_HIGH, MF_BYCOMMAND) : 0xFFFFFFFFu;
        note(updateSpeed == 3 && (checked & MF_CHECKED), L"the View menu sets the update speed and shows the check mark");
        note(GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST, L"\"Always on top\" moves the window into the top-most band");
        OnCommand(ID_VIEW_SPEED_NORMAL);
        OnCommand(ID_OPT_ONTOP);
        note(updateSpeed == 2 && !(GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST), L"both switch back off the same way");
        return 0;
    }
    case 40: {
        const auto clickTab = [&](int wanted) {
            for (int x = 0; x < 800; x += 2) {
                if (TabHitTest(x) != wanted) continue;
                ClickAt(hwndTabs, x + 1, Scale(16));
                return true;
            }
            return false;
        };
        const bool clicked = clickTab(int(Tab::Services));
        const bool switched = tab == Tab::Services;
        clickTab(int(Tab::Processes));
        OnCommand(ID_ACC_NEXT_TAB);
        const bool next = tab == Tab::Performance;
        OnCommand(ID_ACC_PREV_TAB);
        note(clicked && switched && tab == Tab::Processes, L"clicking a tab in the strip shows that page");
        note(next && tab == Tab::Processes, L"Ctrl+Tab and Ctrl+Shift+Tab step through the pages");
        return 0;
    }
    case 41: {
        SelectRow(hwndProc, -1);
        note(!IsWindowEnabled(hwndEndTask), L"the End task button is disabled while nothing is selected");
        const auto nextSelectable = [&](int from, int dir) {
            for (int i = from + dir; i >= 0 && i < int(rows.size()); i += dir) if (rows[i].kind != ProcRowHeader) return i;
            return -1;
        };
        // down to the end of the list, up again to the top: every press lands on the next selectable row
        int headersCrossed = 0;
        bool ok = true;
        const auto press = [&](WPARAM key, int dir) {
            const int before = ListView_GetNextItem(hwndProc, -1, LVNI_SELECTED);
            const int wanted = nextSelectable(before, dir);
            OnProcKeyDown(key);
            if (ListView_GetNextItem(hwndProc, -1, LVNI_SELECTED) != wanted || ListView_GetSelectedCount(hwndProc) != 1) ok = false;
            if (wanted > before + 1 || wanted < before - 1) ++headersCrossed;      // a header was skipped (before = -1 on the first press)
        };
        for (int i = 0; ok && i < 200 && nextSelectable(ListView_GetNextItem(hwndProc, -1, LVNI_SELECTED), 1) >= 0; ++i) press(VK_DOWN, 1);
        for (int i = 0; ok && i < 200 && nextSelectable(ListView_GetNextItem(hwndProc, -1, LVNI_SELECTED), -1) >= 0; ++i) press(VK_UP, -1);
        const int top = ListView_GetNextItem(hwndProc, -1, LVNI_SELECTED);
        OnProcKeyDown(VK_UP);                               // nothing above the first row: the selection stays
        ok = ok && top == nextSelectable(-1, 1) && ListView_GetNextItem(hwndProc, -1, LVNI_SELECTED) == top && headersCrossed > 0;
        note(IsWindowEnabled(hwndEndTask), L"the End task button is enabled once a row is selected");
        const bool shiftDown = GetKeyState(VK_SHIFT) < 0;   // then the keys extend the selection instead, which cannot be simulated here
        note(ok || shiftDown, L"the arrow keys walk the whole list down and up, skipping the group headers (" + std::to_wstring(headersCrossed)
             + L" headers crossed" + (shiftDown ? L"; Shift is down in this session, check skipped" : L"") + L")");
        return 0;
    }
    case 42: {
        OnCommand(ID_VIEW_SPEED_PAUSED);
        const int paused = int(updateSpeed);
        OnCommand(ID_VIEW_SPEED_NORMAL);
        note(paused == 0 && updateSpeed == 2, L"the update can be paused and resumed");
        return 0;
    }
    case 43:
        if (selfTestProc_) {                                // nothing started here may outlive the test
            if (WaitForSingleObject(selfTestProc_, 0) != WAIT_OBJECT_0) TerminateProcess(selfTestProc_, 0);
            CloseHandle(selfTestProc_);
            selfTestProc_ = nullptr;
        }
        return 0;
    // ---- popups: shown modally; the next timer tick runs inside their message loop ----
    case 44:
        SelectRow(hwndProc, GroupRowOfPid(*this, GetCurrentProcessId()));   // our own row: the menu pops up where the real cursor is
        PostMessageW(hwndProc, WM_CONTEXTMENU, WPARAM(hwndProc), 0);
        return 0;
    case 45: {
        const HWND popup = FindThreadWindow(L"#32768");
        note(popup && CaptureToPng(popup, dir + L"context-menu.png"), L"the context menu is shown; captured context-menu.png");
        PostMessageW(hwnd, WM_CANCELMODE, 0, 0);           // closes the menu
        return 0;
    }
    case 46:
        PostMessageW(hwnd, WM_COMMAND, ID_FILE_RUN, 0);
        return 0;
    case 47: {
        const HWND dialog = FindThreadWindow(L"#32770");
        note(dialog && CaptureToPng(dialog, dir + L"run-dialog.png"), L"the Run dialog opens; captured run-dialog.png");
        if (dialog) PostMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
        return 0;
    }
    case 48:
        PostMessageW(hwnd, WM_COMMAND, ID_HELP_ABOUT, 0);
        return 0;
    case 49: {
        const HWND dialog = FindThreadWindow(L"#32770");
        note(dialog && CaptureToPng(dialog, dir + L"about-dialog.png"), L"the About dialog opens; captured about-dialog.png");
        if (dialog) PostMessageW(dialog, WM_COMMAND, IDOK, 0);
        return 0;
    }
    case 50: {
        // Steps 39 to 50 span about 2.75 s at one update per second, plus the extra update that
        // resuming from "paused" triggers.  Twice that would mean the worker captures more than once
        // per round, which showed up as every other graph sample being 0 %.
        const int snapshots = snapshotCount_ - snapshotsAt39;
        note(snapshots >= 2 && snapshots <= 4, L"the worker takes one snapshot per update interval (" + std::to_wstring(snapshots) + L" in 2.75 s)");
        PROCESS_MEMORY_COUNTERS_EX memory{};
        memory.cb = sizeof(memory);
        GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory));
        info(L"this process: private bytes " + std::to_wstring(memory.WorkingSetSize >> 20) + L" MB working set, " + std::to_wstring(memory.PrivateUsage >> 20) + L" MB private");
        selfTestLog_ += selfTestFailures_ ? L"RESULT: FAILED\n" : L"RESULT: PASSED\n";
        std::ofstream report(std::filesystem::path(dir + L"report.txt"), std::ios::binary);
        report << ToUtf8(selfTestLog_);
        std::ofstream result(std::filesystem::path(dir + L"result.txt"), std::ios::binary);
        result << (selfTestFailures_ ? "FAILED\n" : "PASSED\n");
        DestroyWindow(hwnd);
        return 1;
    }
    default:
        return 0;
    }
}
