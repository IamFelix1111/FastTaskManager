// SPDX-FileCopyrightText: 2026 IamFelix1111
// SPDX-License-Identifier: LGPL-3.0-or-later
// util.cpp - see util.h
#include "util.h"

namespace util {

std::wstring GroupThousands(const std::wstring& digits) {
    std::wstring out;
    const size_t n = digits.size();
    out.reserve(n + n / 3 + 1);
    for (size_t i = 0; i < n; ++i) {
        if (i && (n - i) % 3 == 0) out.push_back(L',');
        out.push_back(digits[i]);
    }
    return out;
}

namespace {

std::wstring Fixed(double value, int decimals) {
    wchar_t buf[64];
    swprintf_s(buf, L"%.*f", decimals, value);
    const std::wstring s(buf);
    // insert thousands separators into the integer part
    const size_t dot = s.find(L'.');
    const std::wstring integer = s.substr(0, dot == std::wstring::npos ? s.size() : dot);
    std::wstring out = GroupThousands(integer);
    if (dot != std::wstring::npos) out += s.substr(dot);
    return out;
}

} // namespace

std::wstring CpuText(double fraction) {
    return Fixed(fraction * 100.0, 0) + L"%";
}

std::wstring MemoryText(size_t bytes) {
    const double mb = double(bytes) / 1048576.0;
    if (mb < 1.0) return GroupThousands(std::to_wstring(bytes >> 10)) + L" KB";
    if (mb < 100.0) return Fixed(mb, 1) + L" MB";
    if (mb < 10240.0) return Fixed(mb, 0) + L" MB";
    return Fixed(mb / 1024.0, 2) + L" GB";
}

std::wstring MemoryKbText(size_t bytes) {
    return GroupThousands(std::to_wstring(bytes >> 10)) + L" K";
}

std::wstring ByteRateText(double bytesPerSec) {
    const double mb = bytesPerSec / 1048576.0;
    if (mb < 0.05) return L"0 MB/s";
    if (mb < 100.0) return Fixed(mb, 1) + L" MB/s";
    return Fixed(mb, 0) + L" MB/s";
}

std::wstring BitRateText(double bytesPerSec) {
    const double bits = bytesPerSec * 8.0;
    wchar_t buf[64];
    if (bits < 1000.0) return L"0 Kbps";
    if (bits < 1e6) { swprintf_s(buf, L"%s Kbps", Fixed(bits / 1e3, bits < 1e5 ? 1 : 0).c_str()); return buf; }
    if (bits < 1e9) { swprintf_s(buf, L"%s Mbps", Fixed(bits / 1e6, bits < 1e8 ? 1 : 0).c_str()); return buf; }
    swprintf_s(buf, L"%s Gbps", Fixed(bits / 1e9, 2).c_str());
    return buf;
}

std::wstring BytesText(unsigned long long bytes) {
    const double gb = double(bytes) / 1073741824.0;
    if (gb < 1.0) return Fixed(double(bytes) / 1048576.0, 0) + L" MB";
    if (gb < 100.0) return Fixed(gb, 2) + L" GB";
    return Fixed(gb, gb < 10000.0 ? 1 : 0) + L" GB";
}

std::wstring UptimeText(unsigned long long seconds) {
    const unsigned long long d = seconds / 86400; seconds %= 86400;
    const unsigned h = unsigned(seconds / 3600); seconds %= 3600;
    const unsigned m = unsigned(seconds / 60), s = unsigned(seconds % 60);
    wchar_t buf[64];
    swprintf_s(buf, L"%llu:%02u:%02u:%02u", d, h, m, s);
    return buf;
}

std::wstring ExeBaseName(PCWSTR nameOrPath) {
    const wchar_t* start = wcsrchr(nameOrPath, L'\\');
    start = start ? start + 1 : nameOrPath;
    const wchar_t* dot = wcsrchr(start, L'.');
    const size_t len = dot && dot > start ? size_t(dot - start) : wcslen(start);
    return std::wstring(start, len);
}

std::wstring FileNamePart(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

std::wstring SystemMessage(DWORD error) {
    wchar_t* text = nullptr;
    const DWORD length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                                       nullptr, error, 0, reinterpret_cast<PWSTR>(&text), 0, nullptr);
    std::wstring result = length && text ? std::wstring(text, length) : L"error " + std::to_wstring(error);
    while (!result.empty() && (result.back() == L'\r' || result.back() == L'\n' || result.back() == L' ')) result.pop_back();
    if (text) LocalFree(text);
    return result;
}

bool IEquals(PCWSTR a, PCWSTR b) { return _wcsicmp(a, b) == 0; }

bool IStartsWith(const std::wstring& value, PCWSTR prefix) {
    const size_t n = wcslen(prefix);
    return value.size() >= n && _wcsnicmp(value.c_str(), prefix, n) == 0;
}

bool HasSuffixI(const std::wstring& value, PCWSTR suffix) {
    const size_t n = wcslen(suffix);
    return value.size() >= n && _wcsicmp(value.c_str() + value.size() - n, suffix) == 0;
}

} // namespace util
