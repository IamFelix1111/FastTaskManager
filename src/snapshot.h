// SPDX-FileCopyrightText: 2026 IamFelix1111
// SPDX-License-Identifier: LGPL-3.0-or-later
// snapshot.h - one-shot collection of everything the window shows.
//
// A single NtQuerySystemInformation(SystemProcessInformation) call returns CPU
// time, memory, I/O counters, thread/handle counts and thread wait states for
// every process, which is all the process tabs need.  The same pass also reads
// the system-wide counters (CPU, memory, disks, network adapters) so the UI
// thread only ever consumes an immutable LiveSnapshot.
#pragma once
#include "common.h"

// Identity of a process instance: PID plus creation time, so PIDs that are
// reused by a new process are never confused with the old one.
struct ProcKey {
    ULONG_PTR pid = 0;
    LONGLONG createTime = 0;      // FILETIME-style, 0 for System Idle / System
    bool operator==(const ProcKey& o) const noexcept { return pid == o.pid && createTime == o.createTime; }
    bool operator!=(const ProcKey& o) const noexcept { return !(*this == o); }
};

struct ProcKeyHash {
    size_t operator()(const ProcKey& k) const noexcept {
        return std::hash<ULONG_PTR>()(k.pid) * 1315423911u ^ std::hash<LONGLONG>()(k.createTime);
    }
};

struct ProcRow {
    ProcKey key;
    ULONG_PTR parentPid = 0;
    std::wstring name;            // image name, e.g. "chrome.exe"
    std::wstring path;            // full image path; empty when it cannot be determined
    double cpu = 0.0;             // share of total CPU time during the last interval (0..1)
    double ioBps = 0.0;           // read + write I/O bytes per second
    size_t privateWs = 0;         // private working set: what Task Manager calls "Memory"
    size_t workingSet = 0;
    size_t commit = 0;
    ULONG threads = 0;
    ULONG handles = 0;
    ULONG sessionId = 0;
    LONG basePriority = 0;
    bool suspended = false;       // every thread is suspended
    bool fresh = true;            // first sample: rates are not known yet
};

struct AppWindow {
    ULONG_PTR pid = 0;
    HWND hwnd = nullptr;
    std::wstring title;
};

struct DiskLive {
    std::wstring name;
    double active = 0.0;          // fraction of time with outstanding I/O (0..1)
    double readBps = 0.0;
    double writeBps = 0.0;
    unsigned long long capacity = 0;
};

struct NetLive {
    std::wstring name;
    std::wstring ipv4;
    std::wstring ipv6;
    double recvBps = 0.0;
    double sendBps = 0.0;
    double util = 0.0;            // throughput / link speed (0..1)
};

struct SysLive {
    double cpu = 0.0;             // 0..1
    unsigned long long physTotal = 0, physAvail = 0;
    unsigned long long commit = 0, commitLimit = 0, cached = 0, pagedPool = 0, nonPagedPool = 0;
    double mhz = 0.0;             // average current CPU clock, 0 when unknown
    std::vector<double> coreCpu;   // utilization 0..1 of each logical processor, in order
    unsigned long long processCount = 0, threadCount = 0, handleCount = 0;
    std::vector<DiskLive> disks;
    std::vector<NetLive> nets;
};

struct LiveSnapshot {
    std::vector<ProcRow> procs;
    std::vector<AppWindow> windows;   // top-level application windows
    SysLive sys;
    LONGLONG qpc = 0;
};

// Not thread-safe by design: Create() and Capture() run on the worker thread.
class Snapshotter {
public:
    Snapshotter();
    ~Snapshotter();
    Snapshotter(const Snapshotter&) = delete;
    Snapshotter& operator=(const Snapshotter&) = delete;

    // Blocks for a few milliseconds.  Returns nullptr if the system refused the query (see lastStatus).
    std::unique_ptr<LiveSnapshot> Capture();
    LONG lastStatus = 0;            // status of the last failed process query, for diagnostics

private:
    struct PrevSample {
        ULONGLONG cpu, io, sysTotal;
        LONGLONG qpc;
    };
    struct DiskDev {
        HANDLE handle = INVALID_HANDLE_VALUE;
        std::wstring name;
        unsigned long long capacity = 0;
        ULONGLONG prevRead = 0, prevWrite = 0, prevIdle = 0;
        LONGLONG prevQueryTime = 0;
        bool hasPrev = false;
    };
    struct NetDev {
        ULONGLONG luid = 0;
        std::wstring name, ipv4, ipv6;
        ULONGLONG prevIn = 0, prevOut = 0;
        bool hasPrev = false;
    };

    void ParseProcesses(LiveSnapshot& snap, ULONGLONG sysTotal, LONGLONG qpc);
    void CollectWindows(LiveSnapshot& snap);
    void CollectSystem(LiveSnapshot& snap, ULONGLONG sysIdle, ULONGLONG sysTotal, LONGLONG qpc);
    std::wstring ResolveImagePath(ULONG_PTR pid, PCWSTR name);
    void InitDisks();
    void InitNetwork();

    std::vector<BYTE> procBuf_;
    std::unordered_map<ProcKey, PrevSample, ProcKeyHash> prev_;
    std::unordered_set<ProcKey, ProcKeyHash> seen_;
    std::unordered_map<ProcKey, std::shared_ptr<const std::wstring>, ProcKeyHash> paths_;
    std::wstring windir_;

    LONGLONG qpf_ = 1;
    bool haveSysPrev_ = false;
    ULONGLONG prevSysIdle_ = 0, prevSysTotal_ = 0;
    struct CoreSample { ULONGLONG idle, total; };
    std::vector<CoreSample> corePrev_;   // per logical processor, for the delta
    std::vector<DiskDev> disks_;
    std::vector<NetDev> nets_;
    LONGLONG netsInitQpc_ = 0;    // when the adapter list was last rebuilt
    LONGLONG netsSampleQpc_ = 0;  // when adapter counters were last read
};
