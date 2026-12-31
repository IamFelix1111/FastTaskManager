// SPDX-FileCopyrightText: 2026 IamFelix1111
// SPDX-License-Identifier: LGPL-3.0-or-later
// services.cpp - the Services tab and the service list the Processes tab uses
// to name service hosts ("Service Host: ...").
#include "app.h"
#include "resource.h"
#include "strings.h"
#include "util.h"

namespace {

std::wstring ServiceStateText(DWORD state) {
    switch (state) {
    case SERVICE_RUNNING: return Tr(Str::StateRunning);
    case SERVICE_STOPPED: return Tr(Str::SvcStopped);
    case SERVICE_START_PENDING: return Tr(Str::SvcStartPending);
    case SERVICE_STOP_PENDING: return Tr(Str::SvcStopPending);
    default: return L"";
    }
}

std::wstring ServiceCellText(const ServiceInfo& service, int col) {
    switch (col) {
    case 0: return service.name;
    case 1: return service.pid ? std::to_wstring(service.pid) : L"";
    case 2: return service.displayName;
    case 3: return ServiceStateText(service.state);
    default: return L"";
    }
}

} // namespace

// One RPC to the service control manager gives every service with its PID.
std::vector<ServiceInfo> EnumerateServices() {
    std::vector<ServiceInfo> result;
    const SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ENUMERATE_SERVICE | SC_MANAGER_CONNECT);
    if (!scm) return result;

    std::vector<BYTE> buffer(64 * 1024);
    DWORD needed = 0, count = 0, resume = 0;
    for (int attempt = 0; attempt < 4; ++attempt) {
        if (EnumServicesStatusExW(scm, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_STATE_ALL, buffer.data(), DWORD(buffer.size()),
                                  &needed, &count, &resume, nullptr)) {
            break;
        }
        if (GetLastError() != ERROR_MORE_DATA) { count = 0; break; }
        buffer.resize(buffer.size() + needed);
    }
    const auto* entries = reinterpret_cast<const ENUM_SERVICE_STATUS_PROCESSW*>(buffer.data());
    result.reserve(count);
    for (DWORD i = 0; i < count; ++i) {
        ServiceInfo service;
        if (entries[i].lpServiceName) service.name = entries[i].lpServiceName;
        if (entries[i].lpDisplayName) service.displayName = entries[i].lpDisplayName;
        service.pid = entries[i].ServiceStatusProcess.dwProcessId;
        service.state = entries[i].ServiceStatusProcess.dwCurrentState;
        result.push_back(std::move(service));
    }
    CloseServiceHandle(scm);
    return result;
}

void App::UpdateServiceList() {
    if (!hwndServices) return;
    // The selection follows services, not row numbers, across refreshes and re-sorts.
    std::vector<std::wstring> selected;
    for (int i = ListView_GetNextItem(hwndServices, -1, LVNI_SELECTED); i >= 0; i = ListView_GetNextItem(hwndServices, i, LVNI_SELECTED))
        if (i < int(serviceKeys_.size())) selected.push_back(serviceKeys_[i]);
    const int focusedRow = ListView_GetNextItem(hwndServices, -1, LVNI_FOCUSED);
    const std::wstring focusKey = focusedRow >= 0 && focusedRow < int(serviceKeys_.size()) ? serviceKeys_[focusedRow] : std::wstring();
    const int count = int(services.size());
    const int oldCount = int(serviceRows.size());
    serviceRows.resize(count);
    for (int i = 0; i < count; ++i) serviceRows[i] = i;
    std::stable_sort(serviceRows.begin(), serviceRows.end(), [&](int a, int b) {
        const ServiceInfo& sa = services[a];
        const ServiceInfo& sb = services[b];
        int r = 0;
        switch (serviceSortCol) {
        case 1: r = (sa.pid > sb.pid) - (sa.pid < sb.pid); break;
        case 2: r = CompareStringOrdinal(sa.displayName.c_str(), -1, sb.displayName.c_str(), -1, TRUE) - 2; break;
        case 3: r = int(sa.state) - int(sb.state); break;
        default: break;
        }
        if (r == 0) r = CompareStringOrdinal(sa.name.c_str(), -1, sb.name.c_str(), -1, TRUE) - 2;
        return serviceSortAsc ? r < 0 : r > 0;
    });

    serviceKeys_.resize(count);                // the service of each row as it is shown now
    for (int i = 0; i < count; ++i) serviceKeys_[i] = services[serviceRows[i]].name;

    ListView_SetItemState(hwndServices, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);  // the control scrolls its selected item into view when the count changes; restored after
    SendMessageW(hwndServices, LVM_SETITEMCOUNT, WPARAM(count), LPARAM(LVSICF_NOINVALIDATEALL | (count == oldCount ? LVSICF_NOSCROLL : 0)));
    ListView_SetItemState(hwndServices, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    int focusIndex = -1;
    for (int i = 0; i < count; ++i) {
        if (std::find(selected.begin(), selected.end(), serviceKeys_[i]) == selected.end()) continue;
        ListView_SetItemState(hwndServices, i, LVIS_SELECTED, LVIS_SELECTED);
        if (!focusKey.empty() && serviceKeys_[i] == focusKey) focusIndex = i;
    }
    if (focusIndex >= 0 && ListView_IsItemVisible(hwndServices, focusIndex))      // off-screen focus would scroll back
        ListView_SetItemState(hwndServices, focusIndex, LVIS_FOCUSED, LVIS_FOCUSED);
    if (selectServicesPid_) {                 // came from "Go to service(s)"
        int reveal = -1;
        for (int i = 0; i < count; ++i) {
            if (services[serviceRows[i]].pid != selectServicesPid_) continue;
            ListView_SetItemState(hwndServices, i, LVIS_SELECTED, LVIS_SELECTED);
            if (reveal < 0) reveal = i;
        }
        if (reveal >= 0) {
            ListView_SetItemState(hwndServices, reveal, LVIS_FOCUSED, LVIS_FOCUSED);
            ListView_EnsureVisible(hwndServices, reveal, FALSE);
        }
        selectServicesPid_ = 0;
    }
    FitColumns();                         // a scroll bar that appeared or vanished changes the width
    if (count > 0) {
        const int first = ListView_GetTopIndex(hwndServices);
        ListView_RedrawItems(hwndServices, first, (std::min)(count - 1, first + ListView_GetCountPerPage(hwndServices) + 1));
    }
    SetHeaderArrows(hwndServices, serviceSortCol, serviceSortAsc);
    UpdateWindow(hwndServices);
}

void App::SelectServicesByPid(ULONG_PTR pid) {
    selectServicesPid_ = DWORD(pid);
    ShowTab(Tab::Services);
}

LRESULT App::OnServiceNotify(NMHDR* nm) {
    switch (nm->code) {
    case LVN_GETDISPINFOW: {
        auto* info = reinterpret_cast<NMLVDISPINFOW*>(nm);
        const int row = int(info->item.iItem);
        if (row < 0 || row >= int(serviceRows.size()) || !(info->item.mask & LVIF_TEXT)) return 0;
        const std::wstring text = ServiceCellText(services[serviceRows[row]], info->item.iSubItem);
        StringCchCopyW(info->item.pszText, info->item.cchTextMax, text.c_str());
        return 0;
    }
    case LVN_COLUMNCLICK: {
        const int column = reinterpret_cast<NMLISTVIEW*>(nm)->iSubItem;
        if (column != serviceSortCol) {
            serviceSortCol = column;
            serviceSortAsc = column != 1;
        } else {
            serviceSortAsc = !serviceSortAsc;
        }
        UpdateServiceList();
        return 0;
    }
    default:
        return 0;
    }
}

std::vector<ServiceInfo> App::SelectedServices() const {
    std::vector<ServiceInfo> result;
    for (int i = ListView_GetNextItem(hwndServices, -1, LVNI_SELECTED); i >= 0; i = ListView_GetNextItem(hwndServices, i, LVNI_SELECTED))
        if (i < int(serviceRows.size())) result.push_back(services[serviceRows[i]]);
    return result;
}

void App::ShowServiceContextMenu() {
    const auto selected = SelectedServices();
    if (selected.empty()) return;
    bool running = false, stopped = false;
    for (const auto& service : selected) {
        if (service.state == SERVICE_RUNNING) running = true;
        if (service.state == SERVICE_STOPPED) stopped = true;
    }
    const bool hasProcess = selected.size() == 1 && selected.front().pid != 0;

    POINT pt{};
    GetCursorPos(&pt);
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING | (stopped ? 0 : MF_GRAYED), ID_SVC_START, Tr(Str::SvcStart));
    AppendMenuW(menu, MF_STRING | (running ? 0 : MF_GRAYED), ID_SVC_STOP, Tr(Str::SvcStop));
    AppendMenuW(menu, MF_STRING | (running ? 0 : MF_GRAYED), ID_SVC_RESTART, Tr(Str::SvcRestart));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (hasProcess ? 0 : MF_GRAYED), ID_CTX_GO_DETAILS, Tr(Str::CtxGoDetails));
    AppendMenuW(menu, MF_STRING, ID_SVC_OPEN_MSC, Tr(Str::SvcOpenConsole));
    const int command = int(TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr));
    DestroyMenu(menu);
    OnCommand(command);
}

void App::ControlService(DWORD command) {
    const auto selected = SelectedServices();
    if (selected.empty()) return;
    const SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) {
        ShowError(util::SystemMessage(GetLastError()));
        return;
    }
    const Str verb = command == ID_SVC_START ? Str::VerbStarted : command == ID_SVC_STOP ? Str::VerbStopped : Str::VerbRestarted;
    for (const auto& service : selected) {
        const DWORD access = command == ID_SVC_START ? SERVICE_START : SERVICE_STOP | SERVICE_QUERY_STATUS;
        const SC_HANDLE handle = OpenServiceW(scm, service.name.c_str(), access);
        bool ok = false;
        DWORD error = ERROR_SUCCESS;
        if (handle) {
            SERVICE_STATUS status{};
            if (command == ID_SVC_START) {
                ok = StartServiceW(handle, 0, nullptr) != 0;
            } else {
                ok = ::ControlService(handle, SERVICE_CONTROL_STOP, &status) != 0;
                if (ok && command == ID_SVC_RESTART) ok = StartServiceW(handle, 0, nullptr) != 0;
            }
            if (!ok) error = GetLastError();
            CloseServiceHandle(handle);
        } else {
            error = GetLastError();
        }
        if (!ok) {
            ShowError(util::Format(Tr(Str::ErrService), Tr(verb), service.name + L": " + util::SystemMessage(error)));
            break;
        }
    }
    CloseServiceHandle(scm);
    servicesWanted_ = true;
    RefreshNow();
}
