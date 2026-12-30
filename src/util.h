// SPDX-FileCopyrightText: 2026 IamFelix1111
// SPDX-License-Identifier: LGPL-3.0-or-later
// util.h - formatting helpers shared by the UI (units follow Task Manager's
// conventions: CPU in whole percent, memory in KB/MB, rates in MB/s or Kbps).
#pragma once
#include "common.h"

namespace util {

// Replaces "{0}".."{7}" in fmt with the given arguments (anything a wstring can be built from).
template <typename... Args>
std::wstring Format(PCWSTR fmt, const Args&... args) {
    const std::wstring values[] = { std::wstring(args)..., std::wstring() };
    std::wstring out;
    out.reserve(wcslen(fmt) + 16);
    for (size_t i = 0; fmt[i];) {
        if (fmt[i] == L'{' && fmt[i + 1] >= L'0' && fmt[i + 1] <= L'7' && fmt[i + 2] == L'}') {
            const size_t index = size_t(fmt[i + 1] - L'0');
            if (index < std::size(values)) out.append(values[index]);
            i += 3;
        } else {
            out.push_back(fmt[i++]);
        }
    }
    return out;
}

// "1234567" -> "1,234,567"
std::wstring GroupThousands(const std::wstring& digits);

std::wstring CpuText(double fraction);            // 0.034 -> "3%"
std::wstring MemoryText(size_t bytes);            // 51 000 000 -> "48.6 MB", "1,234 MB"
std::wstring MemoryKbText(size_t bytes);          // 212 340 000 -> "207,363 K"
std::wstring ByteRateText(double bytesPerSec);    // 1 200 000 -> "1.1 MB/s"
std::wstring BitRateText(double bytesPerSec);     // 1 200 000 -> "9.6 Mbps"
std::wstring BytesText(unsigned long long bytes); // 8 500 000 000 -> "7.9 GB"
std::wstring UptimeText(unsigned long long seconds);
std::wstring SystemMessage(DWORD error);        // Windows' text for an error code, without the trailing line break

std::wstring ExeBaseName(PCWSTR nameOrPath);      // "C:\x\chrome.exe" -> "chrome"
std::wstring FileNamePart(const std::wstring& path);

bool IEquals(PCWSTR a, PCWSTR b);
bool IStartsWith(const std::wstring& value, PCWSTR prefix);
bool HasSuffixI(const std::wstring& value, PCWSTR suffix);

} // namespace util
