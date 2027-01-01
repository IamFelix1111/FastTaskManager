// SPDX-FileCopyrightText: 2026 IamFelix1111
// SPDX-License-Identifier: LGPL-3.0-or-later
// processes.cpp - the Processes tab.
//
// Like Task Manager's Processes tab the rows fall into three groups (apps,
// background processes, Windows processes).  A row stands for one image; its
// instances are nested underneath and the row is expanded with the chevron.
#include "app.h"
#include "resource.h"
#include "strings.h"
#include "util.h"

namespace {

COLORREF SelectedTextColor(App& app) {
    COLORREF color = CLR_INVALID;
    if (app.listTheme && SUCCEEDED(GetThemeColor(app.listTheme, LVP_LISTITEM, LISS_SELECTED, TMT_TEXTCOLOR, &color)) && color != CLR_INVALID)
        return color;
    return GetSysColor(COLOR_HIGHLIGHTTEXT);
}

// The same Explorer-style highlight the control paints for the other cells.
void DrawCellBackground(App& app, HDC dc, const RECT& cell, bool selected) {
    if (selected) {
        const int stateId = GetFocus() == app.hwndProc ? LISS_SELECTED : LISS_SELECTEDNOTFOCUS;
        if (app.listTheme && SUCCEEDED(DrawThemeBackground(app.listTheme, dc, LVP_LISTITEM, stateId, &cell, nullptr))) return;
        HBRUSH brush = CreateSolidBrush(GetSysColor(COLOR_HIGHLIGHT));
        FillRect(dc, &cell, brush);
        DeleteObject(brush);
        return;
    }
    HBRUSH brush = CreateSolidBrush(GetSysColor(COLOR_WINDOW));
    FillRect(dc, &cell, brush);
    DeleteObject(brush);
}

void DrawChevron(HDC dc, int x, int cy, int s, bool expanded) {
    POINT pts[3];
    if (expanded) {
        pts[0] = POINT{ x, cy - s + 1 };
        pts[1] = POINT{ x + 2 * s, cy - s + 1 };
        pts[2] = POINT{ x + s, cy + s - 1 };
    } else {
        pts[0] = POINT{ x + 1, cy - s };
        pts[1] = POINT{ x + 1, cy + s };
        pts[2] = POINT{ x + s + 1, cy };
    }
    const HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(DC_BRUSH));
    const HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    SetDCBrushColor(dc, RGB(96, 96, 96));
    Polygon(dc, pts, 3);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
}

// The first column is painted here: chevron, icon and name, nested for children.
void DrawNameCell(App& app, HDC dc, int row) {
    const HWND list = app.hwndProc;
    RECT cell{};
    if (!ListView_GetSubItemRect(list, row, 0, LVIR_BOUNDS, &cell)) return;
    const UINT state = ListView_GetItemState(list, row, LVIS_SELECTED | LVIS_FOCUSED);
    const bool selected = (state & LVIS_SELECTED) != 0;
    DrawCellBackground(app, dc, cell, selected);

    const ProcListRow& r = app.rows[row];
    const int cy = (cell.top + cell.bottom) / 2;
    int x = cell.left + app.Scale(6);
    int icon = I_IMAGENONE;
    COLORREF color = GetSysColor(COLOR_WINDOWTEXT);
    if (r.kind == ProcRowHeader) {
        if (row > 0) {                       // a hairline between a group and the rows above it
            HBRUSH brush = CreateSolidBrush(RGB(229, 229, 229));
            RECT line{ cell.left, cell.top, cell.right, cell.top + 1 };
            FillRect(dc, &line, brush);
            DeleteObject(brush);
        }
    } else {
        x = cell.left + app.Scale(4);
        const ProcGroup& group = app.groups[r.group];
        if (r.kind == ProcRowChild) {
            x += app.Scale(12) + app.Scale(14);              // nested under its parent row
        } else if (group.procs.size() > 1) {
            const bool open = app.expanded.count(group.key) != 0;
            DrawChevron(dc, x + 1, cy, app.Scale(4), open);
            if (open) color = GetSysColor(COLOR_GRAYTEXT);    // like Task Manager: an expanded row steps back
            x += app.Scale(12);
        } else {
            x += app.Scale(12);                               // keep the icons aligned with rows that have a chevron
        }
        x += app.Scale(2);
        if (r.kind == ProcRowChild) icon = app.IconFor(*app.Proc(r.proc));
        else icon = app.groupView[r.group].icon;
    }

    if (selected) color = SelectedTextColor(app);
    if (icon != I_IMAGENONE && app.sysIcons) {
        int w = 16, h = 16;
        ImageList_GetIconSize(app.sysIcons, &w, &h);
        ImageList_Draw(app.sysIcons, icon, dc, x, cell.top + (cell.bottom - cell.top - h) / 2, ILD_TRANSPARENT);
        x += w + app.Scale(5);
    }

    const std::wstring text = app.ProcCellText(row, 0);
    const HGDIOBJ old = SelectObject(dc, app.font ? app.font : GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    RECT textRect{ x, cell.top, cell.right - app.Scale(4), cell.bottom };
    DrawTextW(dc, text.c_str(), -1, &textRect, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(dc, old);
}

// One pass per cell: background then text.  The control draws nothing for a skipped subitem,
// so nothing can flash between an erase and a text draw (the white flicker the other columns had).
void DrawProcCell(App& app, HDC dc, int row, int col) {
    const HWND list = app.hwndProc;
    RECT cell{};
    if (!ListView_GetSubItemRect(list, row, col, LVIR_BOUNDS, &cell)) return;
    const UINT state = ListView_GetItemState(list, row, LVIS_SELECTED);
    const bool selected = (state & LVIS_SELECTED) != 0;
    DrawCellBackground(app, dc, cell, selected);

    const ProcListRow& r = app.rows[row];
    COLORREF color = GetSysColor(COLOR_WINDOWTEXT);
    if (selected) color = SelectedTextColor(app);
    else if (r.kind == ProcRowGroup && app.expanded.count(app.groups[r.group].key)) color = GetSysColor(COLOR_GRAYTEXT);

    const std::wstring text = app.ProcCellText(row, col);
    if (text.empty()) return;
    const HGDIOBJ old = SelectObject(dc, app.font ? app.font : GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    RECT textRect{ cell.left + app.Scale(6), cell.top, cell.right - app.Scale(6), cell.bottom };
    const UINT format = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX | (col >= 2 ? DT_RIGHT : DT_LEFT);
    DrawTextW(dc, text.c_str(), -1, &textRect, format);
    SelectObject(dc, old);
}

LRESULT OnProcCustomDraw(App& app, NMLVCUSTOMDRAW* cd) {
    switch (cd->nmcd.dwDrawStage) {
    case CDDS_PREPAINT:
        return CDRF_NOTIFYITEMDRAW;
    case CDDS_ITEMPREPAINT: {
        // The whole row in one pass.  Group header rows get their cells painted here too:
        // skipping their subitems left the row blank once every cell became custom-drawn.
        const int row = int(cd->nmcd.dwItemSpec);
        if (row < 0 || row >= int(app.rows.size())) return CDRF_DODEFAULT;
        const int columns = Header_GetItemCount(ListView_GetHeader(app.hwndProc));
        for (int col = 0; col < columns; ++col) {
            if (col == 0) DrawNameCell(app, cd->nmcd.hdc, row);
            else DrawProcCell(app, cd->nmcd.hdc, row, col);
        }
        return CDRF_SKIPDEFAULT;
    }
    default:
        return CDRF_DODEFAULT;
    }
}

} // namespace

std::wstring App::ProcCellText(int row, int col) const {
    if (row < 0 || row >= int(rows.size())) return L"";
    const ProcListRow& r = rows[row];
    if (r.kind == ProcRowHeader) {
        if (col != 0) return L"";
        if (r.group == CatWindows) return Tr(Str::GroupWindows);     // a header's "group" is the category; no count here, like Task Manager
        return util::Format(Tr(static_cast<Str>(int(Str::GroupApps) + r.group)), std::to_wstring(r.proc));
    }
    if (r.kind == ProcRowGroup) {
        const GroupView& view = groupView[r.group];
        switch (col) {
        case 0: return view.text;
        case 1: return Tr(view.suspended ? Str::StateSuspended : Str::StateRunning);
        case 2: return util::CpuText(view.cpu);
        case 3: return util::MemoryText(view.privateWs);
        case 4: return util::ByteRateText(view.io);
        default: return L"";
        }
    }
    const ProcRow* p = Proc(r.proc);
    if (!p) return L"";
    switch (col) {
    case 0: {
        std::wstring text = FriendlyName(r.proc);
        const auto it = windowTitle.find(p->key.pid);
        if (it != windowTitle.end() && !it->second.empty()) text += L"  [" + it->second + L"]";
        return text;
    }
    case 1: return Tr(p->suspended ? Str::StateSuspended : Str::StateRunning);
    case 2: return util::CpuText(p->cpu);
    case 3: return util::MemoryText(p->privateWs);
    case 4: return util::ByteRateText(p->ioBps);
    default: return L"";
    }
}

std::wstring App::RowKey(int row) const {
    return row >= 0 && row < int(rowKeys_.size()) ? rowKeys_[row] : std::wstring();
}

// What selection and keyboard navigation remember a row by.  The keys are computed when the rows
// are built and stay with them, so they never depend on the process indexes of a newer snapshot:
// when a process starts or ends, every index after it moves, and a selection looked up by index
// would land on a different process.
std::wstring RowKeyOf(const App& app, int row) {
    const ProcListRow& r = app.rows[row];
    if (r.kind == ProcRowHeader) return L"";
    if (r.kind == ProcRowGroup) return L"g:" + app.groups[r.group].key;
    const ProcRow* p = app.Proc(r.proc);
    return p ? L"p:" + std::to_wstring(p->key.pid) + L":" + std::to_wstring(p->key.createTime) : L"";
}

void App::BuildProcessRows() {
    rows.clear();
    rowKeys_.clear();
    groupView.clear();
    windowTitle.clear();
    if (!snap) return;

    for (const auto& w : snap->windows) windowTitle.emplace(w.pid, w.title);

    GroupingInput input;
    input.snap = snap.get();
    input.friendlyName = [this](int index) { return FriendlyName(index); };
    input.serviceNames = [this](ULONG_PTR pid) { return ServiceNamesFor(pid); };
    groups = BuildProcessGroups(input);

    const auto nameOf = [this](int index) { return FriendlyName(index); };
    groupView.resize(groups.size());
    int categoryCount[3] = { 0, 0, 0 };
    for (size_t g = 0; g < groups.size(); ++g) {
        ProcGroup& group = groups[g];
        GroupView& view = groupView[g];
        for (int index : group.procs) {
            const ProcRow& p = snap->procs[index];
            view.cpu += p.cpu;
            view.io += p.ioBps;
            view.privateWs += p.privateWs;
        }
        view.suspended = true;
        for (int index : group.procs) if (!snap->procs[index].suspended) { view.suspended = false; break; }
        view.icon = IconFor(snap->procs[group.procs.front()]);
        view.text = group.displayName + (group.procs.size() > 1 ? util::Format(L" ({0})", std::to_wstring(group.procs.size())) : L"");
        ++categoryCount[group.category];
        std::stable_sort(group.procs.begin(), group.procs.end(), [&](int a, int b) {
            const int r = CompareProcRows(*snap, a, b, procSortCol, nameOf);
            return procSortAsc ? r < 0 : r > 0;
        });
    }

    auto compareGroups = [&](int a, int b) {
        const GroupView& va = groupView[a];
        const GroupView& vb = groupView[b];
        int r = 0;
        switch (procSortCol) {
        case 1: r = int(va.suspended) - int(vb.suspended); break;
        case 2: r = (va.cpu > vb.cpu) - (va.cpu < vb.cpu); break;
        case 3: r = (va.privateWs > vb.privateWs) - (va.privateWs < vb.privateWs); break;
        case 4: r = (va.io > vb.io) - (va.io < vb.io); break;
        default: break;
        }
        if (r == 0) r = CompareStringOrdinal(groups[a].displayName.c_str(), -1, groups[b].displayName.c_str(), -1, TRUE) - 2;
        return procSortAsc ? r < 0 : r > 0;
    };

    std::vector<int> order(groups.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = int(i);
    std::stable_sort(order.begin(), order.end(), compareGroups);

    std::unordered_set<std::wstring> liveKeys;
    for (int category = 0; category < 3; ++category) {
        if (categoryCount[category] == 0) continue;
        rows.push_back(ProcListRow{ ProcRowHeader, category, categoryCount[category] });
        for (int g : order) {
            ProcGroup& group = groups[g];
            if (group.category != category) continue;
            liveKeys.insert(group.key);
            rows.push_back(ProcListRow{ ProcRowGroup, g, -1 });
            if (group.procs.size() > 1 && expanded.count(group.key)) {
                for (int index : group.procs) rows.push_back(ProcListRow{ ProcRowChild, g, index });
            }
        }
    }
    for (auto it = expanded.begin(); it != expanded.end();) it = liveKeys.count(*it) ? std::next(it) : expanded.erase(it);

    rowKeys_.resize(rows.size());
    for (size_t i = 0; i < rows.size(); ++i) rowKeys_[i] = RowKeyOf(*this, int(i));
}

void App::UpdateProcessList() {
    if (!hwndProc) return;
    // Remember the selection by process, so a re-sort or a new snapshot never drops it.
    std::vector<std::wstring> selectedKeys;
    std::wstring focusKey;
    const int oldCount = ListView_GetItemCount(hwndProc);
    for (int i = ListView_GetNextItem(hwndProc, -1, LVNI_SELECTED); i >= 0; i = ListView_GetNextItem(hwndProc, i, LVNI_SELECTED))
        selectedKeys.push_back(RowKey(i));
    const int focused = ListView_GetNextItem(hwndProc, -1, LVNI_FOCUSED);
    if (focused >= 0) focusKey = RowKey(focused);

    BuildProcessRows();

    const int count = int(rows.size());
    ListView_SetItemState(hwndProc, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);   // the control scrolls its selected item into view when the count changes; the selection is restored right after
    SendMessageW(hwndProc, LVM_SETITEMCOUNT, WPARAM(count), LPARAM(LVSICF_NOINVALIDATEALL | (count == oldCount ? LVSICF_NOSCROLL : 0)));
    if (!selectedKeys.empty()) {
        ListView_SetItemState(hwndProc, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
        int focusIndex = -1;
        for (int i = 0; i < count; ++i) {
            const std::wstring key = RowKey(i);
            if (std::find(selectedKeys.begin(), selectedKeys.end(), key) == selectedKeys.end()) continue;
            ListView_SetItemState(hwndProc, i, LVIS_SELECTED, LVIS_SELECTED);
            if (key == focusKey) focusIndex = i;
        }
        if (focusIndex >= 0 && ListView_IsItemVisible(hwndProc, focusIndex))      // focusing an off-screen row would scroll the list back to it
            ListView_SetItemState(hwndProc, focusIndex, LVIS_FOCUSED, LVIS_FOCUSED);
    }
    UpdateEndTaskState();                 // the footer button needs a selected row
    FitColumns();                         // a scroll bar that appeared or vanished changes the width
    if (count > 0) {                      // only the rows on screen are repainted
        const int first = ListView_GetTopIndex(hwndProc);
        const int last = (std::min)(count - 1, first + ListView_GetCountPerPage(hwndProc) + 1);
        ListView_RedrawItems(hwndProc, first, last);
    }
    SetHeaderArrows(hwndProc, procSortCol, procSortAsc);
    UpdateWindow(hwndProc);
}

void App::ToggleGroup(int rowIndex) {
    if (rowIndex < 0 || rowIndex >= int(rows.size()) || rows[rowIndex].kind != ProcRowGroup) return;
    const std::wstring key = groups[rows[rowIndex].group].key;
    if (!expanded.erase(key)) expanded.insert(key);
    UpdateProcessList();
}

std::vector<ProcKey> App::SelectedProcKeys() const {
    std::vector<ProcKey> keys;
    if (!snap) return keys;
    if (tab == Tab::Details) {                      // the same commands work on the Details tab
        for (int i = ListView_GetNextItem(hwndDetails, -1, LVNI_SELECTED); i >= 0; i = ListView_GetNextItem(hwndDetails, i, LVNI_SELECTED))
            if (i < int(detailKeys_.size())) keys.push_back(detailKeys_[i]);
        return keys;
    }
    for (int i = ListView_GetNextItem(hwndProc, -1, LVNI_SELECTED); i >= 0; i = ListView_GetNextItem(hwndProc, i, LVNI_SELECTED)) {
        if (i >= int(rows.size()) || rows[i].kind == ProcRowHeader) continue;
        if (rows[i].kind == ProcRowGroup) {
            for (int index : groups[rows[i].group].procs)
                if (const ProcRow* p = Proc(index); p) keys.push_back(p->key);
        } else if (const ProcRow* p = Proc(rows[i].proc)) {
            keys.push_back(p->key);
        }
    }
    return keys;
}

void App::ShowProcContextMenu() {
    // Right-click on a row that is not selected moves the selection to it (like Explorer).
    POINT pt{};
    GetCursorPos(&pt);
    LVHITTESTINFO hit{};
    hit.pt = pt;
    ScreenToClient(hwndProc, &hit.pt);
    const int row = ListView_HitTest(hwndProc, &hit);
    if (row >= 0 && rows[row].kind == ProcRowHeader) return;
    if (row >= 0 && !(ListView_GetItemState(hwndProc, row, LVIS_SELECTED) & LVIS_SELECTED)) {
        ListView_SetItemState(hwndProc, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_SetItemState(hwndProc, row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    }
    const int firstRow = ListView_GetNextItem(hwndProc, -1, LVNI_SELECTED);
    if (firstRow < 0) return;
    HMENU menu = BuildProcContextMenu(firstRow);
    if (!menu) return;
    const int command = int(TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr));
    DestroyMenu(menu);
    if (command == ID_CTX_EXPAND) ToggleGroup(firstRow);
    else if (command) OnCommand(command);
}

HMENU App::BuildProcContextMenu(int firstRow) {
    if (firstRow < 0 || firstRow >= int(rows.size()) || !snap) return nullptr;
    const ProcListRow& first = rows[firstRow];
    const ProcGroup& group = groups[first.group];
    const ProcRow* firstProc = Proc(first.kind == ProcRowChild ? first.proc : group.procs.front());
    if (!firstProc) return nullptr;
    const bool single = ListView_GetSelectedCount(hwndProc) == 1;

    HMENU menu = CreatePopupMenu();
    if (!menu) return nullptr;
    AppendMenuW(menu, MF_STRING | (group.category == CatApp ? 0 : MF_GRAYED), ID_CTX_SWITCH_TO, Tr(Str::CtxSwitchTo));
    AppendMenuW(menu, MF_STRING, ID_CTX_END_TASK, Tr(Str::CtxEndTask));
    AppendMenuW(menu, MF_STRING, ID_CTX_END_TREE, Tr(Str::CtxEndTree));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, ID_CTX_GO_DETAILS, Tr(Str::CtxGoDetails));
    bool hostsServices = false;
    for (const auto& service : services) if (service.pid == firstProc->key.pid && service.state == SERVICE_RUNNING) hostsServices = true;
    AppendMenuW(menu, MF_STRING | (hostsServices ? 0 : MF_GRAYED), ID_CTX_GO_SERVICES, Tr(Str::CtxGoServices));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (firstProc->path.empty() ? MF_GRAYED : 0), ID_CTX_OPEN_LOCATION, Tr(Str::CtxOpenLocation));
    AppendMenuW(menu, MF_STRING | (firstProc->path.empty() ? MF_GRAYED : 0), ID_CTX_PROPERTIES, Tr(Str::CtxProperties));
    AppendMenuW(menu, MF_STRING, ID_CTX_SEARCH_ONLINE, Tr(Str::CtxSearchOnline));
    if (single && first.kind == ProcRowGroup && group.procs.size() > 1) {
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, ID_CTX_EXPAND, Tr(expanded.count(group.key) ? Str::CtxCollapse : Str::CtxExpand));
    }
    SetMenuDefaultItem(menu, ID_CTX_END_TASK, FALSE);
    return menu;
}

LRESULT App::OnProcNotify(NMHDR* nm) {
    switch (nm->code) {
    case LVN_GETDISPINFOW: {
        auto* info = reinterpret_cast<NMLVDISPINFOW*>(nm);
        const int row = int(info->item.iItem);
        if (row < 0 || row >= int(rows.size())) return 0;
        if (info->item.mask & LVIF_TEXT) {
            const std::wstring text = ProcCellText(row, info->item.iSubItem);
            StringCchCopyW(info->item.pszText, info->item.cchTextMax, text.c_str());
        }
        if (info->item.mask & LVIF_IMAGE) info->item.iImage = I_IMAGENONE;   // the first column is custom drawn
        return 0;
    }
    case LVN_COLUMNCLICK: {
        // Text columns sort upwards first, numeric columns downwards first.
        const int column = reinterpret_cast<NMLISTVIEW*>(nm)->iSubItem;
        if (column != procSortCol) {
            procSortCol = column;
            procSortAsc = column <= 1;
        } else {
            procSortAsc = !procSortAsc;
        }
        UpdateProcessList();
        return 0;
    }
    case LVN_ITEMCHANGING: {
        // Group header rows cannot be selected or focused.
        auto* change = reinterpret_cast<NMLISTVIEW*>(nm);
        const int row = change->iItem;
        if (row >= 0 && row < int(rows.size()) && rows[row].kind == ProcRowHeader) {
            const UINT gained = (change->uNewState & ~change->uOldState) & (LVIS_SELECTED | LVIS_FOCUSED);
            if ((change->uChanged & LVIF_STATE) && gained) return TRUE;
        }
        return 0;
    }
    case LVN_ITEMCHANGED:                 // the selection moved: the End task button follows
        if (reinterpret_cast<NMLISTVIEW*>(nm)->uChanged & LVIF_STATE) UpdateEndTaskState();
        return 0;
    case NM_CUSTOMDRAW:
        return OnProcCustomDraw(*this, reinterpret_cast<NMLVCUSTOMDRAW*>(nm));
    case LVN_KEYDOWN:
        if (reinterpret_cast<NMLVKEYDOWN*>(nm)->wVKey == VK_DELETE) EndSelectedTasks(false);
        return 0;
    default:
        return 0;
    }
}

bool App::OnProcKeyDown(WPARAM key) {
    const int count = int(rows.size());
    if (!count || !hwndProc) return false;
    const auto isHeader = [&](int index) { return rows[index].kind == ProcRowHeader; };
    // next row in a direction, skipping headers
    const auto next = [&](int from, int dir) {
        for (int i = from + dir; i >= 0 && i < count; i += dir) if (!isHeader(i)) return i;
        return -1;
    };
    const auto move = [&](int index, bool extend) {
        if (index < 0) return;
        if (extend) {
            int anchor = index;
            for (int i = 0; i < count; ++i) if (RowKey(i) == anchorKey_ && !RowKey(i).empty()) anchor = i;
            ListView_SetItemState(hwndProc, -1, 0, LVIS_SELECTED);
            const int lo = (std::min)(anchor, index), hi = (std::max)(anchor, index);
            for (int i = lo; i <= hi; ++i) if (!isHeader(i)) ListView_SetItemState(hwndProc, i, LVIS_SELECTED, LVIS_SELECTED);
        } else {
            ListView_SetItemState(hwndProc, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
            ListView_SetItemState(hwndProc, index, LVIS_SELECTED, LVIS_SELECTED);
            anchorKey_ = RowKey(index);
        }
        ListView_SetItemState(hwndProc, -1, 0, LVIS_FOCUSED);
        ListView_SetItemState(hwndProc, index, LVIS_FOCUSED, LVIS_FOCUSED);
        ListView_EnsureVisible(hwndProc, index, FALSE);
    };

    int focused = ListView_GetNextItem(hwndProc, -1, LVNI_FOCUSED);
    const bool shift = GetKeyState(VK_SHIFT) < 0;
    if (key == VK_DOWN || key == VK_UP) {
        // The control would stop on a header row (selection is vetoed), so walk the list here.
        const int dir = key == VK_DOWN ? 1 : -1;
        const int start = focused >= 0 ? focused : (dir > 0 ? -1 : count);
        move(next(start, dir), shift);
        return true;
    }
    if (key == VK_HOME || key == VK_END || key == VK_PRIOR || key == VK_NEXT) {
        const int before = focused;
        DefSubclassProc(hwndProc, WM_KEYDOWN, key, 0);
        int now = ListView_GetNextItem(hwndProc, -1, LVNI_FOCUSED);
        if (now < 0) now = before;
        if (now >= 0 && (isHeader(now) || now == before)) {
            const int dir = (key == VK_HOME || key == VK_PRIOR) ? -1 : 1;
            const int target = next(now, dir) >= 0 ? next(now, dir) : next(now, -dir);
            if (target >= 0 && target != now) move(target, shift);
        }
        return true;
    }
    return false;
}

bool App::OnProcMouseButton(UINT msg, LPARAM pos) {
    if (!hwndProc) return false;
    LVHITTESTINFO hit{};
    hit.pt.x = GET_X_LPARAM(pos);
    hit.pt.y = GET_Y_LPARAM(pos);
    const int row = ListView_HitTest(hwndProc, &hit);
    if (row < 0 || row >= int(rows.size())) return false;
    if (rows[row].kind == ProcRowHeader) return true;          // header rows are inert

    if (msg == WM_LBUTTONDOWN) {
        anchorKey_ = RowKey(row);
        const ProcGroup& group = groups[rows[row].group];
        RECT cell{};
        if (rows[row].kind == ProcRowGroup && group.procs.size() > 1 && ListView_GetSubItemRect(hwndProc, row, 0, LVIR_BOUNDS, &cell)
            && hit.pt.x < cell.left + Scale(18)) {
            ToggleGroup(row);                                  // the chevron toggles without changing the selection
            return true;
        }
        return false;
    }
    if (msg == WM_LBUTTONDBLCLK) {
        const ProcListRow& r = rows[row];
        const ProcGroup& group = groups[r.group];
        if (r.kind == ProcRowGroup && group.procs.size() > 1) ToggleGroup(row);
        else if (group.category == CatApp) SwitchTo(Proc(r.kind == ProcRowChild ? r.proc : group.procs.front())->key.pid);
        return true;
    }
    return false;
}
