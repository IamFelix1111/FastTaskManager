// SPDX-FileCopyrightText: 2026 IamFelix1111
// SPDX-License-Identifier: LGPL-3.0-or-later
// meta.h - background loader for everything that needs a per-process handle or
// touches the file system: icons, version info (description / company) and the
// owner of the process token.  Work is queued from the UI thread and the
// results are posted back to it; the UI never blocks on any of this.
#pragma once
#include "snapshot.h"

struct PathMeta {              // keyed by image path ("!<image name>" when the path is unknown)
    int iconIndex = I_IMAGENONE;
    std::wstring description;
    std::wstring company;
    bool loaded = false;
};

struct KeyMeta {               // keyed by process instance
    std::wstring user;
    bool loaded = false;
};

struct PathMetaResult {
    std::wstring key;
    int iconIndex = I_IMAGENONE;
    std::wstring description;
    std::wstring company;
};

struct KeyMetaResult {
    ProcKey key;
    std::wstring user;
};

inline std::wstring MetaKeyFor(const ProcRow& p) { return p.path.empty() ? L"!" + p.name : p.path; }

class MetaLoader {
public:
    MetaLoader() = default;
    ~MetaLoader();
    MetaLoader(const MetaLoader&) = delete;
    MetaLoader& operator=(const MetaLoader&) = delete;

    void Start(HWND notifyWindow);
    void Stop();

    // Each key is only ever looked up once per session.
    void RequestPath(const std::wstring& key, const std::wstring& exeName, const std::wstring& path);
    void RequestKey(const ProcKey& key);

private:
    struct Job {
        bool isPath = false;
        std::wstring key, exeName, path;
        ProcKey procKey;
    };
    void ThreadMain();
    void Process(const Job& job, std::unordered_map<std::wstring, std::wstring>& sidCache);

    HWND notify_ = nullptr;
    std::thread thread_;
    std::mutex mx_;
    std::condition_variable cv_;
    std::deque<Job> jobs_;
    std::unordered_set<std::wstring> queuedPaths_;
    std::unordered_set<ProcKey, ProcKeyHash> queuedKeys_;
    bool stop_ = false;
    std::atomic<bool> idle_{ true };   // the thread is waiting for work (not inside a job)
};
