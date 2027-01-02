// SPDX-FileCopyrightText: 2026 IamFelix1111
// SPDX-License-Identifier: LGPL-3.0-or-later
// performance.h - the Performance tab: a list of devices on the left with
// spark lines, the selected device's graph and figures on the right.
#pragma once
#include "app.h"
#include "strings.h"

namespace perf {

constexpr int kHistory = 60;                        // samples kept: one minute at the normal rate

enum SeriesKind { SeriesCpu = 0, SeriesMemory, SeriesDisk, SeriesNetwork };

// A ring buffer of one value per update (CPU share, bytes per second, ...).
struct Series {
    SeriesKind kind = SeriesCpu;
    std::wstring name;
    std::wstring ipv4, ipv6;
    float values[kHistory] = {};
    int head = 0;                                   // oldest sample
    int count = 0;
    double read = 0, write = 0, active = 0;         // figures that go with the latest sample
    double send = 0, recv = 0;
    unsigned long long capacity = 0;

    void Push(float value) {
        values[(head + count) % kHistory] = value;
        if (count < kHistory) ++count;
        else head = (head + 1) % kHistory;
    }
    float At(int index) const { return values[(head + index) % kHistory]; }
    float Max() const {
        float m = 0.0f;
        for (int i = 0; i < count; ++i) m = (std::max)(m, At(i));
        return m;
    }
};

// A "label: value" line under the graph.
struct Stat {
    Str label;
    std::wstring value;
};

class PerfTab {
public:
    explicit PerfTab(App& app) : app_(app) {}
    ~PerfTab();
    PerfTab(const PerfTab&) = delete;
    PerfTab& operator=(const PerfTab&) = delete;

    bool Create(HWND parent, HINSTANCE inst);
    void Resize(int x, int y, int width, int height) { MoveWindow(hwnd, x, y, (std::max)(0, width), (std::max)(0, height), TRUE); }
    void OnSnapshot(const LiveSnapshot& snap);
    void UpdateFont();                // follows a DPI change of the frame window
    int ItemCount() const { return int(items_.size()); }
    int FirstVisibleItem() const { return scroll_; }
    int VisibleItemCount() const { return VisibleItems(); }
    int PaintedSnapshot() const { return paintedSnapshot_; }   // how fresh the last painting was (self-test)
    int SelectedItem() const { return selected_; }
    int CoreCount() const { return int(cores_.size()); }         // logical processors with their own history
    int StatHitCount() const { return int(statHits_.size()); }        // the values shown on the right (self-test)
    bool StatHitRect(int index, RECT* rc) const;
    const std::wstring& StatHitText(int index) const;

    HWND hwnd = nullptr;

private:
    static LRESULT CALLBACK WindowProc(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
        auto* self = reinterpret_cast<PerfTab*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            self = static_cast<PerfTab*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            self->hwnd = window;
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        return self ? self->HandleMessage(msg, wp, lp) : DefWindowProcW(window, msg, wp, lp);
    }

    LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp);
    void Paint(HDC dc, const RECT& rc);
    void DrawGraph(HDC dc, const RECT& rc, const Series& series, float scale);
    void EnsureBitmap(HDC reference, int width, int height);
    void DiscardBitmap() {
        if (bitmap_) { DeleteObject(bitmap_); bitmap_ = nullptr; }
        if (memoryDc_) { DeleteDC(memoryDc_); memoryDc_ = nullptr; }
    }
    void StatsFor(const Series& series, const SysLive& sys, float& scale, std::wstring& headline, std::vector<Stat>& stats) const;
    bool CopyStatAt(POINT pt);         // a click on a value copies it
    bool CopyStatValue(const std::wstring& text);
    struct StatHit { RECT rect; std::wstring value; };
    static constexpr UINT kCopyFlashTimer = 2;
    void DrawCoreGrid(HDC dc, const RECT& area);                 // one small graph per logical processor
    int ItemAt(int y) const;
    int ItemHeight() const { return app_.Scale(78); }
    int VisibleItems() const;         // whole items that fit into the list on the left
    void SetScroll(int first);        // item to show at the top of that list, clamped
    void UpdateScrollbar();           // range and position of the list's scroll bar, shown only when needed
    void PlaceScrollbar();
    void MakeSelectionVisible();
    static int ScrollbarWidth() { return GetSystemMetrics(SM_CXVSCROLL); }

    App& app_;
    std::vector<Series> items_;
    std::vector<Series> cores_;      // one history per logical processor, recorded always
    int selected_ = 0;
    int scroll_ = 0;                  // first item shown in the list on the left
    int clientHeight_ = 0;
    int wheelCarry_ = 0;              // partial notches of a high-resolution mouse wheel
    HWND scrollbar_ = nullptr;
    int paintedSnapshot_ = 0;         // app_.snapshotCount_ when the page was last painted
    std::vector<StatHit> statHits_;   // where the values on the right were last painted
    int copiedStatIndex_ = -1;        // the value a click just copied, flashed until the timer ends
    HDC memoryDc_ = nullptr;
    HBITMAP bitmap_ = nullptr;
    int bitmapWidth_ = 0, bitmapHeight_ = 0;
    HFONT boldFont_ = nullptr;
};

} // namespace perf

perf::PerfTab* CreatePerfTab(App& app, HWND parent, HINSTANCE inst);   // performance.cpp
