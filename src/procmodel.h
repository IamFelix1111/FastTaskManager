// SPDX-FileCopyrightText: 2026 IamFelix1111
// SPDX-License-Identifier: LGPL-3.0-or-later
// procmodel.h - the logic behind the Processes tab: which of the three groups a
// process belongs to and which processes are merged into one row.  It is pure
// (snapshot in, groups out) so it can be exercised without a window.
#pragma once
#include "snapshot.h"

enum ProcCategory : int { CatApp = 0, CatBackground = 1, CatWindows = 2 };

struct ProcGroup {
    int category = CatBackground;
    std::wstring key;                 // identity of the group (image path / name / "svc:<pid>")
    std::wstring displayName;         // friendly name without the "(n)" suffix
    std::vector<int> procs;           // indices into LiveSnapshot::procs
    bool serviceHost = false;         // an svchost instance; named after the services it hosts
};

struct GroupingInput {
    const LiveSnapshot* snap = nullptr;
    std::function<std::wstring(int procIndex)> friendlyName;      // description if known, else image name
    std::function<std::wstring(ULONG_PTR pid)> serviceNames;      // services hosted by a PID, "" if none
};

// Groups every process except System Idle.  Processes with an application window
// are "apps" and pull their window-less descendants in; system images become
// "Windows processes"; everything else is a background process.  Instances of
// the same image share one group (svchost: one group per instance).
std::vector<ProcGroup> BuildProcessGroups(const GroupingInput& in);

// Sort key helpers shared by the group and child lists.
//   col 0 name, 1 status, 2 CPU, 3 memory, 4 disk
int CompareProcRows(const LiveSnapshot& snap, int a, int b, int col, const std::function<std::wstring(int)>& name);
