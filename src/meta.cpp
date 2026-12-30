// SPDX-FileCopyrightText: 2026 IamFelix1111
// SPDX-License-Identifier: LGPL-3.0-or-later
// meta.cpp - see meta.h
#include "meta.h"
#include "resource.h"
#include "util.h"

#include <winver.h>

#ifndef FILE_VER_GET_LOCALISED
#define FILE_VER_GET_LOCALISED 0x01
#endif

MetaLoader::~MetaLoader() { Stop(); }

void MetaLoader::Start(HWND notifyWindow) {
    notify_ = notifyWindow;
    thread_ = std::thread(&MetaLoader::ThreadMain, this);
}

void MetaLoader::Stop() {
    {
        std::lock_guard<std::mutex> lock(mx_);
        stop_ = true;
    }
    cv_.notify_all();
    // A stuck shell extension must not keep the process alive; give the thread a moment, then let it go.
    for (int i = 0; i < 40 && !idle_; ++i) Sleep(50);
    if (thread_.joinable() && idle_) thread_.join();
    else if (thread_.joinable()) thread_.detach();
}

void MetaLoader::RequestPath(const std::wstring& key, const std::wstring& exeName, const std::wstring& path) {
    std::lock_guard<std::mutex> lock(mx_);
    if (stop_ || !queuedPaths_.insert(key).second) return;
    Job job;
    job.isPath = true;
    job.key = key;
    job.exeName = exeName;
    job.path = path;
    jobs_.push_back(std::move(job));
    cv_.notify_one();
}

void MetaLoader::RequestKey(const ProcKey& key) {
    std::lock_guard<std::mutex> lock(mx_);
    if (stop_ || key.pid <= 4 || !queuedKeys_.insert(key).second) return;
    Job job;
    job.procKey = key;
    jobs_.push_back(std::move(job));
    cv_.notify_one();
}

void MetaLoader::ThreadMain() {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    std::unordered_map<std::wstring, std::wstring> sidCache;   // SID -> "DOMAIN\\user"
    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> lock(mx_);
            idle_ = true;
            cv_.wait(lock, [this] { return stop_ || !jobs_.empty(); });
            if (stop_) return;
            idle_ = false;
            job = std::move(jobs_.front());
            jobs_.pop_front();
        }
        Process(job, sidCache);
    }
}

namespace {

// "MACHINE\user" for regular accounts; builtin principals (SYSTEM, LOCAL SERVICE, ...) are shown bare.
std::wstring LookupTokenUser(HANDLE token, std::unordered_map<std::wstring, std::wstring>& cache) {
    BYTE buf[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE] = {};
    DWORD cb = 0;
    if (!GetTokenInformation(token, TokenUser, buf, sizeof(buf), &cb)) return L"";
    auto* user = reinterpret_cast<TOKEN_USER*>(buf);

    LPWSTR sidText = nullptr;
    if (!ConvertSidToStringSidW(user->User.Sid, &sidText)) return L"";
    std::wstring sid = sidText;
    LocalFree(sidText);

    auto it = cache.find(sid);
    if (it != cache.end()) return it->second;

    std::wstring result;
    wchar_t name[256], domain[256];
    DWORD cchName = ARRAYSIZE(name), cchDomain = ARRAYSIZE(domain);
    SID_NAME_USE use;
    if (LookupAccountSidW(nullptr, user->User.Sid, name, &cchName, domain, &cchDomain, &use)) {
        if (util::IStartsWith(sid, L"S-1-5-21-") && domain[0]) result = std::wstring(domain) + L"\\" + name;
        else result = name;
    }
    cache.emplace(sid, result);
    return result;
}

void QueryVersionInfo(PCWSTR path, std::wstring& description, std::wstring& company) {
    const DWORD cb = GetFileVersionInfoSizeExW(FILE_VER_GET_LOCALISED, path, nullptr);
    if (!cb) return;
    std::vector<BYTE> data(cb);
    if (!GetFileVersionInfoExW(FILE_VER_GET_LOCALISED, path, 0, cb, data.data())) return;

    struct LangCodePage { WORD language, codePage; };
    LangCodePage* translations = nullptr;
    UINT count = 0;
    if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<LPVOID*>(&translations), &count) || count == 0) return;

    wchar_t prefix[64];
    swprintf_s(prefix, L"\\StringFileInfo\\%04x%04x\\", translations[0].language, translations[0].codePage);
    auto read = [&](PCWSTR field, std::wstring& out) {
        const std::wstring query = std::wstring(prefix) + field;
        PWSTR value = nullptr;
        UINT len = 0;
        if (VerQueryValueW(data.data(), query.c_str(), reinterpret_cast<LPVOID*>(&value), &len) && value && value[0]) out = value;
    };
    read(L"FileDescription", description);
    read(L"CompanyName", company);
}

} // namespace

void MetaLoader::Process(const Job& job, std::unordered_map<std::wstring, std::wstring>& sidCache) {
    if (!job.isPath) {
        auto* result = new KeyMetaResult;
        result->key = job.procKey;
        if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)job.procKey.pid)) {
            // Guard against the PID having been reused by another process.
            FILETIME created{}, exited{}, kernel{}, user{};
            if (GetProcessTimes(h, &created, &exited, &kernel, &user)) {
                const ULONGLONG createdValue = (ULONGLONG(created.dwHighDateTime) << 32) | created.dwLowDateTime;
                if (createdValue == (ULONGLONG)job.procKey.createTime || job.procKey.createTime == 0) {
                    if (HANDLE token = nullptr; OpenProcessToken(h, TOKEN_QUERY, &token)) {
                        result->user = LookupTokenUser(token, sidCache);
                        CloseHandle(token);
                    }
                }
            }
            CloseHandle(h);
        }
        if (!PostMessageW(notify_, WM_APP_META_KEY, 0, reinterpret_cast<LPARAM>(result))) delete result;
        return;
    }

    auto* result = new PathMetaResult;
    result->key = job.key;

    // Icon from the system image list (shared with Explorer, so nothing is loaded twice).
    // UNC paths are not probed: a dead network share could block for a long time.
    const bool localFile = !job.path.empty() && job.path.compare(0, 4, L"\\\\") != 0;
    SHFILEINFOW info{};
    UINT flags = SHGFI_SYSICONINDEX | SHGFI_SMALLICON;
    bool ok = localFile && SHGetFileInfoW(job.path.c_str(), 0, &info, sizeof(info), flags) != 0;
    if (!ok) {
        info = {};
        ok = SHGetFileInfoW(job.exeName.empty() ? L"app.exe" : job.exeName.c_str(), FILE_ATTRIBUTE_NORMAL, &info, sizeof(info),
                            flags | SHGFI_USEFILEATTRIBUTES) != 0;
    }
    result->iconIndex = ok ? info.iIcon : I_IMAGENONE;

    if (localFile) QueryVersionInfo(job.path.c_str(), result->description, result->company);
    if (!PostMessageW(notify_, WM_APP_META_PATH, 0, reinterpret_cast<LPARAM>(result))) delete result;
}
