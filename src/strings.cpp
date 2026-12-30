// SPDX-FileCopyrightText: 2026 IamFelix1111
// SPDX-License-Identifier: LGPL-3.0-or-later
// strings.cpp - language selection for the string table.
#include "strings.h"

namespace {

PCWSTR const g_english[] = {
#define FTM_STR_VALUE(id, en, zh) en,
    FTM_STRING_LIST(FTM_STR_VALUE)
#undef FTM_STR_VALUE
};

PCWSTR const g_chinese[] = {
#define FTM_STR_VALUE(id, en, zh) zh,
    FTM_STRING_LIST(FTM_STR_VALUE)
#undef FTM_STR_VALUE
};

static_assert(std::size(g_english) == static_cast<int>(Str::Count), "string table out of sync");
static_assert(std::size(g_chinese) == static_cast<int>(Str::Count), "string table out of sync");

const PCWSTR* PickLanguage() {
    // Simplified Chinese table for any Chinese UI; English for everything else.
    LANGID lang = GetUserDefaultUILanguage();
    return PRIMARYLANGID(lang) == LANG_CHINESE ? g_chinese : g_english;
}

} // namespace

PCWSTR Tr(Str id) {
    static const PCWSTR* const table = PickLanguage();
    const int index = static_cast<int>(id);
    return (index >= 0 && index < static_cast<int>(Str::Count)) ? table[index] : L"";
}
