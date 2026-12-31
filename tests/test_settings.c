/* Reading and writing asciidesk.ini */
#define wWinMain appMain
#include "../src/core.c"
#include "test.h"

static void save(const char *text, size_t n) {
    wchar_t path[MAX_PATH + 16];
    iniPath(path);
    FILE *f = _wfopen(path, L"wb");
    if (!f) { CHECK(!"cannot write asciidesk.ini"); return; }
    fwrite(text, 1, n, f);
    fclose(f);
}

static void load(const char *text) { save(text, strlen(text)); readSettings(); }

/* Current value of a setting, by section and name */
static const void *value(const char *in, const char *key) {
    for (const Setting *a = section(in); a && a->key; a++) if (!strcmp(a->key, key)) return a->target;
    CHECK(!"no such setting");
    return NULL;
}
static float number(const char *in, const char *key) { return *(const float *)value(in, key); }
static int integer(const char *in, const char *key) { return *(const int *)value(in, key); }
static const wchar_t *words(const char *in, const char *key) { return value(in, key); }
static int says(const wchar_t *text) { return nProblems == 1 && wcsstr(problems[0], text) != NULL; }

static void testValues(void) {
    load("\xEF\xBB\xBF[donut]\r\nfps = 30 ; comment\r\nsize=0,25\r\nbackground = #102030\r\ncharacters = \" ;#\"\r\n[CLOCK]\r\nHours24 = no\r\n");
    CHECK(nProblems == 0);
    CHECK(number("donut", "fps") == 30);
    CHECK(number("donut", "size") == 0.25f);
    CHECK(integer("donut", "background") == 0x102030);
    CHECK(!strcmp(value("donut", "characters"), " ;#"));
    CHECK(integer("clock", "hours24") == 0);
    load("");
    CHECK(number("donut", "fps") == 24);        /* back to the built-in value */
}

static void testMistakes(void) {
    load("[donut]\nfps = nan\n");
    CHECK(says(L"Line 2: \"nan\" is not a number"));
    CHECK(number("donut", "fps") == 24);
    load("[donut]\nfps = -inf\n");
    CHECK(says(L"not a number"));
    load("[donut]\nfps = 900\n");
    CHECK(says(L"fps goes from 1 to 60"));
    CHECK(number("donut", "fps") == 60);
    load("[donut]\nfpss = 24\n");
    CHECK(says(L"no setting called \"fpss\""));
    load("[donuts]\nfps = 24\nrows = 1\n");
    CHECK(says(L"Line 1: there is no section called [donuts]"));
    load("[donut]\nbackground = 0x1234\n");
    CHECK(says(L"not a color"));
    load("[donut]\ncharacters = \"abc\n");
    CHECK(says(L"closing quote"));
    load("fps = 24\n");
    CHECK(says(L"before the first [section]"));
    load("[data]\nping = 999.1.1.1\n");
    CHECK(says(L"address"));
    CHECK(!wcscmp(words("data", "ping"), L"1.1.1.1"));
    load("[data]\nping = \"\"\n");
    CHECK(nProblems == 0 && !*words("data", "ping"));
}

static void testLanguage(void) {
    load("[general]\nlanguage = fr\n");
    CHECK(says(L"language should be auto, en or es"));
    CHECK(languageChosen() == 0);
    load("[general]\nlanguage = en-GB\n");
    CHECK(nProblems == 0 && languageChosen() == 1);
    load("[reloj]\nidioma = ca-ES\n");   /* old file with a language that is gone */
    CHECK(nProblems == 0 && !wcscmp(dateLocale(), L"en-US"));
}

static void testOldNames(void) {
    load("[cabina]\nizquierda = cpu:grafica\nfilas = 80\n[datos]\ncada = 5\n");
    CHECK(nProblems == 0);
    CHECK(!wcscmp(words("dashboard", "left"), L"cpu:grafica"));
    CHECK(number("dashboard", "rows") == 80);
    CHECK(number("data", "interval") == 5);
}

static void testUtf16(void) {
    static const wchar_t TEXT16[] = L"\xFEFF[donut]\r\nfps = 12\r\n";
    save((const char *)TEXT16, sizeof TEXT16 - sizeof *TEXT16);
    readSettings();
    CHECK(nProblems == 0 && number("donut", "fps") == 12);
}

static void testHash(void) {
    load("[donut]\nfps = 30\n");
    const uint32_t before = hashSettings();
    load("; a comment\n[donut]\n  fps=30   ; another\n");
    CHECK(hashSettings() == before);
    load("[donut]\nfps = 31\n");
    CHECK(hashSettings() != before);
}

/* The menu changes the language and nothing else */
static void testWrite(void) {
    wchar_t path[MAX_PATH + 16];
    iniPath(path);
    load("; top\r\n[ General ]\r\nLanguage = auto   ; text\r\n[donut]\r\nfps = 30\r\n");
    CHECK(writeGeneral("language", "es"));
    char *b = loadIni(path);
    CHECK(b && !strcmp(b, "; top\r\n[ General ]\r\nLanguage = es     ; text\r\n[donut]\r\nfps = 30\r\n"));
    free(b);
    load("[donut]\r\nfps = 30\r\n");
    CHECK(writeGeneral("language", "en"));
    readSettings();
    CHECK(!wcscmp(language, L"en") && number("donut", "fps") == 30);
}

/* The file that ships with the program has no mistakes and matches the built-in values */
static void testShipped(void) {
    wchar_t path[MAX_PATH + 16];
    iniPath(path);
    load("");
    const uint32_t builtIn = hashSettings();
    DeleteFileW(path);
    createIni();
    readSettings();
    CHECK(nProblems == 0);
    wcscpy(language, L"");              /* the file says "auto", which is the same as nothing */
    CHECK(hashSettings() == builtIn);
}

void testSettings(void) {
    testValues();
    testMistakes();
    testLanguage();
    testOldNames();
    testUtf16();
    testHash();
    testWrite();
    testShipped();
}
