// SPDX-FileCopyrightText: 2026 IamFelix1111
// SPDX-License-Identifier: LGPL-3.0-or-later
// app.h - the application object.
//
// main.cpp owns the frame window, the tab strip, the footer and the worker
// thread; processes.cpp / details.cpp / services.cpp / performance.cpp extend
// the same object with the four tabs; actions.cpp holds everything the user can
// trigger; selftest.cpp is the scripted check run inside Windows Sandbox.
#pragma once
#include "common.h"
#include "snapshot.h"
#include "meta.h"
#include "procmodel.h"

class App;
namespace perf { class PerfTab; }
perf::PerfTab* CreatePerfTab(App& app, HWND parent, HINSTANCE inst);

enum class Tab : int { Processes = 0, Performance, Details, Services, Count };

struct ServiceInfo {
    std::wstring name;
    std::wstring displayName;
    DWORD pid = 0;
    DWORD state = 0;
};

enum ProcRowKind { ProcRowHeader = 0, ProcRowGroup = 1, ProcRowChild = 2 };

// One row of the Processes tab.
struct ProcListRow {
    int kind = ProcRowHeader;   // ProcRowHeader ("Apps (3)"), ProcRowGroup (one row per image), ProcRowChild (an instance)
    int group = -1;             // index into App::groups (category for header rows)
    int proc = -1;              // index into LiveSnapshot::procs (children; row count for header rows)
};

// Per-group aggregates and texts, rebuilt together with the rows.
struct GroupView {
    double cpu = 0;
    double io = 0;
    size_t privateWs = 0;
    bool suspended = false;
    int icon = I_IMAGENONE;
    std::wstring text;
};

struct LaunchOptions {
    int tab = -1;                  // --tab N: start on that tab
    std::wstring selfTestDir;      // --selftest DIR: scripted check, results go to DIR
    DWORD exitAfterMs = 0;         // --exit-after MS: close by itself (used by sandbox scripts)
    int showCmd = SW_SHOWNORMAL;    // how the shell asked the window to be shown
    std::wstring traceFile;         // --trace FILE: milestones and crashes, one line each (diagnostics)
};

class App {
public:
    static App& Get();
    App() = default;
    ~App();
    App(const App&) = delete;
    App& operator=(const App&) = delete;

    int Run(HINSTANCE instance, int showCmd, const LaunchOptions& options);   // showCmd: only passed on to LaunchOptions


    // ---- state shared by the tab files (UI thread only) ------------------------
    HINSTANCE inst = nullptr;
    HWND hwnd = nullptr, hwndTabs = nullptr, hwndProc = nullptr, hwndDetails = nullptr, hwndServices = nullptr;
    HWND hwndEndTask = nullptr;         // the End task button, bottom right of the Processes page
    std::unique_ptr<perf::PerfTab> perf;
    HFONT font = nullptr;
    HIMAGELIST sysIcons = nullptr;
    HTHEME listTheme = nullptr;
    UINT dpi = 96;
    bool elevated = false;
    LaunchOptions options;

    Tab tab = Tab::Processes;
    bool alwaysOnTop = false;
    bool minimizeOnUse = true;
    bool cpuPerCore = false;         // Performance page: one CPU graph per logical processor
    std::atomic<int> updateSpeed{ 2 };     // 0 paused, 1 low (2 s), 2 normal (1 s), 3 high (0.5 s)

    std::unique_ptr<LiveSnapshot> snap;    // latest snapshot
    std::unordered_map<std::wstring, PathMeta> pathMeta;
    std::unordered_map<ProcKey, KeyMeta, ProcKeyHash> keyMeta;
    std::vector<ServiceInfo> services;

    std::vector<ProcGroup> groups;
    std::vector<GroupView> groupView;
    std::vector<ProcListRow> rows;
    std::unordered_set<std::wstring> expanded;     // group keys the user expanded
    int procSortCol = 0;
    bool procSortAsc = true;

    std::vector<int> detailRows;
    std::vector<ProcKey> detailKeys_;            // the process of each row above; outlives a new snapshot
    int detailSortCol = 0;
    bool detailSortAsc = true;

    std::vector<int> serviceRows;
    std::vector<std::wstring> serviceKeys_;      // the service name of each row above
    int serviceSortCol = 0;
    bool serviceSortAsc = true;

    // window placement and tab restored from the registry
    RECT startRect{};
    bool startRectValid = false;
    bool startMaximized = false;
    int startTab = 0;

    // timing of the start-up, filled during Run() for the self-test report
    DWORD firstFrameMs_ = 0;
    DWORD firstDataMs_ = 0;

    // ---- helpers --------------------------------------------------------------
    int Scale(int v) const { return MulDiv(v, int(dpi), 96); }
    const ProcRow* Proc(int index) const;
    const PathMeta* MetaFor(const ProcRow& p) const;
    const KeyMeta* KeyMetaFor(const ProcKey& key) const;
    std::wstring FriendlyName(int procIndex) const;       // description if known, else image name without extension
    int IconFor(const ProcRow& p) const;
    std::wstring ServiceNamesFor(ULONG_PTR pid) const;    // services hosted by a process, "" when none

    void ShowTab(Tab t);
    HWND TabWindow(Tab t) const;
    int TabHitTest(int x) const;                     // index of the tab under x in the tab strip, -1 when none
    void RefreshNow();
    void UpdateEndTaskState();           // the End task button needs a selected row
    void ScheduleRebuild();                              // coalesce meta results into one row rebuild
    void InvalidateFooter();
    void SelectDetailsByPid(ULONG_PTR pid);              // "Go to details"
    void SelectServicesByPid(ULONG_PTR pid);             // "Go to service(s)"
    void ShowError(const std::wstring& text);
    void Trace(const std::wstring& text);

    // ---- processes.cpp ----
    void BuildProcessRows();
    void UpdateProcessList();
    LRESULT OnProcNotify(NMHDR* nm);
    void ToggleGroup(int rowIndex);
    std::vector<ProcKey> SelectedProcKeys() const;
    void ShowProcContextMenu();
    HMENU BuildProcContextMenu(int firstRow);        // the menu of a row, before it is shown (used by the self-test)
    bool OnProcKeyDown(WPARAM key);
    bool OnProcMouseButton(UINT msg, LPARAM pos);
    std::wstring ProcCellText(int row, int col) const;
    std::wstring RowKey(int row) const;
    std::unordered_map<ULONG_PTR, std::wstring> windowTitle;     // pid -> caption of its application window

    // ---- details.cpp ----
    void UpdateDetailList();
    LRESULT OnDetailNotify(NMHDR* nm);
    void ShowDetailContextMenu();
    std::wstring DetailCellText(int procIndex, int col) const;
    void SetHeaderArrows(HWND list, int column, bool ascending);

    // ---- services.cpp ----
    void UpdateServiceList();
    LRESULT OnServiceNotify(NMHDR* nm);
    void ShowServiceContextMenu();
    std::vector<ServiceInfo> SelectedServices() const;

    // ---- actions.cpp ----
    void EndSelectedTasks(bool tree);
    void EndProcesses(const std::vector<ProcKey>& keys, bool tree);
    void SwitchTo(ULONG_PTR pid);
    void OpenFileLocation(const ProcRow& p);
    void ShowProperties(const ProcRow& p);
    void SearchOnline(const ProcRow& p);
    void SetPriority(const std::vector<ProcKey>& keys, int priorityId);
    void RestartElevated();
    void LaunchElevated();           // called by wWinMain once this instance has closed
    bool restartElevated_ = false;
    std::wstring traceFile_;            // --trace FILE
    int snapshotCount_ = 0;        // snapshots applied so far (diagnostics)
    int failedCaptures_ = 0;
    void ShowRunDialog();
    void ShowAboutDialog();
    void ControlService(DWORD command);
    void EnableDebugPrivilege();
    bool TerminateOne(const ProcKey& key, DWORD& error);
    std::vector<ProcKey> pendingEnd_;                // apps asked to close; terminated if still alive after the delay

    // ---- internals (main.cpp, selftest.cpp) ----
    LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp);
    void ApplySnapshot(std::unique_ptr<LiveSnapshot> s);
    void ApplyServices(std::vector<ServiceInfo>&& list);
    void RequestMeta();
    void Layout();
    void FitColumns();                  // one column of each list takes the width the others leave
    void RecreateFont();
    void RefreshSystemImages();
    bool CaptureToPng(HWND window, const std::wstring& path);

private:
    void CreateControls();
    void CreateMenuBar();
    void UpdateMenuChecks();
    void OnCommand(int id);
    void PaintFooter(HDC dc);
    void StartThreads();
    void StopThreads();
    void WorkerMain();
    int SelfTestTick();
    DWORD MillisSinceStart() const;

    std::thread worker_;
    std::mutex wakeMx_;
    std::condition_variable wakeCv_;
    std::atomic<bool> stop_{ false };
    std::atomic<bool> refreshNow_{ false };
    std::atomic<bool> servicesWanted_{ false };
    std::mutex slotMx_;
    LiveSnapshot* pendingSnap_ = nullptr;            // guarded by slotMx_
    std::vector<ServiceInfo>* pendingServices_ = nullptr;
    std::atomic<bool> snapPosted_{ false };
    std::atomic<bool> servicesPosted_{ false };
    MetaLoader meta_;
    HACCEL accelerators_ = nullptr;
    bool rebuildPending_ = false;

    // self-test bookkeeping
    int selfTestStep_ = 0;
    int selfTestFailures_ = 0;
    std::wstring selfTestLog_;
    HANDLE selfTestProc_ = nullptr;         // application the self-test starts and ends (notepad.exe)
    DWORD selfTestPid_ = 0;
    std::wstring anchorKey_;                 // Processes tab: where a shift-selection starts
    std::vector<std::wstring> rowKeys_;      // Processes tab: the key of each row, fixed when the rows were built
    ULONG_PTR selectDetailsPid_ = 0;         // "Go to details": select this process after the next rebuild
    DWORD selectServicesPid_ = 0;            // "Go to services": select the services of this process
    ULONGLONG processStartFileTime_ = 0;
};
