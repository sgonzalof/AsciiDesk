/* Translations: complete, short enough and with the same % codes */
#include "../src/lang.c"
#include "sysdata.h"
#include "test.h"

static void codes(const wchar_t *t, wchar_t *o) {
    for (; *t; t++) if (*t == L'%') {
        do *o++ = *t++; while (*t && !wcschr(L"dsu%", *t));
        if (!*t) break;
        *o++ = *t;
    }
    *o = 0;
}

void testLanguages(void) {
    for (int i = 0; i < N_TEXTS; i++) for (int l = 0; l < N_LANGUAGES; l++) {
        wchar_t english[64], other[64];
        CHECK(TEXT[i][l] != NULL);
        if (!TEXT[i][l] || !TEXT[i][0]) continue;
        codes(TEXT[i][0], english);
        codes(TEXT[i][l], other);
        CHECK(!wcscmp(english, other));
        CHECK(wcslen(TEXT[i][l]) < 32);
        if (i <= T_UPTIME) CHECK(wcslen(TEXT[i][l]) <= 10);
    }
    wchar_t t[24];
    wcscpy(language, L"en-GB");
    languageApply();
    CHECK(!wcscmp(dateLocale(), L"en-GB") && !wcscmp(tr(T_DISK), L"DISK"));
    formatSize(t, 24, 4.2 * 1073741824);
    CHECK(!wcscmp(t, L"4.2 GB"));
    wcscpy(language, L"es");
    languageApply();
    formatSize(t, 24, 4.2 * 1073741824);
    CHECK(!wcscmp(t, L"4,2 GB"));
}
