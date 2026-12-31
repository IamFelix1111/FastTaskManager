// SPDX-FileCopyrightText: 2026 IamFelix1111
// SPDX-License-Identifier: LGPL-3.0-or-later
// details.cpp - the Details tab: one row per process instance, sortable columns.
#include "app.h"
#include "resource.h"
#include "strings.h"
#include "util.h"

std::wstring App::DetailCellText(int index, int col) const {
    const ProcRow* p = Proc(index);
    if (!p) return L"";
    switch (col) {
    case 0: return p->name;
    case 1: return std::to_wstring(p->key.pid);
    case 2: return Tr(p->suspended ? Str::StateSuspended : Str::StateRunning);
    case 3: {
        const KeyMeta* meta = KeyMetaFor(p->key);
        return meta ? meta->user : L"";
    }
    case 4: return util::CpuText(p->cpu);
    case 5: return util::MemoryKbText(p->privateWs);
    case 6: return util::ByteRateText(p->ioBps);
    case 7: {
        const PathMeta* meta = MetaFor(*p);
        return meta ? meta->description : L"";
    }
    default:
        return L"";
    }
}

void App::SetHeaderArrows(HWND list, int column, bool ascending) {
    const HWND header = ListView_GetHeader(list);
    if (!header) return;
    const int columns = Header_GetItemCount(header);
    for (int i = 0; i < columns; ++i) {
        HDITEMW item{};
        item.mask = HDI_FORMAT;
        if (!Header_GetItem(header, i, &item)) continue;
        const int arrows = i == column ? (ascending ? HDF_SORTUP : HDF_SORTDOWN) : 0;
        const int wanted = (item.fmt & ~(HDF_SORTUP | HDF_SORTDOWN)) | arrows;
        if (wanted == item.fmt) continue;      // unchanged: no header repaint on every refresh
        item.fmt = wanted;
        Header_SetItem(header, i, &item);
    }
}

void App::UpdateDetailList() {
    if (!snap || !hwndDetails) return;

    // The selection follows processes, not row numbers.
    std::vector<ProcKey> selected;
    for (int i = ListView_GetNextItem(hwndDetails, -1, LVNI_SELECTED); i >= 0; i = ListView_GetNextItem(hwndDetails, i, LVNI_SELECTED))
        if (i < int(detailKeys_.size())) selected.push_back(detailKeys_[i]);
    const int focused = ListView_GetNextItem(hwndDetails, -1, LVNI_FOCUSED);
    const ProcKey focusKey = focused >= 0 && focused < int(detailKeys_.size()) ? detailKeys_[focused] : ProcKey{};

    const int count = int(snap->procs.size());
    const int oldCount = int(detailRows.size());
    detailRows.resize(count);
    for (int i = 0; i < count; ++i) detailRows[i] = i;

    const auto userOf = [this](const ProcRow& p) { const KeyMeta* meta = KeyMetaFor(p.key); return meta ? meta->user : L""; };
    const auto descriptionOf = [this](const ProcRow& p) { const PathMeta* meta = MetaFor(p); return meta ? meta->description : L""; };
    const auto compare = [&](int a, int b) {
        const ProcRow& pa = snap->procs[a];
        const ProcRow& pb = snap->procs[b];
        int r = 0;
        switch (detailSortCol) {
        case 0: r = CompareStringOrdinal(pa.name.c_str(), -1, pb.name.c_str(), -1, TRUE) - 2; break;
        case 1: r = (pa.key.pid > pb.key.pid) - (pa.key.pid < pb.key.pid); break;
        case 2: r = int(pa.suspended) - int(pb.suspended); break;
        case 3: r = CompareStringOrdinal(userOf(pa).c_str(), -1, userOf(pb).c_str(), -1, TRUE) - 2; break;
        case 4: r = (pa.cpu > pb.cpu) - (pa.cpu < pb.cpu); break;
        case 5: r = (pa.privateWs > pb.privateWs) - (pa.privateWs < pb.privateWs); break;
        case 6: r = (pa.ioBps > pb.ioBps) - (pa.ioBps < pb.ioBps); break;
        case 7: r = CompareStringOrdinal(descriptionOf(pa).c_str(), -1, descriptionOf(pb).c_str(), -1, TRUE) - 2; break;
        default: break;
        }
        if (r == 0 && detailSortCol != 0) r = CompareStringOrdinal(pa.name.c_str(), -1, pb.name.c_str(), -1, TRUE) - 2;
        return detailSortAsc ? r < 0 : r > 0;
    };
    std::stable_sort(detailRows.begin(), detailRows.end(), compare);
    detailKeys_.resize(count);                 // the keys of the rows as they are shown now
    for (int i = 0; i < count; ++i) detailKeys_[i] = snap->procs[detailRows[i]].key;

    ListView_SetItemState(hwndDetails, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);   // the control scrolls its selected item into view when the count changes; restored after
    SendMessageW(hwndDetails, LVM_SETITEMCOUNT, WPARAM(count), LPARAM(LVSICF_NOINVALIDATEALL | (count == oldCount ? LVSICF_NOSCROLL : 0)));
    ListView_SetItemState(hwndDetails, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    int focusIndex = -1, reveal = -1;
    for (int i = 0; i < count; ++i) {
        const ProcRow& p = snap->procs[detailRows[i]];
        if (std::find(selected.begin(), selected.end(), p.key) != selected.end()) ListView_SetItemState(hwndDetails, i, LVIS_SELECTED, LVIS_SELECTED);
        if (p.key == focusKey) focusIndex = i;
        if (selectDetailsPid_ && p.key.pid == selectDetailsPid_ && reveal < 0) reveal = i;
    }
    if (reveal >= 0) {                        // came from "Go to details": select and show that process
        ListView_SetItemState(hwndDetails, -1, 0, LVIS_SELECTED);
        ListView_SetItemState(hwndDetails, reveal, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(hwndDetails, reveal, FALSE);
        selectDetailsPid_ = 0;
    } else if (focusIndex >= 0 && ListView_IsItemVisible(hwndDetails, focusIndex)) {   // off-screen focus would scroll back
        ListView_SetItemState(hwndDetails, focusIndex, LVIS_FOCUSED, LVIS_FOCUSED);
    }
    FitColumns();                         // a scroll bar that appeared or vanished changes the width
    if (count > 0) {
        const int first = ListView_GetTopIndex(hwndDetails);
        ListView_RedrawItems(hwndDetails, first, (std::min)(count - 1, first + ListView_GetCountPerPage(hwndDetails) + 1));
    }
    SetHeaderArrows(hwndDetails, detailSortCol, detailSortAsc);
    UpdateWindow(hwndDetails);
}

void App::SelectDetailsByPid(ULONG_PTR pid) {
    selectDetailsPid_ = pid;
    ShowTab(Tab::Details);
}

LRESULT App::OnDetailNotify(NMHDR* nm) {
    switch (nm->code) {
    case LVN_GETDISPINFOW: {
        auto* info = reinterpret_cast<NMLVDISPINFOW*>(nm);
        const int row = int(info->item.iItem);
        if (row < 0 || row >= int(detailRows.size())) return 0;
        const int index = detailRows[row];
        if (info->item.mask & LVIF_TEXT) {
            const std::wstring text = DetailCellText(index, info->item.iSubItem);
            StringCchCopyW(info->item.pszText, info->item.cchTextMax, text.c_str());
        }
        if (info->item.mask & LVIF_IMAGE && info->item.iSubItem == 0) {
            const ProcRow* p = Proc(index);
            info->item.iImage = p ? IconFor(*p) : I_IMAGENONE;
        }
        return 0;
    }
    case LVN_COLUMNCLICK: {
        const int column = reinterpret_cast<NMLISTVIEW*>(nm)->iSubItem;
        if (column != detailSortCol) {
            detailSortCol = column;
            detailSortAsc = column == 0 || column == 3 || column == 7;      // text columns start upwards
        } else {
            detailSortAsc = !detailSortAsc;
        }
        UpdateDetailList();
        return 0;
    }
    case LVN_KEYDOWN:
        if (reinterpret_cast<NMLVKEYDOWN*>(nm)->wVKey == VK_DELETE) EndSelectedTasks(false);
        return 0;
    default:
        return 0;
    }
}

void App::ShowDetailContextMenu() {
    const int row = ListView_GetNextItem(hwndDetails, -1, LVNI_SELECTED);
    if (row < 0 || row >= int(detailRows.size())) return;
    const ProcRow& p = snap->procs[detailRows[row]];

    HMENU priorities = CreatePopupMenu();
    AppendMenuW(priorities, MF_STRING, ID_CTX_PRIORITY_FIRST, Tr(Str::PrioRealtime));
    AppendMenuW(priorities, MF_STRING, ID_CTX_PRIORITY_FIRST + 1, Tr(Str::PrioHigh));
    AppendMenuW(priorities, MF_STRING, ID_CTX_PRIORITY_FIRST + 2, Tr(Str::PrioAboveNormal));
    AppendMenuW(priorities, MF_STRING, ID_CTX_PRIORITY_FIRST + 3, Tr(Str::PrioNormal));
    AppendMenuW(priorities, MF_STRING, ID_CTX_PRIORITY_FIRST + 4, Tr(Str::PrioBelowNormal));
    AppendMenuW(priorities, MF_STRING, ID_CTX_PRIORITY_FIRST + 5, Tr(Str::PrioLow));
    if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(p.key.pid))) {
        static const DWORD classes[6] = { REALTIME_PRIORITY_CLASS, HIGH_PRIORITY_CLASS, ABOVE_NORMAL_PRIORITY_CLASS, NORMAL_PRIORITY_CLASS, BELOW_NORMAL_PRIORITY_CLASS, IDLE_PRIORITY_CLASS };
        const DWORD current = GetPriorityClass(h);
        CloseHandle(h);
        for (int i = 0; i < 6; ++i) if (classes[i] == current) CheckMenuItem(priorities, ID_CTX_PRIORITY_FIRST + i, MF_BYCOMMAND | MF_CHECKED);
    }

    bool hostsServices = false;
    for (const auto& service : services) if (service.pid == p.key.pid && service.state == SERVICE_RUNNING) hostsServices = true;

    POINT pt{};
    GetCursorPos(&pt);
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, ID_CTX_END_TASK, Tr(Str::CtxEndTask));
    AppendMenuW(menu, MF_STRING, ID_CTX_END_TREE, Tr(Str::CtxEndTree));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(priorities), Tr(Str::CtxSetPriority));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (hostsServices ? 0 : MF_GRAYED), ID_CTX_GO_SERVICES, Tr(Str::CtxGoServices));
    AppendMenuW(menu, MF_STRING | (p.path.empty() ? MF_GRAYED : 0), ID_CTX_OPEN_LOCATION, Tr(Str::CtxOpenLocation));
    AppendMenuW(menu, MF_STRING | (p.path.empty() ? MF_GRAYED : 0), ID_CTX_PROPERTIES, Tr(Str::CtxProperties));
    AppendMenuW(menu, MF_STRING, ID_CTX_SEARCH_ONLINE, Tr(Str::CtxSearchOnline));
    SetMenuDefaultItem(menu, ID_CTX_END_TASK, FALSE);
    const int command = int(TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr));
    DestroyMenu(menu);
    DestroyMenu(priorities);
    OnCommand(command);
}
