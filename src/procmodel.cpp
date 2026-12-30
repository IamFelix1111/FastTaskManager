// SPDX-FileCopyrightText: 2026 IamFelix1111
// SPDX-License-Identifier: LGPL-3.0-or-later
// procmodel.cpp - see procmodel.h
#include "procmodel.h"
#include "strings.h"
#include "util.h"

namespace {

bool InList(PCWSTR name, PCWSTR const* list, size_t count) {
    for (size_t i = 0; i < count; ++i) if (util::IEquals(name, list[i])) return true;
    return false;
}

// Processes that are shown under "Windows processes" even when their path is unknown.
bool IsWindowsHostProcess(PCWSTR name) {
    static PCWSTR const kList[] = {
        L"System", L"Registry", L"Memory Compression", L"Secure System", L"smss.exe", L"csrss.exe", L"wininit.exe",
        L"winlogon.exe", L"services.exe", L"lsass.exe", L"LsaIso.exe", L"svchost.exe", L"dwm.exe", L"conhost.exe",
        L"sihost.exe", L"taskhostw.exe", L"taskhost.exe", L"dllhost.exe", L"spoolsv.exe", L"fontdrvhost.exe",
        L"WmiPrvSE.exe", L"audiodg.exe", L"wudfhost.exe", L"WerFault.exe", L"wermgr.exe", L"SgrmBroker.exe",
        L"MsMpEng.exe", L"NisSrv.exe", L"smartscreen.exe", L"SecurityHealthService.exe", L"SecurityHealthSystray.exe",
        L"SearchIndexer.exe", L"SearchProtocolHost.exe", L"SearchFilterHost.exe", L"backgroundTaskHost.exe",
    };
    return InList(name, kList, ARRAYSIZE(kList));
}

// Shell hosts that own windows of their own but are never presented as apps.
bool IsNeverAnApp(PCWSTR name) {
    static PCWSTR const kList[] = {
        L"ApplicationFrameHost.exe", L"ShellExperienceHost.exe", L"StartMenuExperienceHost.exe", L"SearchApp.exe",
        L"SearchUI.exe", L"TextInputHost.exe", L"LockApp.exe", L"RuntimeBroker.exe", L"SystemSettings.exe",
    };
    return InList(name, kList, ARRAYSIZE(kList));
}

std::wstring FolderWithoutSlash(const std::wstring& path) {
    std::wstring s = path;
    while (!s.empty() && s.back() == L'\\') s.pop_back();
    return s;
}

bool IsUnderSystemFolder(const std::wstring& path) {
    if (path.empty()) return false;
    static const std::wstring windir = [] {
        wchar_t buf[MAX_PATH];
        const UINT n = GetWindowsDirectoryW(buf, ARRAYSIZE(buf));
        return FolderWithoutSlash(std::wstring(buf, n));
    }();
    static const std::wstring programData = [] {
        wchar_t buf[MAX_PATH];
        const DWORD n = GetEnvironmentVariableW(L"ProgramData", buf, ARRAYSIZE(buf));
        return n && n < ARRAYSIZE(buf) ? FolderWithoutSlash(std::wstring(buf, n)) : std::wstring();
    }();
    static const std::wstring programFiles = [] {
        wchar_t buf[MAX_PATH];
        const DWORD n = GetEnvironmentVariableW(L"ProgramFiles", buf, ARRAYSIZE(buf));
        return n && n < ARRAYSIZE(buf) ? FolderWithoutSlash(std::wstring(buf, n)) : std::wstring();
    }();
    if (util::IStartsWith(path, (windir + L"\\").c_str())) return true;
    if (!programData.empty() && util::IStartsWith(path, (programData + L"\\Microsoft\\Windows\\").c_str())) return true;
    if (!programFiles.empty() && util::IStartsWith(path, (programFiles + L"\\Windows Defender\\").c_str())) return true;
    return false;
}

bool SameImage(const ProcRow& a, const ProcRow& b) {
    if (!a.path.empty() && !b.path.empty()) return util::IEquals(a.path.c_str(), b.path.c_str());
    return util::IEquals(a.name.c_str(), b.name.c_str());
}

} // namespace

std::vector<ProcGroup> BuildProcessGroups(const GroupingInput& in) {
    const LiveSnapshot& snap = *in.snap;
    const size_t n = snap.procs.size();
    std::vector<ProcGroup> groups;

    std::unordered_map<ULONG_PTR, int> indexByPid;
    indexByPid.reserve(n * 2);
    for (size_t i = 0; i < n; ++i) indexByPid.emplace(snap.procs[i].key.pid, int(i));

    std::vector<char> hasWindow(n, 0);
    for (const auto& w : snap.windows) {
        auto it = indexByPid.find(w.pid);
        if (it != indexByPid.end()) hasWindow[it->second] = 1;
    }

    constexpr int kUnknown = 3;
    std::vector<signed char> category(n, kUnknown);
    std::vector<signed char> state(n, 0);      // 0 new, 1 being resolved (cycle guard), 2 done
    std::vector<int> root(n, -1);

    auto baseCategory = [&](int i) -> int {
        const ProcRow& p = snap.procs[i];
        if (hasWindow[i] && !IsNeverAnApp(p.name.c_str())) return CatApp;
        if (IsWindowsHostProcess(p.name.c_str()) || IsUnderSystemFolder(p.path)) return CatWindows;
        return kUnknown;
    };

    std::function<int(int, int)> resolve = [&](int i, int depth) -> int {
        if (state[i] == 2) return category[i];
        if (state[i] == 1) return kUnknown;
        state[i] = 1;
        int c = baseCategory(i);
        root[i] = i;
        if (c == kUnknown) {
            // Attach to the parent: a window-less child of an app belongs to that app, and a
            // child running the same image as a background parent joins its parent's row.
            auto it = depth < 64 ? indexByPid.find(snap.procs[i].parentPid) : indexByPid.end();
            bool validParent = false;
            if (it != indexByPid.end()) {
                const ProcRow& parent = snap.procs[it->second];
                const ProcRow& self = snap.procs[i];
                // A real parent is older than its child; otherwise the PID was reused.
                validParent = parent.key.createTime <= self.key.createTime || self.key.createTime == 0;
            }
            if (validParent) {
                const int parent = it->second;
                const int pc = resolve(parent, depth + 1);
                if (pc == CatApp) { c = CatApp; root[i] = root[parent]; }
                else if (pc == CatBackground && SameImage(snap.procs[i], snap.procs[parent])) { c = CatBackground; root[i] = root[parent]; }
                else c = CatBackground;
            } else {
                c = CatBackground;
            }
        }
        category[i] = (signed char)c;
        state[i] = 2;
        return c;
    };

    std::unordered_map<std::wstring, int> groupIndex;
    for (size_t i = 0; i < n; ++i) {
        const ProcRow& p = snap.procs[i];
        if (p.key.pid == 0) continue;                       // System Idle Process is only listed in Details
        const int c = resolve(int(i), 0);
        const ProcRow& representative = snap.procs[root[i]];

        ProcGroup probe;
        probe.category = c;
        const bool svchost = c == CatWindows && util::IEquals(p.name.c_str(), L"svchost.exe");
        if (svchost) {
            probe.key = L"svc:" + std::to_wstring(p.key.pid);
            probe.serviceHost = true;
        } else {
            probe.key = std::wstring(c == CatApp ? L"a:" : c == CatBackground ? L"b:" : L"w:")
                        + (representative.path.empty() ? L"!" + representative.name : representative.path);
        }

        auto it = groupIndex.find(probe.key);
        if (it == groupIndex.end()) {
            probe.displayName = in.friendlyName(root[i]);
            it = groupIndex.emplace(probe.key, int(groups.size())).first;
            groups.push_back(std::move(probe));
        }
        groups[it->second].procs.push_back(int(i));
    }

    // Service hosts are named after the services they run (may still be unknown when this runs).
    for (auto& g : groups) {
        if (!g.serviceHost || !in.serviceNames) continue;
        const ULONG_PTR pid = snap.procs[g.procs.front()].key.pid;
        const std::wstring names = in.serviceNames(pid);
        g.displayName = names.empty() ? in.friendlyName(g.procs.front()) : util::Format(Tr(Str::ServiceHost), names);
    }
    return groups;
}

int CompareProcRows(const LiveSnapshot& snap, int a, int b, int col, const std::function<std::wstring(int)>& name) {
    const ProcRow& pa = snap.procs[a];
    const ProcRow& pb = snap.procs[b];
    int result = 0;
    switch (col) {
    case 1: result = int(pa.suspended) - int(pb.suspended); break;
    case 2: result = (pa.cpu > pb.cpu) - (pa.cpu < pb.cpu); break;
    case 3: result = (pa.privateWs > pb.privateWs) - (pa.privateWs < pb.privateWs); break;
    case 4: result = (pa.ioBps > pb.ioBps) - (pa.ioBps < pb.ioBps); break;
    default: break;
    }
    if (result == 0 && col != 0 && name) result = CompareStringOrdinal(name(a).c_str(), -1, name(b).c_str(), -1, TRUE) - 2;
    if (result == 0) result = CompareStringOrdinal(pa.name.c_str(), -1, pb.name.c_str(), -1, TRUE) - 2;
    if (result == 0) result = (pa.key.pid > pb.key.pid) - (pa.key.pid < pb.key.pid);
    return result;
}
