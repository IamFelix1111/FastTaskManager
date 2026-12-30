// SPDX-FileCopyrightText: 2026 IamFelix1111
// SPDX-License-Identifier: LGPL-3.0-or-later
// actions.cpp - everything the user can trigger against a process.
#include "app.h"
#include "resource.h"
#include "strings.h"
#include "util.h"
#include <commdlg.h>

typedef LONG NTSTATUS;
extern "C" NTSTATUS NTAPI NtResumeProcess(HANDLE processHandle);

namespace {

// Ending one of these can take Windows down with it; Task Manager asks first.
bool IsCriticalSystemProcess(PCWSTR name) {
    static PCWSTR const kList[] = {
        L"System", L"Registry", L"Memory Compression", L"Secure System", L"smss.exe", L"csrss.exe",
        L"wininit.exe", L"winlogon.exe", L"services.exe", L"lsass.exe",
    };
    for (PCWSTR critical : kList) if (util::IEquals(name, critical)) return true;
    return false;
}

const ProcRow* FindProc(const App& app, const ProcKey& key) {
    if (!app.snap) return nullptr;
    for (const auto& p : app.snap->procs) if (p.key == key) return &p;
    return nullptr;
}

HWND MainWindowOf(const App& app, ULONG_PTR pid) {
    HWND fallback = nullptr;
    if (!app.snap) return nullptr;
    for (const auto& w : app.snap->windows) {
        if (w.pid != pid || !IsWindow(w.hwnd)) continue;
        if (!IsIconic(w.hwnd)) return w.hwnd;
        fallback = w.hwnd;
    }
    return fallback;
}

} // namespace

void App::EnableDebugPrivilege() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &token)) return;
    TOKEN_PRIVILEGES privileges{};
    privileges.PrivilegeCount = 1;
    LookupPrivilegeValueW(nullptr, SE_DEBUG_NAME, &privileges.Privileges[0].Luid);
    privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    AdjustTokenPrivileges(token, FALSE, &privileges, sizeof(privileges), nullptr, nullptr);
    CloseHandle(token);
}

bool App::TerminateOne(const ProcKey& key, DWORD& error) {
    error = ERROR_SUCCESS;
    const HANDLE process = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_SUSPEND_RESUME, FALSE, DWORD(key.pid));
    if (!process) {
        error = GetLastError();
        return error == ERROR_INVALID_PARAMETER;      // already gone
    }
    // Never act on a PID that a new process has taken over since the snapshot.
    FILETIME created{}, exited{}, kernel{}, user{};
    if (GetProcessTimes(process, &created, &exited, &kernel, &user) && key.createTime) {
        const ULONGLONG value = (ULONGLONG(created.dwHighDateTime) << 32) | created.dwLowDateTime;
        if (value != (ULONGLONG)key.createTime) {
            CloseHandle(process);
            return true;
        }
    }
    // A process whose threads are suspended cannot run its own termination: resume first.
    NtResumeProcess(process);
    const BOOL ok = TerminateProcess(process, 1);
    if (!ok) error = GetLastError();
    CloseHandle(process);
    return ok != 0;
}

void App::EndProcesses(const std::vector<ProcKey>& keys, bool tree) {
    if (!snap || keys.empty()) return;

    // Targets; for a tree the descendants go first (children before parents).
    std::vector<const ProcRow*> all;
    std::unordered_set<ProcKey, ProcKeyHash> wanted;
    for (const auto& p : snap->procs) {
        if (std::find(keys.begin(), keys.end(), p.key) != keys.end()) {
            all.push_back(&p);
            wanted.insert(p.key);
        }
    }
    if (tree) {
        std::vector<const ProcRow*> frontier = all;
        while (!frontier.empty()) {
            std::vector<const ProcRow*> next;
            for (const ProcRow* parent : frontier) {
                for (const auto& child : snap->procs) {
                    // a real child is younger than its parent; otherwise the PID was reused
                    if (child.key.pid == 0 || child.parentPid != parent->key.pid || child.key.createTime < parent->key.createTime) continue;
                    if (wanted.insert(child.key).second) {
                        all.push_back(&child);
                        next.push_back(&child);
                    }
                }
            }
            frontier.swap(next);
        }
        std::reverse(all.begin(), all.end());
    }

    for (const ProcRow* p : all) {
        if (!IsCriticalSystemProcess(p->name.c_str())) continue;
        const int answer = MessageBoxW(hwnd, util::Format(Tr(Str::WarnEndSystem), p->name).c_str(), Tr(Str::AppName),
                                       MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
        if (answer != IDYES) return;
    }

    for (const ProcRow* p : all) {
        const HWND window = tree ? nullptr : MainWindowOf(*this, p->key.pid);
        if (window) {
            // An application is asked to close first; if it ignores that, it is ended after a moment.
            PostMessageW(window, WM_CLOSE, 0, 0);
            pendingEnd_.push_back(p->key);
            continue;
        }
        DWORD error = ERROR_SUCCESS;
        if (!TerminateOne(p->key, error)) {
            if (error == ERROR_ACCESS_DENIED && !elevated) {
                if (MessageBoxW(hwnd, Tr(Str::AskElevation), Tr(Str::AppName), MB_YESNO | MB_ICONQUESTION) == IDYES) RestartElevated();
                return;
            }
            ShowError(util::Format(Tr(Str::ErrTerminate), p->name) + L"\n" + util::SystemMessage(error));
        }
    }
    if (!pendingEnd_.empty()) SetTimer(hwnd, TIMER_ENDTASK_CHECK, 1500, nullptr);
}

void App::EndSelectedTasks(bool tree) {
    EndProcesses(SelectedProcKeys(), tree);
}

void App::SwitchTo(ULONG_PTR pid) {
    const HWND window = MainWindowOf(*this, pid);
    if (!window) return;
    if (IsIconic(window)) ShowWindow(window, SW_RESTORE);
    SetForegroundWindow(window);
    if (minimizeOnUse) ShowWindow(hwnd, SW_MINIMIZE);
}

void App::OpenFileLocation(const ProcRow& p) {
    if (p.path.empty()) return;
    PIDLIST_ABSOLUTE item = ILCreateFromPathW(p.path.c_str());
    if (!item) return;
    // Passing the item itself with no children selects it in its folder.
    SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
    ILFree(item);
}

void App::ShowProperties(const ProcRow& p) {
    if (!p.path.empty()) SHObjectProperties(hwnd, SHOP_FILEPATH, p.path.c_str(), nullptr);
}

void App::SearchOnline(const ProcRow& p) {
    const std::wstring url = L"https://www.bing.com/search?q=" + p.name;
    ShellExecuteW(hwnd, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void App::SetPriority(const std::vector<ProcKey>& keys, int priorityId) {
    if (keys.empty()) return;
    static const DWORD classes[6] = {
        REALTIME_PRIORITY_CLASS, HIGH_PRIORITY_CLASS, ABOVE_NORMAL_PRIORITY_CLASS,
        NORMAL_PRIORITY_CLASS, BELOW_NORMAL_PRIORITY_CLASS, IDLE_PRIORITY_CLASS,
    };
    const int index = priorityId - ID_CTX_PRIORITY_FIRST;
    if (index < 0 || index > 5) return;
    if (classes[index] == REALTIME_PRIORITY_CLASS) {
        const ProcRow* p = FindProc(*this, keys.front());
        const int answer = MessageBoxW(hwnd, util::Format(Tr(Str::WarnRealtime), p ? p->name : L"").c_str(), Tr(Str::AppName),
                                       MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
        if (answer != IDYES) return;
    }
    for (const auto& key : keys) {
        const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_SET_INFORMATION, FALSE, DWORD(key.pid));
        if (!process) continue;
        FILETIME created{}, exited{}, kernel{}, user{};
        ULONGLONG value = 0;
        if (GetProcessTimes(process, &created, &exited, &kernel, &user)) value = (ULONGLONG(created.dwHighDateTime) << 32) | created.dwLowDateTime;
        if (!key.createTime || value == (ULONGLONG)key.createTime) SetPriorityClass(process, classes[index]);
        CloseHandle(process);
    }
}

void App::RestartElevated() {
    // Close this instance first; wWinMain starts the elevated one once the single-instance lock is free.
    restartElevated_ = true;
    DestroyWindow(hwnd);
}

void App::LaunchElevated() {
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring folder = exe;
    const size_t slash = folder.find_last_of(L'\\');
    if (slash != std::wstring::npos) folder.resize(slash);

    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.lpVerb = L"runas";
    info.lpFile = exe;
    info.lpDirectory = folder.c_str();
    info.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&info) && GetLastError() != ERROR_CANCELLED) MessageBoxW(nullptr, util::SystemMessage(GetLastError()).c_str(), Tr(Str::AppName), MB_OK | MB_ICONERROR);
}

namespace {

std::wstring g_runCommand;

void RunCommand(const std::wstring& command) {
    std::wstring folder;
    wchar_t profile[MAX_PATH]{};
    const DWORD n = GetEnvironmentVariableW(L"USERPROFILE", profile, MAX_PATH);
    if (n && n < MAX_PATH) folder = profile;

    std::wstring line = command;                // CreateProcess may write into the command line
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, folder.empty() ? nullptr : folder.c_str(), &startup, &process)) {
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        return;
    }
    // Not an executable by itself: let the shell open it (documents, folders, URIs).
    ShellExecuteW(nullptr, L"open", command.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

INT_PTR CALLBACK RunDialogProc(HWND dialog, UINT msg, WPARAM wp, LPARAM) {
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowTextW(dialog, Tr(Str::DlgRunTitle));
        SetDlgItemTextW(dialog, IDC_STATIC, Tr(Str::DlgRunPrompt));
        SetDlgItemTextW(dialog, IDC_RUN_BROWSE, Tr(Str::DlgBrowse));
        SetDlgItemTextW(dialog, IDOK, Tr(Str::DlgOk));
        SetDlgItemTextW(dialog, IDCANCEL, Tr(Str::DlgCancel));
        SendDlgItemMessageW(dialog, IDC_RUN_EDIT, EM_LIMITTEXT, 1000, 0);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDOK: {
            wchar_t command[1024]{};
            GetDlgItemTextW(dialog, IDC_RUN_EDIT, command, ARRAYSIZE(command));
            g_runCommand = command;
            const size_t first = g_runCommand.find_first_not_of(L" \t");
            if (first == std::wstring::npos) return TRUE;
            const size_t last = g_runCommand.find_last_not_of(L" \t");
            g_runCommand = g_runCommand.substr(first, last - first + 1);
            EndDialog(dialog, IDOK);
            return TRUE;
        }
        case IDCANCEL:
            EndDialog(dialog, IDCANCEL);
            return TRUE;
        case IDC_RUN_BROWSE: {
            wchar_t file[MAX_PATH]{};
            std::wstring filter = Tr(Str::DlgBrowseFilter);      // comdlg wants "\0" between the pairs
            for (auto& c : filter) if (c == L'|') c = L'\0';
            filter.push_back(L'\0');
            OPENFILENAMEW ofn{};
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = dialog;
            ofn.lpstrFilter = filter.c_str();
            ofn.lpstrFile = file;
            ofn.nMaxFile = ARRAYSIZE(file);
            ofn.lpstrTitle = Tr(Str::DlgBrowseTitle);
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
            if (GetOpenFileNameW(&ofn)) SetDlgItemTextW(dialog, IDC_RUN_EDIT, file);
            return TRUE;
        }
        default:
            break;
        }
        break;
    default:
        break;
    }
    return FALSE;
}

INT_PTR CALLBACK AboutDialogProc(HWND dialog, UINT msg, WPARAM wp, LPARAM) {
    if (msg == WM_INITDIALOG) {
        SetWindowTextW(dialog, Tr(Str::DlgAboutTitle));
        SetDlgItemTextW(dialog, IDOK, Tr(Str::DlgOk));
        SetDlgItemTextW(dialog, IDC_ABOUT_TEXT, util::Format(Tr(Str::DlgAboutText), Tr(Str::AppName), L"1.0").c_str());
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == IDOK) {
        EndDialog(dialog, IDOK);
        return TRUE;
    }
    return FALSE;
}

} // namespace

void App::ShowRunDialog() {
    g_runCommand.clear();
    if (DialogBoxParamW(inst, MAKEINTRESOURCEW(IDD_RUN), hwnd, RunDialogProc, 0) == IDOK && !g_runCommand.empty()) RunCommand(g_runCommand);
}

void App::ShowAboutDialog() {
    DialogBoxParamW(inst, MAKEINTRESOURCEW(IDD_ABOUT), hwnd, AboutDialogProc, 0);
}
