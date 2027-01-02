// SPDX-FileCopyrightText: 2026 IamFelix1111
// SPDX-License-Identifier: LGPL-3.0-or-later
// snapshot.cpp - see snapshot.h
#include "snapshot.h"
#include "strings.h"
#include "util.h"


typedef LONG NTSTATUS;
#define FTM_STATUS_INFO_LENGTH_MISMATCH ((NTSTATUS)0xC0000004L)
#define FTM_STATUS_BUFFER_TOO_SMALL     ((NTSTATUS)0xC0000023L)

extern "C" NTSTATUS NTAPI NtQuerySystemInformation(ULONG systemInformationClass, PVOID systemInformation,
                                                   ULONG systemInformationLength, PULONG returnLength);
extern "C" NTSTATUS NTAPI NtPowerInformation(ULONG informationLevel, PVOID inputBuffer, ULONG inputBufferSize,
                                              PVOID outputBuffer, ULONG outputBufferSize);

namespace {

constexpr ULONG kSystemProcessInformation = 5;
constexpr ULONG kSystemPerformanceInformation = 2;
constexpr ULONG kSystemProcessorPerformanceInformation = 8;   // one entry per logical processor
constexpr DWORD kIfTypeLoopback = 24;            // IF_TYPE_SOFTWARE_LOOPBACK
constexpr DWORD kIfOperUp = 1;                // IfOperStatusUp
constexpr ULONG kPowerProcessorInformation = 11; // POWER_INFORMATION_LEVEL::ProcessorInformation

// Native structures returned by NtQuerySystemInformation.  They are not in the
// Windows SDK, but the layout has been stable since Windows 7 and is asserted
// below for x64.
typedef LONG KPRIORITY;

// SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION (winternl.h has only a stub).  Kernel time
// includes idle time, so busy = (Kernel + User) - Idle, exactly like the total above.
typedef struct _FTM_SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION {
    LARGE_INTEGER IdleTime;
    LARGE_INTEGER KernelTime;
    LARGE_INTEGER UserTime;
    LARGE_INTEGER DpcTime;
    LARGE_INTEGER InterruptTime;
    ULONG InterruptCount;
    ULONG Reserved;
} FTM_SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION;
static_assert(sizeof(FTM_SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION) == 48, "unexpected layout on x64");

// PROCESSOR_POWER_INFORMATION (ntpoapi.h is not part of the public SDK).
typedef struct _FTM_PROCESSOR_POWER_INFORMATION {
    ULONG Number, MaxMhz, CurrentMhz, MhzLimit, MaxIdleState, CurrentIdleState;
} FTM_PROCESSOR_POWER_INFORMATION;
typedef struct _FTM_CLIENT_ID { HANDLE UniqueProcess; HANDLE UniqueThread; } FTM_CLIENT_ID;
typedef struct _FTM_UNICODE_STRING { USHORT Length; USHORT MaximumLength; PWSTR Buffer; } FTM_UNICODE_STRING;

typedef struct _FTM_SYSTEM_THREAD_INFORMATION {
    LARGE_INTEGER KernelTime;
    LARGE_INTEGER UserTime;
    LARGE_INTEGER CreateTime;
    ULONG WaitTime;
    PVOID StartAddress;
    FTM_CLIENT_ID ClientId;
    KPRIORITY Priority;
    LONG BasePriority;
    ULONG ContextSwitches;
    ULONG ThreadState;
    ULONG WaitReason;
} FTM_SYSTEM_THREAD_INFORMATION;                 // follows every process entry

typedef struct _FTM_SYSTEM_PROCESS_INFORMATION {
    ULONG NextEntryOffset;
    ULONG NumberOfThreads;
    LARGE_INTEGER WorkingSetPrivateSize;         // private working set
    ULONG HardFaultCount;
    ULONG NumberOfThreadsHighWatermark;
    ULONGLONG CycleTime;
    LARGE_INTEGER CreateTime;
    LARGE_INTEGER UserTime;
    LARGE_INTEGER KernelTime;
    FTM_UNICODE_STRING ImageName;
    KPRIORITY BasePriority;
    HANDLE UniqueProcessId;
    HANDLE InheritedFromUniqueProcessId;
    ULONG HandleCount;
    ULONG SessionId;
    ULONG_PTR PageDirectoryBase;
    SIZE_T PeakVirtualSize;
    SIZE_T VirtualSize;
    ULONG PageFaultCount;
    SIZE_T PeakWorkingSetSize;
    SIZE_T WorkingSetSize;
    SIZE_T QuotaPeakPagedPoolUsage;
    SIZE_T QuotaPagedPoolUsage;
    SIZE_T QuotaPeakNonPagedPoolUsage;
    SIZE_T QuotaNonPagedPoolUsage;
    SIZE_T PagefileUsage;
    SIZE_T PeakPagefileUsage;
    SIZE_T PrivatePageCount;                     // commit charge
    LARGE_INTEGER ReadOperationCount;
    LARGE_INTEGER WriteOperationCount;
    LARGE_INTEGER OtherOperationCount;
    LARGE_INTEGER ReadTransferCount;
    LARGE_INTEGER WriteTransferCount;
    LARGE_INTEGER OtherTransferCount;
} FTM_SYSTEM_PROCESS_INFORMATION;

// Stable leading part of SYSTEM_PERFORMANCE_INFORMATION (the full structure grew
// over the years, so a larger buffer is passed to the query).
typedef struct _FTM_SYSTEM_PERFORMANCE_INFORMATION {
    LARGE_INTEGER IdleProcessTime;
    LARGE_INTEGER IoReadTransferCount;
    LARGE_INTEGER IoWriteTransferCount;
    LARGE_INTEGER IoOtherTransferCount;
    ULONG IoReadOperationCount, IoWriteOperationCount, IoOtherOperationCount;
    ULONG AvailablePages, CommittedPages, CommitLimit, PeakCommitment, PageFaultCount;
    ULONG CopyOnWriteCount, TransitionCount, CacheTransitionCount, DemandZeroCount;
    ULONG PageReadCount, PageReadIoCount, CacheReadCount, CacheIoCount;
    ULONG DirtyPagesWriteCount, DirtyWriteIoCount, MappedPagesWriteCount, MappedWriteIoCount;
    ULONG PagedPoolPages, NonPagedPoolPages, PagedPoolAllocs, PagedPoolFrees;
    ULONG NonPagedPoolAllocs, NonPagedPoolFrees, FreeSystemPtes;
    ULONG ResidentSystemCodePage, TotalSystemDriverPages, TotalSystemCodePages;
    ULONG NonPagedPoolLookasideHits, PagedPoolLookasideHits, AvailablePagedPoolPages;
    ULONG ResidentSystemCachePage, ResidentPagedPoolPage, ResidentSystemDriverPage;
} FTM_SYSTEM_PERFORMANCE_INFORMATION;

#if defined(_M_X64)
static_assert(sizeof(FTM_SYSTEM_PROCESS_INFORMATION) == 256, "unexpected SYSTEM_PROCESS_INFORMATION layout");
static_assert(sizeof(FTM_SYSTEM_THREAD_INFORMATION) == 80, "unexpected SYSTEM_THREAD_INFORMATION layout");
#endif

ULONGLONG FileTimeValue(const FILETIME& ft) { return (ULONGLONG(ft.dwHighDateTime) << 32) | ft.dwLowDateTime; }

struct EnumCtx { std::vector<AppWindow>* out; };

// Collects the windows that make a process an "app": visible, unowned, with a
// caption, not cloaked.  This mirrors what the taskbar shows.
BOOL CALLBACK EnumAppWindowsProc(HWND hwnd, LPARAM lp) {
    auto* ctx = reinterpret_cast<EnumCtx*>(lp);
    if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER) != nullptr) return TRUE;

    wchar_t title[260];
    const int len = GetWindowTextW(hwnd, title, ARRAYSIZE(title));
    if (len == 0) return TRUE;

    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (exStyle & WS_EX_TOOLWINDOW) return TRUE;

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0 || pid == GetCurrentProcessId()) return TRUE;

    wchar_t cls[64];
    if (GetClassNameW(hwnd, cls, ARRAYSIZE(cls)) && wcscmp(cls, L"ApplicationFrameWindow") == 0) {
        // UWP: the caption belongs to the frame host; the app itself owns the embedded CoreWindow.
        HWND core = FindWindowExW(hwnd, nullptr, L"Windows.UI.Core.CoreWindow", nullptr);
        if (!core) return TRUE;
        GetWindowThreadProcessId(core, &pid);
    }

    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0) return TRUE;

    ctx->out->push_back(AppWindow{ (ULONG_PTR)pid, hwnd, std::wstring(title, size_t(len)) });
    return TRUE;
}

} // namespace

Snapshotter::Snapshotter() {
    LARGE_INTEGER f; QueryPerformanceFrequency(&f); qpf_ = f.QuadPart;
    procBuf_.resize(1u << 20);

    wchar_t dir[MAX_PATH];
    UINT n = GetWindowsDirectoryW(dir, ARRAYSIZE(dir));
    windir_.assign(dir, n);
    while (!windir_.empty() && windir_.back() == L'\\') windir_.pop_back();
}

Snapshotter::~Snapshotter() {
    for (auto& d : disks_) if (d.handle != INVALID_HANDLE_VALUE) CloseHandle(d.handle);
}

std::unique_ptr<LiveSnapshot> Snapshotter::Capture() {
    LARGE_INTEGER qpc;
    QueryPerformanceCounter(&qpc);

    FILETIME ftIdle{}, ftKernel{}, ftUser{};
    GetSystemTimes(&ftIdle, &ftKernel, &ftUser);
    const ULONGLONG sysIdle = FileTimeValue(ftIdle);
    const ULONGLONG sysTotal = FileTimeValue(ftKernel) + FileTimeValue(ftUser);

    // One call for every process.  Grow the buffer if the list did not fit.
    for (;;) {
        ULONG returned = 0;
        const NTSTATUS st = NtQuerySystemInformation(kSystemProcessInformation, procBuf_.data(), (ULONG)procBuf_.size(), &returned);
        if (st >= 0) break;
        if (st != FTM_STATUS_INFO_LENGTH_MISMATCH && st != FTM_STATUS_BUFFER_TOO_SMALL) {
            lastStatus = st;
            return nullptr;
        }
        if (procBuf_.size() > (64u << 20)) return nullptr;
        procBuf_.resize(procBuf_.size() + procBuf_.size() / 2 + 65536);
    }

    auto snap = std::make_unique<LiveSnapshot>();
    snap->qpc = qpc.QuadPart;
    ParseProcesses(*snap, sysTotal, qpc.QuadPart);
    CollectWindows(*snap);
    CollectSystem(*snap, sysIdle, sysTotal, qpc.QuadPart);
    return snap;
}

void Snapshotter::ParseProcesses(LiveSnapshot& snap, ULONGLONG sysTotal, LONGLONG qpc) {
    seen_.clear();
    const BYTE* base = procBuf_.data();
    const size_t size = procBuf_.size();
    size_t off = 0;
    snap.procs.reserve(snap.procs.capacity() + prev_.size() + 32);

    for (;;) {
        if (off + sizeof(FTM_SYSTEM_PROCESS_INFORMATION) > size) break;
        const auto* pi = reinterpret_cast<const FTM_SYSTEM_PROCESS_INFORMATION*>(base + off);

        ProcRow r;
        r.key.pid = (ULONG_PTR)pi->UniqueProcessId;
        r.key.createTime = pi->CreateTime.QuadPart;
        r.parentPid = (ULONG_PTR)pi->InheritedFromUniqueProcessId;
        r.privateWs = (size_t)pi->WorkingSetPrivateSize.QuadPart;
        r.workingSet = pi->WorkingSetSize;
        r.commit = pi->PrivatePageCount;
        r.threads = pi->NumberOfThreads;
        r.handles = pi->HandleCount;
        r.sessionId = pi->SessionId;
        r.basePriority = pi->BasePriority;

        if (r.key.pid == 0) r.name = L"System Idle Process";
        else if (pi->ImageName.Length && pi->ImageName.Buffer) r.name.assign(pi->ImageName.Buffer, pi->ImageName.Length / sizeof(wchar_t));
        else if (r.key.pid == 4) r.name = L"System";

        // Suspended = has threads and all of them wait with reason WrSuspended (state 5 / reason 5).
        if (pi->NumberOfThreads) {
            const auto* th = reinterpret_cast<const FTM_SYSTEM_THREAD_INFORMATION*>(pi + 1);
            bool all = true;
            for (ULONG i = 0; i < pi->NumberOfThreads; ++i) {
                if (th[i].ThreadState != 5 || th[i].WaitReason != 5) { all = false; break; }
            }
            r.suspended = all;
        }

        const ULONGLONG cpu = ULONGLONG(pi->UserTime.QuadPart) + ULONGLONG(pi->KernelTime.QuadPart);
        const ULONGLONG io = ULONGLONG(pi->ReadTransferCount.QuadPart) + ULONGLONG(pi->WriteTransferCount.QuadPart);
        const PrevSample cur{ cpu, io, sysTotal, qpc };
        auto it = prev_.find(r.key);
        if (it != prev_.end()) {
            const ULONGLONG dSys = sysTotal - it->second.sysTotal;
            if (dSys) r.cpu = std::clamp(double(cpu - it->second.cpu) / double(dSys), 0.0, 1.0);
            const double dt = double(qpc - it->second.qpc) / double(qpf_);
            if (dt > 0) r.ioBps = double(io - it->second.io) / dt;
            r.fresh = false;
            it->second = cur;
        } else {
            prev_[r.key] = cur;
        }
        seen_.insert(r.key);

        // The image path never changes for a given process instance: resolve it once.
        auto pit = paths_.find(r.key);
        if (pit == paths_.end()) {
            pit = paths_.emplace(r.key, std::make_shared<const std::wstring>(ResolveImagePath(r.key.pid, r.name.c_str()))).first;
        }
        r.path = *pit->second;

        snap.procs.push_back(std::move(r));
        if (!pi->NextEntryOffset) break;
        off += pi->NextEntryOffset;
    }

    for (auto it = prev_.begin(); it != prev_.end();) it = seen_.count(it->first) ? std::next(it) : prev_.erase(it);
    for (auto it = paths_.begin(); it != paths_.end();) it = seen_.count(it->first) ? std::next(it) : paths_.erase(it);
}

std::wstring Snapshotter::ResolveImagePath(ULONG_PTR pid, PCWSTR name) {
    if (pid <= 4 || !name || !*name) return L"";

    std::wstring path;
    if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid)) {
        wchar_t buf[1024];
        DWORD c = ARRAYSIZE(buf);
        if (QueryFullProcessImageNameW(h, 0, buf, &c)) path.assign(buf, c);
        CloseHandle(h);
    }
    if (!path.empty()) return path;

    // Elevated or protected processes cannot be opened from a normal token:
    // look in the places system images live, then in the "App Paths" registry key.
    const std::wstring leaf = wcsrchr(name, L'.') ? name : std::wstring(name) + L".exe";
    static const PCWSTR kDirs[] = { L"\\System32\\", L"\\", L"\\SystemApps\\", L"\\Microsoft.NET\\Framework64\\v4.0.30319\\" };
    for (PCWSTR dir : kDirs) {
        std::wstring candidate = windir_ + dir + leaf;
        if (GetFileAttributesW(candidate.c_str()) != INVALID_FILE_ATTRIBUTES) return candidate;
    }

    const std::wstring key = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\" + leaf;
    for (HKEY root : { HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER }) {
        wchar_t buf[1024];
        DWORD c = ARRAYSIZE(buf);
        if (RegGetValueW(root, key.c_str(), nullptr, RRF_RT_REG_SZ, nullptr, buf, &c) == ERROR_SUCCESS && buf[0]) return buf;
    }
    return L"";
}

void Snapshotter::CollectWindows(LiveSnapshot& snap) {
    EnumCtx ctx{ &snap.windows };
    EnumWindows(EnumAppWindowsProc, reinterpret_cast<LPARAM>(&ctx));
}

void Snapshotter::InitDisks() {
    std::vector<DiskDev> old;
    disks_.swap(old);
    for (auto& d : old) if (d.handle != INVALID_HANDLE_VALUE) CloseHandle(d.handle);

    // Map device numbers to the drive letters that live on them ("Disk 0 (C: D:)").
    std::wstring letters[64];
    const DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (!(mask & (1u << i))) continue;
        wchar_t volume[] = L"\\\\.\\C:";
        volume[4] = wchar_t(L'A' + i);
        HANDLE hv = CreateFileW(volume, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (hv == INVALID_HANDLE_VALUE) continue;
        STORAGE_DEVICE_NUMBER num{};
        DWORD ret = 0;
        if (DeviceIoControl(hv, IOCTL_STORAGE_GET_DEVICE_NUMBER, nullptr, 0, &num, sizeof(num), &ret, nullptr) && num.DeviceNumber < ARRAYSIZE(letters))
            letters[num.DeviceNumber] += wchar_t(L'A' + i), letters[num.DeviceNumber] += L": ";
        CloseHandle(hv);
    }

    for (DWORD d = 0; d < 32; ++d) {
        wchar_t path[40];
        swprintf_s(path, L"\\\\.\\PhysicalDrive%u", d);
        HANDLE h = CreateFileW(path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;

        DISK_PERFORMANCE probe{};
        DWORD ret = 0;
        if (!DeviceIoControl(h, IOCTL_DISK_PERFORMANCE, nullptr, 0, &probe, sizeof(probe), &ret, nullptr) || ret < sizeof(probe)) {
            CloseHandle(h);
            continue;
        }

        DiskDev dev;
        dev.handle = h;
        std::wstring tail = letters[d];
        if (!tail.empty()) tail.pop_back();      // drop the trailing space
        dev.name = util::Format(Tr(Str::PerfDiskName), std::to_wstring(d)) + (tail.empty() ? L"" : L" (" + tail + L")");
        GET_LENGTH_INFORMATION len{};
        if (DeviceIoControl(h, IOCTL_DISK_GET_LENGTH_INFO, nullptr, 0, &len, sizeof(len), &ret, nullptr)) dev.capacity = (unsigned long long)len.Length.QuadPart;
        disks_.push_back(std::move(dev));
    }
}

void Snapshotter::InitNetwork() {
    std::vector<NetDev> old;
    nets_.swap(old);

    ULONG size = 16 * 1024;
    std::vector<BYTE> buf;
    ULONG rc = ERROR_BUFFER_OVERFLOW;
    for (int attempt = 0; attempt < 4 && rc == ERROR_BUFFER_OVERFLOW; ++attempt) {
        buf.resize(size);
        rc = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                  nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()), &size);
        size += 16 * 1024;
    }
    if (rc != NO_ERROR) return;

    wchar_t addr[80];
    for (auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()); a; a = a->Next) {
        if (a->IfType == kIfTypeLoopback || ULONG(a->OperStatus) != kIfOperUp || !a->FriendlyName) continue;
        NetDev dev;
        dev.luid = a->Luid.Value;
        dev.name = a->FriendlyName;
        for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
            const sockaddr* sa = u->Address.lpSockaddr;
            if (!sa) continue;
            if (sa->sa_family == AF_INET && dev.ipv4.empty() && InetNtopW(AF_INET, &reinterpret_cast<const sockaddr_in*>(sa)->sin_addr, addr, ARRAYSIZE(addr))) dev.ipv4 = addr;
            if (sa->sa_family == AF_INET6 && dev.ipv6.empty() && InetNtopW(AF_INET6, &reinterpret_cast<const sockaddr_in6*>(sa)->sin6_addr, addr, ARRAYSIZE(addr))) dev.ipv6 = addr;
        }
        // keep the counters of an adapter we already know so rates stay continuous
        for (const auto& o : old) if (o.luid == dev.luid) { dev.prevIn = o.prevIn; dev.prevOut = o.prevOut; dev.hasPrev = o.hasPrev; }
        nets_.push_back(std::move(dev));
    }
    netsInitQpc_ = 0;
    LARGE_INTEGER qpc; QueryPerformanceCounter(&qpc);
    netsInitQpc_ = qpc.QuadPart;
}

void Snapshotter::CollectSystem(LiveSnapshot& snap, ULONGLONG sysIdle, ULONGLONG sysTotal, LONGLONG qpc) {
    SysLive& s = snap.sys;

    if (haveSysPrev_) {
        const ULONGLONG dTotal = sysTotal - prevSysTotal_, dIdle = sysIdle - prevSysIdle_;
        if (dTotal) s.cpu = std::clamp(1.0 - double(dIdle) / double(dTotal), 0.0, 1.0);
    }
    prevSysIdle_ = sysIdle;
    prevSysTotal_ = sysTotal;
    haveSysPrev_ = true;

    MEMORYSTATUSEX ms{ sizeof(MEMORYSTATUSEX) };
    if (GlobalMemoryStatusEx(&ms)) {
        s.physTotal = ms.ullTotalPhys;
        s.physAvail = ms.ullAvailPhys;
    }

    // ---- per logical processor: idle vs total time, the same delta as the total above ----
    {
        s.coreCpu.clear();
        const DWORD ncpu = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
        std::vector<FTM_SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION> cores(ncpu ? ncpu : 1);
        ULONG returned = 0;
        if (ncpu && NtQuerySystemInformation(kSystemProcessorPerformanceInformation, cores.data(), ULONG(sizeof(cores[0]) * cores.size()), &returned) >= 0) {
            const int count = int(returned / sizeof(cores[0]));
            s.coreCpu.resize(count);
            corePrev_.resize(count);
            for (int i = 0; i < count; ++i) {
                const ULONGLONG idle = ULONGLONG(cores[i].IdleTime.QuadPart);
                const ULONGLONG total = ULONGLONG(cores[i].KernelTime.QuadPart) + ULONGLONG(cores[i].UserTime.QuadPart);
                const CoreSample prev = corePrev_[i];
                corePrev_[i] = { idle, total };
                if (!prev.total || total < prev.total || idle < prev.idle) continue;   // first sample or a counter reset
                const ULONGLONG dTotal = total - prev.total, dIdle = idle - prev.idle;
                s.coreCpu[i] = dTotal ? std::clamp(1.0 - double(dIdle) / double(dTotal), 0.0, 1.0) : 0.0;
            }
        } else {
            corePrev_.clear();
        }
    }

    alignas(8) BYTE perf[1024] = {};
    if (NtQuerySystemInformation(kSystemPerformanceInformation, perf, sizeof(perf), nullptr) >= 0) {
        const auto* spi = reinterpret_cast<const FTM_SYSTEM_PERFORMANCE_INFORMATION*>(perf);
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        const ULONGLONG page = si.dwPageSize;
        s.commit = (unsigned long long)spi->CommittedPages * page;
        s.commitLimit = (unsigned long long)spi->CommitLimit * page;
        s.cached = (unsigned long long)spi->ResidentSystemCachePage * page;
        s.pagedPool = (unsigned long long)spi->PagedPoolPages * page;
        s.nonPagedPool = (unsigned long long)spi->NonPagedPoolPages * page;
    }

    // Totals come from the process snapshot itself: no second walk of the system.
    for (const auto& p : snap.procs) {
        if (p.key.pid == 0) continue;
        ++s.processCount;
        s.threadCount += p.threads;
        s.handleCount += p.handles;
    }

    const DWORD ncpu = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    std::vector<FTM_PROCESSOR_POWER_INFORMATION> ppi(ncpu ? ncpu : 1);
    if (ncpu && NtPowerInformation(kPowerProcessorInformation, nullptr, 0, ppi.data(), ULONG(sizeof(FTM_PROCESSOR_POWER_INFORMATION) * ncpu)) >= 0) {
        double sum = 0.0;
        int count = 0;
        for (DWORD i = 0; i < ncpu; ++i) if (ppi[i].CurrentMhz) { sum += ppi[i].CurrentMhz; ++count; }
        if (count) s.mhz = sum / count;
    }

    // ---- disks -------------------------------------------------------------
    if (disks_.empty()) InitDisks();
    s.disks.reserve(disks_.size());
    for (auto& d : disks_) {
        DISK_PERFORMANCE dp{};
        DWORD ret = 0;
        if (!DeviceIoControl(d.handle, IOCTL_DISK_PERFORMANCE, nullptr, 0, &dp, sizeof(dp), &ret, nullptr) || ret < sizeof(dp)) continue;

        DiskLive live;
        live.name = d.name;
        live.capacity = d.capacity;
        const LONGLONG elapsed = dp.QueryTime.QuadPart - d.prevQueryTime;    // QPC ticks
        if (d.hasPrev && elapsed > 0) {
            const double dt = double(elapsed) / double(qpf_);
            const double elapsed100ns = double(elapsed) * 1e7 / double(qpf_);
            const ULONGLONG idle = dp.IdleTime.QuadPart - d.prevIdle;         // 100 ns units
            if (elapsed100ns > 0) live.active = std::clamp(1.0 - double(idle) / elapsed100ns, 0.0, 1.0);
            live.readBps = double(dp.BytesRead.QuadPart - d.prevRead) / dt;
            live.writeBps = double(dp.BytesWritten.QuadPart - d.prevWrite) / dt;
        }
        d.prevRead = dp.BytesRead.QuadPart;
        d.prevWrite = dp.BytesWritten.QuadPart;
        d.prevIdle = dp.IdleTime.QuadPart;
        d.prevQueryTime = dp.QueryTime.QuadPart;
        d.hasPrev = true;
        s.disks.push_back(std::move(live));
    }

    // ---- network -----------------------------------------------------------
    if (qpc - netsInitQpc_ > qpf_ * 60) InitNetwork();     // pick up adapters that appear or come up later
    s.nets.reserve(nets_.size());
    for (auto& d : nets_) {
        MIB_IF_ROW2 row{};
        row.InterfaceLuid.Value = d.luid;
        if (GetIfEntry2(&row) != NO_ERROR) continue;

        NetLive live;
        live.name = d.name;
        live.ipv4 = d.ipv4;
        live.ipv6 = d.ipv6;
        if (d.hasPrev && row.InOctets >= d.prevIn && row.OutOctets >= d.prevOut) {
            const double dt = double(qpc - netsSampleQpc_) / double(qpf_);
            if (dt > 0) {
                live.recvBps = double(row.InOctets - d.prevIn) / dt;
                live.sendBps = double(row.OutOctets - d.prevOut) / dt;
            }
        }
        d.prevIn = row.InOctets;
        d.prevOut = row.OutOctets;
        d.hasPrev = true;

        const ULONGLONG link = (std::max)(row.TransmitLinkSpeed, row.ReceiveLinkSpeed);
        if (link > 0 && link < 1ull << 48) live.util = std::clamp((std::max)(live.recvBps, live.sendBps) * 8.0 / double(link), 0.0, 1.0);
        s.nets.push_back(std::move(live));
    }
    netsSampleQpc_ = qpc;
}
