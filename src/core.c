/* AsciiDesk: animated ASCII wallpapers for Windows, in C and without a browser.
 *
 *   settings   ->  asciidesk.ini, next to the program (built-in defaults if missing)
 *   wallpaper  ->  donut.c, clock.c, panel.c: decide which letter goes in each cell
 *   drawing    ->  copies to the window only the letters that changed
 *   window     ->  sits behind the desktop icons
 *   pausing    ->  computes nothing while the wallpaper is not visible
 *
 * Usage: asciidesk.exe                   shows the last wallpaper chosen (menu in the tray icon)
 *        asciidesk.exe clock             shows that wallpaper
 *        asciidesk.exe --window clock    opens it in a normal window, for testing
 *        --demo                          sample data for the layouts with system data
 */
#include "sysdata.h"
#include "cover.h"
#include <shellapi.h>
#include <dwmapi.h>
#include <wtsapi32.h>

#ifndef WS_EX_NOREDIRECTIONBITMAP
#define WS_EX_NOREDIRECTIONBITMAP 0x00200000L
#endif
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

#define MAX_VIEWS 8
#define MAX_GLYPHS 8191
#define FEW_GLYPHS 4095                 /* enough without the rain */
#define PER_ROW 64                      /* letters per row in the atlas */
#define WM_TRAY (WM_APP + 1)
enum { M_PAUSE = 1, M_SETTINGS, M_STARTUP = 4, M_QUIT, M_DIAGNOSTICS, M_WALLPAPER = 100, M_LANGUAGE = 200, M_CUSTOM_COLORS = 299, M_THEME = 300 };

static const wchar_t *APP_NAME = L"AsciiDesk";
static const wchar_t *KEY_RUN = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t *KEY_APP = L"Software\\AsciiDesk";

static const Wallpaper *const WALLPAPERS[] = {&DONUT, &CLOCK, &COLUMN, &DASHBOARD};
#define N_WALLPAPERS ((int)(sizeof WALLPAPERS / sizeof *WALLPAPERS))
static const Wallpaper *wallpaper;
int demo;
int refreshing;

/* ------------------------------ Settings ------------------------------ */

static int allMonitors, pauseOnBattery;
static const Setting GENERAL[] = {
    {"allMonitors", 'b', &allMonitors, "1", 0, 0},
    {"pauseOnBattery", 'b', &pauseOnBattery, "0", 0, 0},
    {"language", 'i', language, "", 0, 0},
    {"theme", 't', theme, "", 0, 0},
    {0}
};

static void iniPath(wchar_t *r) {
    GetModuleFileNameW(NULL, r, MAX_PATH);
    wchar_t *b = wcsrchr(r, L'\\');
    wcscpy(b ? b + 1 : r, L"asciidesk.ini");
}

/* Mistakes in asciidesk.ini, to tell the user instead of ignoring them */
#define MAX_PROBLEMS 12
static wchar_t problems[MAX_PROBLEMS][160];
static int nProblems;

static void problem(int line, const wchar_t *format, ...) {
    va_list l;
    if (!line) return;                  /* built-in value, not the file */
    if (nProblems < MAX_PROBLEMS) {
        wchar_t *p = problems[nProblems];
        int n = swprintf(p, 160, L"Line %d: ", line);
        va_start(l, format);
        if (vswprintf(p + n, 160 - n, format, l) < 0) p[159] = 0;
        va_end(l);
    }
    nProblems++;
}

/* For the diagnostics: which file is in use and what is wrong in it */
const wchar_t *settingsReport(void) {
    static wchar_t t[MAX_PATH + MAX_PROBLEMS * 164 + 96];
    wchar_t path[MAX_PATH + 16];
    iniPath(path);
    int n = swprintf(t, MAX_PATH + 24, L"  %ls\r\n", path);
    if (!nProblems) wcscpy(t + n, L"  no mistakes found\r\n");
    for (int i = 0; i < nProblems && i < MAX_PROBLEMS; i++) n += swprintf(t + n, 164, L"  %ls\r\n", problems[i]);
    if (nProblems > MAX_PROBLEMS) swprintf(t + n, 64, L"  ...and %d more\r\n", nProblems - MAX_PROBLEMS);
    return t;
}

/* A piece of the file, short enough to show in a message */
static const wchar_t *quoted(const char *v) {
    static wchar_t w[41];
    char t[40];
    snprintf(t, sizeof t, "%s", v);
    if (!MultiByteToWideChar(CP_UTF8, 0, t, -1, w, 41)) w[0] = 0;
    return w;
}

/* If a value makes no sense, the built-in one stays. Line 0 is for the built-in values themselves */
static void assign(const Setting *a, const char *v, int line) {
    static const char *const YES[] = {"1", "true", "yes", "on", "si", "sí"}, *const NO[] = {"0", "false", "no", "off"};
    char t[MAX_TEXT + 1], *end;
    int n = 0;
    switch (a->type) {
    case 'f': {
        snprintf(t, sizeof t, "%s", v);
        for (char *p = t; *p; p++) if (*p == ',') *p = '.';  /* accepts a decimal comma or point */
        const char *digits = t + strspn(t, "+-");
        /* Checked as text because strtof also reads "nan" and "inf" */
        if (!strchr(".0123456789", *digits) || !*digits) { problem(line, L"\"%ls\" is not a number", quoted(v)); break; }
        float x = strtof(t, &end);
        if (end == t) { problem(line, L"\"%ls\" is not a number", quoted(v)); break; }
        if (*end) problem(line, L"\"%ls\" was read as %g", quoted(v), x);
        else if (x < a->min || x > a->max) problem(line, L"%hs goes from %g to %g", a->key, a->min, a->max);
        *(float *)a->target = clampf(x, a->min, a->max);
        break;
    }
    case 'b':
        for (size_t i = 0; i < sizeof YES / sizeof *YES; i++) if (!_stricmp(v, YES[i])) { *(int *)a->target = 1; return; }
        for (size_t i = 0; i < sizeof NO / sizeof *NO; i++) if (!_stricmp(v, NO[i])) { *(int *)a->target = 0; return; }
        problem(line, L"%hs should be 1 or 0, not \"%ls\"", a->key, quoted(v));
        break;
    case 'c': {
        const char *h = v + (*v == '#');
        if (strlen(h) == 6 && strspn(h, "0123456789abcdefABCDEF") == 6) *(int *)a->target = (int)strtol(h, NULL, 16);
        else problem(line, L"\"%ls\" is not a color like #ff9646", quoted(v));
        break;
    }
    case 'l':                           /* printable ASCII only */
        for (; *v && n < MAX_TEXT; v++) if (*v >= 32 && *v < 127) t[n++] = *v;
        t[n] = 0;
        if (n) memcpy(a->target, t, n + 1);
        break;
    case 'i': case 't': {
        wchar_t w[MAX_TEXT + 1];
        if (!*v) break;
        if (MultiByteToWideChar(CP_UTF8, 0, v, -1, w, MAX_TEXT + 1)) {
            if (a->type == 't' || languageIsKnown(w)) wcscpy(a->target, w);
            else problem(line, L"%hs should be auto, en or es, not \"%ls\"", a->key, quoted(v));
        }
        else problem(line, L"%hs is too long", a->key);
        break;
    }
    case 'a': {
        unsigned n[4];
        char more;
        if (*v && (sscanf(v, "%3u.%3u.%3u.%3u%c", &n[0], &n[1], &n[2], &n[3], &more) != 4 || n[0] > 255 || n[1] > 255 || n[2] > 255 || n[3] > 255)) {
            problem(line, L"%hs should be an address like 1.1.1.1, not \"%ls\"", a->key, quoted(v));
            break;
        }
    }
    /* fall through */
    case 'm':
        if (MultiByteToWideChar(CP_UTF8, 0, v, -1, a->target, MAX_LIST + 1)) break;
        *(wchar_t *)a->target = 0;
        problem(line, L"%hs is longer than %d characters", a->key, MAX_LIST);
        break;
    }
}

static const Setting *section(const char *id) {
    if (!_stricmp(id, "general")) return GENERAL;
    if (!_stricmp(id, "data")) return DATA_SETTINGS;
    for (int i = 0; i < N_WALLPAPERS; i++) if (!_stricmp(id, WALLPAPERS[i]->id)) return WALLPAPERS[i]->settings;
    return NULL;
}

/* The whole file as UTF-8 text, or NULL. Notepad can also save as UTF-16 */
static char *loadIni(const wchar_t *path) {
    FILE *f = _wfopen(path, L"rb");
    char *b = NULL;
    long n = 0;
    if (!f) return NULL;
    if (!fseek(f, 0, SEEK_END) && (n = ftell(f)) >= 0 && n < 1 << 20 && (b = calloc(n + 2, 1))) {
        rewind(f);
        if (fread(b, 1, n, f) != (size_t)n) { free(b); b = NULL; }
    }
    fclose(f);
    if (b && n >= 2 && ((!memcmp(b, "\xFF\xFE", 2)) || !memcmp(b, "\xFE\xFF", 2))) {
        if (b[0] == '\xFE') for (long i = 0; i + 1 < n; i += 2) { char x = b[i]; b[i] = b[i + 1]; b[i + 1] = x; }
        char *u = calloc(n * 2 + 1, 1);
        if (u) WideCharToMultiByte(CP_UTF8, 0, (wchar_t *)b + 1, -1, u, n * 2 + 1, NULL, NULL);
        free(b);
        b = u;
    }
    return b;
}

/* Cuts the spaces at both ends */
static char *trim(char *t) {
    t += strspn(t, " \t\r");
    for (char *e = t + strlen(t); e > t && strchr(" \t\r", e[-1]); ) *--e = 0;
    return t;
}

static int iniBusy;                     /* it exists but could not be read: an editor may be saving it */

static int fileColors;                  /* the file has colors outside the themes */

static void readFile(void) {
    wchar_t path[MAX_PATH + 16];
    const Setting *s = NULL;
    int themeLine = 0, baseLine = 0, inTheme = 0;
    int known = 1;                      /* settings under an unknown section are not reported one by one */
    iniPath(path);
    char *b = loadIni(path);
    iniBusy = !b && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
    if (iniBusy) return;
    nProblems = fileColors = 0;
    language[0] = oldLocale[0] = 0;
    themeForget();
    for (const Setting *a = GENERAL; a->key; a++) assign(a, a->fallback, 0);
    for (const Setting *a = DATA_SETTINGS; a->key; a++) assign(a, a->fallback, 0);
    for (int i = 0; i < N_WALLPAPERS; i++) for (const Setting *a = WALLPAPERS[i]->settings; a->key; a++) assign(a, a->fallback, 0);
    if (!b) return;
    char *next = strncmp(b, "\xEF\xBB\xBF", 3) ? b : b + 3;
    for (int line = 1; next; line++) {
        char *k = next, *v, *end;
        if ((next = strchr(k, '\n'))) *next++ = 0;
        k = trim(k);
        if (!*k || *k == ';' || *k == '#') continue;
        if (*k == '[') {
            if ((end = strchr(k, ']'))) *end = 0;
            k = trim(k + 1);
            if (!themeSectionEnd()) problem(baseLine, L"base should be one of the themes in the menu");
            inTheme = !_strnicmp(k, "theme.", 6);
            s = !end ? NULL : inTheme ? themeSection(trim(k + 6)) : section(modernName(k));
            known = s != NULL;
            if (!end) problem(line, L"the section name needs a closing ]");
            else if (!s) problem(line, L"there is no section called [%ls]", quoted(k));
            continue;
        }
        if (!known) continue;
        if (!(v = strchr(k, '='))) { problem(line, L"\"%ls\" is not a setting; it needs a =", quoted(k)); continue; }
        *v++ = 0;
        k = trim(k);
        v = trim(v);
        if (!s) { problem(line, L"\"%ls\" is before the first [section]", quoted(k)); continue; }
        if (*v == '"') {                /* anything goes between quotes, even ; */
            if (!(end = strchr(++v, '"'))) { problem(line, L"%ls needs a closing quote", quoted(k)); continue; }
            *end = 0;
        } else {
            v[strcspn(v, ";")] = 0;
            v = trim(v);
        }
        const char *name = modernName(k);
        const Setting *a = s;
        while (a->key && _stricmp(a->key, name)) a++;
        if (a->key) {
            assign(a, v, line);
            if (a->target == theme) themeLine = line;
            if (!strcmp(a->key, "base")) baseLine = line;
            if (a->type == 'c' && !inTheme && s != DONUT.settings) fileColors = 1;
        }
        else problem(line, L"there is no setting called \"%ls\" in this section", quoted(k));
    }
    if (!themeSectionEnd()) problem(baseLine, L"base should be one of the themes in the menu");
    if (!themeExists(theme)) problem(themeLine, L"there is no theme called \"%ls\"", theme);
    free(b);
}

static FILETIME iniLoaded;              /* date of the file in use; all zeros if there is none */
static int iniDate(FILETIME *);

static void readSettings(void) {
    iniDate(&iniLoaded);                /* before reading, so that a later save is noticed */
    readFile();
    if (iniBusy) return;
    themeApply();
    languageApply();
}

/* If asciidesk.ini is missing, create it from the copy embedded in the program */
static void createIni(void) {
    wchar_t r[MAX_PATH + 16];
    HRSRC h = FindResourceW(NULL, MAKEINTRESOURCEW(2), (LPCWSTR)RT_RCDATA);
    HGLOBAL g = h ? LoadResource(NULL, h) : NULL;
    iniPath(r);
    HANDLE f = g ? CreateFileW(r, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL) : INVALID_HANDLE_VALUE;  /* never overwrites an existing one */
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD written;
    WriteFile(f, LockResource(g), SizeofResource(NULL, h), &written, NULL);
    CloseHandle(f);
}

static int iniSettling;                 /* it has just changed: wait a moment in case the editor is not done */

static int iniDate(FILETIME *d) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    wchar_t r[MAX_PATH + 16];
    iniPath(r);
    memset(d, 0, sizeof *d);
    if (!GetFileAttributesExW(r, GetFileExInfoStandard, &a)) return 0;
    *d = a.ftLastWriteTime;
    return 1;
}

/* Has asciidesk.ini been saved, or deleted, since it was last read? */
static int iniChanged(void) {
    static FILETIME seen;
    FILETIME d;
    iniDate(&d);
    if (!iniBusy && !CompareFileTime(&d, &iniLoaded)) { iniSettling = 0; return 0; }
    if (!iniSettling || CompareFileTime(&d, &seen)) { seen = d; iniSettling = 1; return 0; }
    iniSettling = 0;
    return 1;
}

/* A number that changes when any setting does. Comments and spaces in the file do not count */
static uint32_t hashSettings(void) {
    uint32_t h = 2166136261u;
    for (int k = -2; k < N_WALLPAPERS; k++)
        for (const Setting *a = k == -2 ? GENERAL : k == -1 ? DATA_SETTINGS : WALLPAPERS[k]->settings; a->key; a++) {
            const unsigned char *b = a->target;
            const size_t n = strchr("fbc", a->type) ? 4 : a->type == 'l' ? strlen(a->target) + 1 : (wcslen(a->target) + 1) * sizeof(wchar_t);
            for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 16777619u;
        }
    return (h ^ (uint32_t)(rain * 2 + katakana)) * 16777619u;
}

/* Changes one setting of [general] in asciidesk.ini and leaves the rest of the file as it is */
static int writeGeneral(const char *key, const char *value) {
    wchar_t path[MAX_PATH + 16], temp[MAX_PATH + 24];
    createIni();
    iniPath(path);
    swprintf(temp, MAX_PATH + 24, L"%ls.tmp", path);
    FILE *f;
    char *b = loadIni(path);
    const long n = b ? (long)strlen(b) : 0;
    int okay = b != NULL;
    /* Find the section, and the old value inside it: [from, to) is what gets replaced */
    char *section = NULL, *from = NULL, *to = NULL;
    for (char *l = b; okay && *l; ) {
        char *end = l + strcspn(l, "\n"), *k = l;
        if (!strncmp(k, "\xEF\xBB\xBF", 3)) k += 3;
        k += strspn(k, " \t");
        if (*k == '[') {
            if (section) break;
            k += 1 + strspn(k + 1, " \t");
            if (!_strnicmp(k, "general", 7) && k[7 + strspn(k + 7, " \t")] == ']') section = *end ? end + 1 : end;
        } else if (section && !_strnicmp(k, key, strlen(key)) && k[strlen(key) + strspn(k + strlen(key), " \t")] == '=') {
            from = strchr(k, '=') + 1;
            from += strspn(from, " \t");
            to = from + strcspn(from, ";\r\n");
            while (to > from && (to[-1] == ' ' || to[-1] == '\t')) to--;
            break;
        }
        l = *end ? end + 1 : end;
    }
    if (okay && (f = _wfopen(temp, L"wb"))) {
        if (from) {
            fwrite(b, 1, from - b, f);
            fputs(value, f);
            /* keep the comment in its column */
            int extra = (int)strlen(value) - (int)(to - from), pad = (int)strspn(to, " ");
            for (int i = extra; i < 0; i++) if (to[pad] == ';') fputc(' ', f);
            if (extra > 0 && to[pad] == ';') to += extra < pad - 1 ? extra : pad > 1 ? pad - 1 : 0;
            fwrite(to, 1, b + n - to, f);
        } else if (section) {
            fwrite(b, 1, section - b, f);
            fprintf(f, "%s = %s\r\n", key, value);
            fwrite(section, 1, b + n - section, f);
        } else {
            fprintf(f, "[general]\r\n%s = %s\r\n\r\n", key, value);
            char *start = !strncmp(b, "\xEF\xBB\xBF", 3) ? b + 3 : b;
            fwrite(start, 1, b + n - start, f);
        }
        okay = !ferror(f);
        okay = !fclose(f) && okay && MoveFileExW(temp, path, MOVEFILE_REPLACE_EXISTING);
        if (!okay) DeleteFileW(temp);
    } else okay = 0;
    free(b);
    return okay;
}

static const Wallpaper *findWallpaper(const wchar_t *id) {
    char t[32];
    if (!WideCharToMultiByte(CP_UTF8, 0, id, -1, t, sizeof t, NULL, NULL)) return NULL;
    for (int i = 0; i < N_WALLPAPERS; i++) if (!_stricmp(modernName(t), WALLPAPERS[i]->id)) return WALLPAPERS[i];
    return NULL;
}

/* The chosen wallpaper is remembered in the registry */
static const Wallpaper *savedWallpaper(void) {
    wchar_t v[32];
    DWORD n = sizeof v;
    if (RegGetValueW(HKEY_CURRENT_USER, KEY_APP, L"Wallpaper", RRF_RT_REG_SZ, NULL, v, &n) != ERROR_SUCCESS) {
        n = sizeof v;                   /* where the first versions kept it */
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\ASCII-WP", L"Fondo", RRF_RT_REG_SZ, NULL, v, &n) != ERROR_SUCCESS) return NULL;
    }
    return findWallpaper(v);
}

static void saveWallpaper(void) {
    wchar_t v[32];
    int n = MultiByteToWideChar(CP_UTF8, 0, wallpaper->id, -1, v, 32);
    if (n) RegSetKeyValueW(HKEY_CURRENT_USER, KEY_APP, L"Wallpaper", REG_SZ, v, (DWORD)n * sizeof *v);
}

float randf(float a, float b) {
    static uint32_t s;
    if (!s) { LARGE_INTEGER c; QueryPerformanceCounter(&c); s = (uint32_t)c.QuadPart | 1; }
    s ^= s << 13; s ^= s >> 17; s ^= s << 5;
    return a + (b - a) * (float)(s >> 8) / 16777216.0f;
}

/* ------------------------------- View ------------------------------- */

/* One per monitor */
typedef struct {
    HWND window;
    RECT screen;                        /* in desktop coordinates */
    HMONITOR monitor;
    Grid r;
    int16_t *prev;                      /* cells of the previous frame */
    void *state;                        /* whatever the wallpaper needs to remember */
    HDC dcBuffer, dcAtlas;
    HBITMAP bmBuffer, bmAtlas;
    HGDIOBJ oldB, oldA;
    uint32_t *buffer, *atlas;
    int painted;                        /* glyphs already in the atlas */
    int covered;
} View;

static View views[MAX_VIEWS];
static int nViews;
static HWND control;                    /* hidden window: tray icon and system messages */
static HBRUSH brush;
static int windowed, paused, locked, retries;
static double animTime;                 /* animation time: stands still while paused */
static UINT taskbarMsg;

static struct { wchar_t letter; int color; } glyphs[MAX_GLYPHS];
static int nGlyphs, maxGlyphs = FEW_GLYPHS;

static uint16_t hashTable[16384];       /* hash table: 0 = free; otherwise, glyph number + 1 */

int glyph(wchar_t letter, int color) {
    uint32_t h = ((uint32_t)color * 31u + letter) * 2654435761u >> 18;
    for (; hashTable[h]; h = (h + 1) & 16383)
        if (glyphs[hashTable[h] - 1].letter == letter && glyphs[hashTable[h] - 1].color == color) return hashTable[h] - 1;
    if (nGlyphs >= maxGlyphs) return -1;
    glyphs[nGlyphs].letter = letter;
    glyphs[nGlyphs].color = color;
    hashTable[h] = (uint16_t)++nGlyphs;
    return nGlyphs - 1;
}

static void forgetGlyphs(void) {
    nGlyphs = 0;
    maxGlyphs = (rain || katakana) && wallpaper != &DONUT ? MAX_GLYPHS : FEW_GLYPHS;
    memset(hashTable, 0, sizeof hashTable);
    filmForget();
}

static COLORREF toRef(int c) { return RGB(c >> 16 & 255, c >> 8 & 255, c & 255); }

static HBITMAP createCanvas(HDC dc, int w, int h, uint32_t **px) {
    BITMAPINFO b = {0};
    b.bmiHeader.biSize = sizeof b.bmiHeader;
    b.bmiHeader.biWidth = w;
    b.bmiHeader.biHeight = -h;          /* negative: the first row is the top one */
    b.bmiHeader.biPlanes = 1;
    b.bmiHeader.biBitCount = 32;
    return CreateDIBSection(dc, &b, DIB_RGB_COLORS, (void **)px, NULL, 0);
}

static void freeBuffers(View *v) {
    if (v->state) wallpaper->destroy(v->state);
    if (v->dcBuffer) { SelectObject(v->dcBuffer, v->oldB); DeleteDC(v->dcBuffer); }
    if (v->dcAtlas) { SelectObject(v->dcAtlas, v->oldA); DeleteDC(v->dcAtlas); }
    if (v->bmBuffer) DeleteObject(v->bmBuffer);
    if (v->bmAtlas) DeleteObject(v->bmAtlas);
    free(v->r.cells); free(v->prev);
    v->state = NULL; v->dcBuffer = v->dcAtlas = NULL; v->bmBuffer = v->bmAtlas = NULL;
    v->buffer = v->atlas = NULL; v->r.cells = v->prev = NULL;
}

/* Draws each letter only once, when it first appears; from then on it is just copied. Slot 0 is plain background */
static void paintAtlas(View *v) {
    const int cw = v->r.cw, ch = v->r.ch;
    if (!v->painted) {
        RECT r = {0, 0, cw * PER_ROW, ch * ((maxGlyphs + 1) / PER_ROW)};
        FillRect(v->dcAtlas, &r, brush);
    }
    HFONT f = CreateFontW(-ch, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                          CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    HGDIOBJ oldFont = SelectObject(v->dcAtlas, f);
    TEXTMETRICW tm;
    GetTextMetricsW(v->dcAtlas, &tm);
    SetBkMode(v->dcAtlas, TRANSPARENT);
    SetTextAlign(v->dcAtlas, TA_CENTER | TA_TOP);
    GdiFlush();
    for (int i = v->painted; i < nGlyphs; i++) {
        int x = (i + 1) % PER_ROW * cw, y = (i + 1) / PER_ROW * ch;
        if (glyphs[i].color & FILM(0, 0)) {
            filmPaint(v->atlas + (size_t)y * cw * PER_ROW + x, cw * PER_ROW, cw, ch, glyphs[i].letter, glyphs[i].color, *wallpaper->color);
            continue;
        }
        RECT c = {x, y, x + cw, y + ch};
        SetTextColor(v->dcAtlas, toRef(glyphs[i].color));
        const int accented = glyphs[i].letter >= 0xC0 && glyphs[i].letter <= 0xDE;  /* À-Þ: lowered a little so that the accent fits */
        ExtTextOutW(v->dcAtlas, x + cw / 2, y + (accented && tm.tmHeight > ch ? 0 : (ch - tm.tmHeight) / 2), ETO_CLIPPED, &c, &glyphs[i].letter, 1, NULL);
    }
    v->painted = nGlyphs;
    SelectObject(v->dcAtlas, oldFont);
    DeleteObject(f);
    GdiFlush();
}

static int prepareView(View *v) {
    RECT t;
    Grid *r = &v->r;
    freeBuffers(v);
    GetClientRect(v->window, &t);
    r->W = t.right > 0 ? t.right : 1;
    r->H = t.bottom > 0 ? t.bottom : 1;
    r->ch = (int)((r->W < r->H ? r->W : r->H) / *wallpaper->rows + 0.5f); if (r->ch < 8) r->ch = 8;
    r->cw = (int)(r->ch * 0.6f + 0.5f); if (r->cw < 5) r->cw = 5;
    r->c0 = r->f0 = 0;
    r->cols = (r->W + r->cw - 1) / r->cw;
    r->rows = (r->H + r->ch - 1) / r->ch;
    if (wallpaper->region) wallpaper->region(r);

    size_t n = sizeof(int16_t) * r->cols * r->rows;
    r->cells = malloc(n);
    v->prev = malloc(n);
    v->painted = 0;
    v->state = wallpaper->create(r);

    HDC dc = GetDC(v->window);
    v->dcBuffer = CreateCompatibleDC(dc);
    v->dcAtlas = CreateCompatibleDC(dc);
    v->bmBuffer = createCanvas(dc, r->cols * r->cw, r->rows * r->ch, &v->buffer);
    v->bmAtlas = createCanvas(dc, r->cw * PER_ROW, r->ch * ((maxGlyphs + 1) / PER_ROW), &v->atlas);
    ReleaseDC(v->window, dc);
    if (v->bmBuffer) v->oldB = SelectObject(v->dcBuffer, v->bmBuffer);
    if (v->bmAtlas) v->oldA = SelectObject(v->dcAtlas, v->bmAtlas);
    if (!r->cells || !v->prev || !v->state || !v->bmBuffer || !v->bmAtlas) { freeBuffers(v); return 0; }
    paintAtlas(v);
    RECT b = {0, 0, r->cols * r->cw, r->rows * r->ch};
    FillRect(v->dcBuffer, &b, brush);
    GdiFlush();
    memset(v->prev, 255, n);            /* all empty (-1), like the buffer */
    return 1;
}

/* The first mistake in asciidesk.ini, at the top of the wallpaper until it is fixed */
static void drawProblem(Grid *r) {
    wchar_t t[240];
    if (!nProblems) return;
    if (nProblems > 1) swprintf(t, 240, L"asciidesk.ini - %ls (and %d more)", problems[0], nProblems - 1);
    else swprintf(t, 240, L"asciidesk.ini - %ls", problems[0]);
    const int n = (int)wcslen(t), row = r->rows > 1, from = n < r->cols ? (r->cols - n) / 2 : 0;
    for (int i = 0; i < n && i < r->cols; i++) r->cells[row * r->cols + from + i] = (int16_t)(t[i] == L' ' ? -1 : glyph(t[i], 0xff6450));
}

/* Copies the cells that changed to the buffer and sends only those runs to the window */
static void drawView(View *v, float dt) {
    Grid *r = &v->r;
    if (!v->state) return;
    memset(r->cells, 255, sizeof(int16_t) * r->cols * r->rows);
    wallpaper->advance(v->state, r, dt, animTime);
    drawProblem(r);
    if (v->painted < nGlyphs) paintAtlas(v);

    const int cw = r->cw, ch = r->ch, step = r->cols * cw, atlasStride = cw * PER_ROW;
    HDC dc = GetDC(v->window);
    GdiFlush();
    for (int f = 0; f < r->rows; f++) {
        int ini = -1, last = -1;
        const int16_t *now = r->cells + (size_t)f * r->cols;
        int16_t *prev = v->prev + (size_t)f * r->cols;
        for (int c = 0; c <= r->cols; c++) {
            if (ini >= 0 && (c == r->cols || c - last > 12)) { /* end of the run */
                BitBlt(dc, (r->c0 + ini) * cw, (r->f0 + f) * ch, (last - ini + 1) * cw, ch, v->dcBuffer, ini * cw, f * ch, SRCCOPY);
                ini = -1;
            }
            if (c == r->cols || now[c] == prev[c]) continue;
            prev[c] = now[c];
            const int g = now[c] + 1;
            const uint32_t *o = v->atlas + (size_t)(g / PER_ROW) * ch * atlasStride + (size_t)(g % PER_ROW) * cw;
            uint32_t *d = v->buffer + (size_t)f * ch * step + (size_t)c * cw;
            for (int y = 0; y < ch; y++, o += atlasStride, d += step) memcpy(d, o, cw * sizeof *d);
            if (ini < 0) ini = c;
            last = c;
        }
    }
    ReleaseDC(v->window, dc);
}

/* Full repaint: Windows asks for it when the window is uncovered */
static void repaint(View *v, HDC dc) {
    const Grid *r = &v->r;
    RECT t = {0, 0, r->W, r->H};
    if (v->buffer) {
        int x = r->c0 * r->cw, y = r->f0 * r->ch, w = r->cols * r->cw, h = r->rows * r->ch;
        BitBlt(dc, x, y, w, h, v->dcBuffer, 0, 0, SRCCOPY);
        ExcludeClipRect(dc, x, y, x + w, y + h);
    }
    FillRect(dc, &t, brush);
}

static View *viewOf(HWND h) {
    for (int i = 0; i < nViews; i++) if (views[i].window == h) return &views[i];
    return NULL;
}

/* ------------------------- Behind the icons ------------------------- */

static BOOL CALLBACK findLayer(HWND h, LPARAM p) {
    if (FindWindowExW(h, NULL, L"SHELLDLL_DefView", NULL)) {
        HWND w = FindWindowExW(NULL, h, L"WorkerW", NULL);
        if (w) *(HWND *)p = w;
    }
    return TRUE;
}

/* Windows has no official way to do this. There are two possible desktops:
 *   up to 23H2:   icons in one window, and behind it another one (WorkerW) that we join
 *   since 24H2:   icons and wallpaper are children of Progman; we go between them */
static int attachToDesktop(View *v) {
    HWND progman = FindWindowW(L"Progman", NULL), layer = NULL;
    DWORD_PTR x;
    if (!progman) return 0;
    SendMessageTimeoutW(progman, 0x052C, 0xD, 0, SMTO_NORMAL, 1000, &x);
    SendMessageTimeoutW(progman, 0x052C, 0xD, 1, SMTO_NORMAL, 1000, &x);

    HWND icons = FindWindowExW(progman, NULL, L"SHELLDLL_DefView", NULL);
    int raised = icons && (GetWindowLongPtrW(progman, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP);
    LONG_PTR e = GetWindowLongPtrW(v->window, GWL_STYLE);
    SetWindowLongPtrW(v->window, GWL_STYLE, (e & ~(LONG_PTR)WS_POPUP) | WS_CHILD);

    if (raised) layer = progman;
    else {
        EnumWindows(findLayer, (LPARAM)&layer);
        if (!layer && icons) layer = progman;  /* desktop not split yet */
    }
    if (!layer) return 0;
    SetParent(v->window, layer);
    if (GetAncestor(v->window, GA_PARENT) != layer) return 0;

    POINT o = {v->screen.left, v->screen.top};
    MapWindowPoints(NULL, layer, &o, 1);
    int w = v->screen.right - v->screen.left, h = v->screen.bottom - v->screen.top;
    SetWindowPos(v->window, layer == progman ? icons : HWND_TOP, o.x, o.y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_FRAMECHANGED);
    if (raised) {
        HWND backdrop = FindWindowExW(progman, NULL, L"WorkerW", NULL);
        if (backdrop) SetWindowPos(backdrop, v->window, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    return 1;
}

static void removeViews(void) {
    for (int i = 0; i < nViews; i++) {
        HWND h = views[i].window, parent = h && IsWindow(h) ? GetAncestor(h, GA_PARENT) : NULL;
        freeBuffers(&views[i]);
        views[i].window = NULL;
        if (h && IsWindow(h)) DestroyWindow(h);
        if (parent && !windowed) RedrawWindow(parent, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }
    nViews = 0;
    forgetGlyphs();
}

static BOOL CALLBACK addMonitor(HMONITOR m, HDC dc, LPRECT r, LPARAM p) {
    MONITORINFO mi = {0};
    mi.cbSize = sizeof mi;
    (void)dc; (void)r; (void)p;
    if (nViews < MAX_VIEWS && GetMonitorInfoW(m, &mi) && (allMonitors || (mi.dwFlags & MONITORINFOF_PRIMARY))) {
        View *v = &views[nViews++];
        memset(v, 0, sizeof *v);
        v->monitor = m;
        v->screen = mi.rcMonitor;
    }
    return TRUE;
}

static int createViews(void) {
    HINSTANCE self = GetModuleHandleW(NULL);
    removeViews();
    if (brush) DeleteObject(brush);
    brush = CreateSolidBrush(toRef(*wallpaper->color));

    if (windowed) {
        nViews = 1;
        memset(views, 0, sizeof *views);
        views->window = CreateWindowExW(0, L"AsciiDeskWallpaper", APP_NAME, WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, 1100, 700, NULL, NULL, self, NULL);
        return views->window && prepareView(views);
    }
    EnumDisplayMonitors(NULL, NULL, addMonitor, 0);
    for (int i = 0; i < nViews; i++) {
        View *v = &views[i];
        /* Since 24H2, Windows only composes windows with WS_EX_LAYERED here */
        v->window = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"AsciiDeskWallpaper", APP_NAME, WS_POPUP,
                                     v->screen.left, v->screen.top, 1, 1, NULL, NULL, self, NULL);
        if (!v->window) { removeViews(); return 0; }
        SetLayeredWindowAttributes(v->window, 0, 255, LWA_ALPHA);
        if (!attachToDesktop(v) || !prepareView(v)) { removeViews(); return 0; }
        InvalidateRect(v->window, NULL, FALSE);
    }
    return nViews > 0;
}

/* The desktop may take a while to be ready when Windows starts: retry for a minute */
static void showWallpaper(void) {
    if (createViews()) { retries = 0; KillTimer(control, 1); return; }
    if (++retries <= 60) { SetTimer(control, 1, 1000, NULL); return; }
    KillTimer(control, 1);
    retries = 0;
    MessageBoxW(NULL, L"AsciiDesk could not place itself behind the desktop icons.\n\n"
                      L"Try: asciidesk.exe --window", APP_NAME, MB_ICONWARNING);
    DestroyWindow(control);
}

static void notifyProblems(void);

/* Applies the settings to the windows that are already there. The new image is drawn before it is shown, so there is no flicker */
static int refreshViews(void) {
    if (brush) DeleteObject(brush);
    brush = CreateSolidBrush(toRef(*wallpaper->color));
    forgetGlyphs();
    int okay = nViews > 0;
    refreshing = 1;
    for (int i = 0; i < nViews && okay; i++) okay = IsWindow(views[i].window) && prepareView(&views[i]);
    refreshing = 0;
    for (int i = 0; i < nViews && okay; i++) {
        drawView(&views[i], 0);
        InvalidateRect(views[i].window, NULL, FALSE);
        UpdateWindow(views[i].window);
    }
    return okay;
}

static void reload(void) {
    const uint32_t before = hashSettings();
    const int monitors = allMonitors;
    readSettings();
    if (iniBusy) return;                /* iniChanged will ask for it again */
    if (hashSettings() != before && (monitors != allMonitors || !refreshViews()) && !windowed) showWallpaper();
    if (!windowed) notifyProblems();
}

/* -------------------------------- Pausing -------------------------------- */

/* Overlays and other windows that let the wallpaper show through */
static int isTransparent(HWND h, LONG_PTR ex) {
    BYTE alpha;
    DWORD flags;
    if (!(ex & WS_EX_LAYERED)) return 0;
    if (!GetLayeredWindowAttributes(h, NULL, &alpha, &flags)) return 1;     /* it draws its own transparency */
    return (flags & LWA_COLORKEY) || ((flags & LWA_ALPHA) && alpha < 255);
}

/* Takes each window away from the visible area of every monitor */
static BOOL CALLBACK checkCovered(HWND h, LPARAM p) {
    Cover *visible = (Cover *)p;
    RECT r;
    DWORD cloaked = 0;
    wchar_t className[32];
    int left = 0;
    if (!IsWindowVisible(h) || IsIconic(h)) return TRUE;
    LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
    if (ex & (WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW)) return TRUE;  /* floating overlays */
    DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    if (cloaked || isTransparent(h, ex) || !GetWindowRect(h, &r)) return TRUE;        /* cloaked: another virtual desktop */
    GetClassNameW(h, className, 32);
    if (!wcscmp(className, L"Progman") || !wcscmp(className, L"WorkerW") || !wcscmp(className, L"Shell_TrayWnd")) return TRUE;
    for (int i = 0; i < nViews; i++) {
        if (views[i].covered) continue;
        coverSubtract(&visible[i], &r);
        views[i].covered = coverIsCovered(&visible[i]);
        left |= !views[i].covered;
    }
    return left;                        /* nothing left to see: no need to look at more windows */
}

/* Does any monitor need drawing? If not, the data is still read when it is only because of the windows on top */
enum { STOPPED, HIDDEN, VISIBLE };
static int visibility(void) {
    SYSTEM_POWER_STATUS s;
    int any = 0;
    if (paused || locked || !nViews) return STOPPED;
    if (windowed) return IsIconic(views->window) ? HIDDEN : VISIBLE;
    if (pauseOnBattery && GetSystemPowerStatus(&s) && s.ACLineStatus == 0) return STOPPED;
    static Cover area[MAX_VIEWS];
    for (int i = 0; i < nViews; i++) {
        MONITORINFO mi = {0};
        mi.cbSize = sizeof mi;
        views[i].covered = 0;
        coverStart(&area[i], GetMonitorInfoW(views[i].monitor, &mi) ? mi.rcWork : views[i].screen);
    }
    EnumWindows(checkCovered, (LPARAM)area);
    for (int i = 0; i < nViews; i++) any |= !views[i].covered;
    return any ? VISIBLE : HIDDEN;
}

/* ------------------------------ Tray icon and menu ------------------------------ */

static void trayIcon(DWORD what) {
    NOTIFYICONDATAW n = {0};
    n.cbSize = sizeof n;
    n.hWnd = control;
    n.uID = 1;
    n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    n.uCallbackMessage = WM_TRAY;
    static HICON small;                 /* LoadIcon would give the large one, and Windows would shrink it */
    if (!small) small = LoadImageW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    n.hIcon = small;
    wcscpy(n.szTip, paused ? L"AsciiDesk (paused)" : APP_NAME);
    Shell_NotifyIconW(what, &n);
}


/* A notification with the first mistake found in asciidesk.ini. Windows may hide it, so the wallpaper and the menu show it too */
static void notifyProblems(void) {
    NOTIFYICONDATAW n = {0};
    if (!nProblems || !control) return;
    n.cbSize = sizeof n;
    n.hWnd = control;
    n.uID = 1;
    n.uFlags = NIF_INFO;
    n.dwInfoFlags = NIIF_WARNING;
    wcscpy(n.szInfoTitle, L"Check asciidesk.ini");
    if (nProblems > 1) swprintf(n.szInfo, 256, L"%ls\nThere are %d more: see Diagnostics in the menu.", problems[0], nProblems - 1);
    else swprintf(n.szInfo, 256, L"%ls", problems[0]);
    Shell_NotifyIconW(NIM_MODIFY, &n);
}

static int startsWithWindows(void) {
    return RegGetValueW(HKEY_CURRENT_USER, KEY_RUN, L"AsciiDesk", RRF_RT_REG_SZ, NULL, NULL, NULL) == ERROR_SUCCESS;
}

/* Also called on every start, so that moving the program to another folder does not break it */
static void enableStartup(void) {
    wchar_t r[MAX_PATH], v[MAX_PATH + 4];
    GetModuleFileNameW(NULL, r, MAX_PATH);
    int n = swprintf(v, MAX_PATH + 4, L"\"%ls\"", r);
    if (n <= 0) return;
    RegSetKeyValueW(HKEY_CURRENT_USER, KEY_RUN, L"AsciiDesk", REG_SZ, v, (DWORD)(n + 1) * sizeof(wchar_t));
}

static void toggleStartup(void) {
    if (startsWithWindows()) RegDeleteKeyValueW(HKEY_CURRENT_USER, KEY_RUN, L"AsciiDesk");
    else enableStartup();
}

static void menu(void) {
    POINT p;
    HMENU m = CreatePopupMenu();
    if (nProblems) {
        wchar_t t[64];
        swprintf(t, 64, nProblems == 1 ? L"%d mistake in asciidesk.ini..." : L"%d mistakes in asciidesk.ini...", nProblems);
        AppendMenuW(m, MF_STRING, M_DIAGNOSTICS, t);
        AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    }
    for (int i = 0; i < N_WALLPAPERS; i++)
        AppendMenuW(m, MF_STRING | (WALLPAPERS[i] == wallpaper ? MF_CHECKED : 0), M_WALLPAPER + i, WALLPAPERS[i]->name);
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, M_PAUSE, paused ? L"Resume" : L"Pause");
    HMENU themes = CreatePopupMenu(), languages = CreatePopupMenu();
    for (int i = 0; themeName(i); i++) {
        if (i && themeGroup(i) != themeGroup(i - 1)) AppendMenuW(themes, MF_SEPARATOR, 0, NULL);
        AppendMenuW(themes, MF_STRING | (_wcsicmp(themeName(i), theme) ? 0 : MF_CHECKED), M_THEME + i, themeName(i));
    }
    if (fileColors || themeIsCustom()) {
        AppendMenuW(themes, MF_SEPARATOR, 0, NULL);
        AppendMenuW(themes, MF_STRING | (themeIsCustom() ? MF_CHECKED : 0), M_CUSTOM_COLORS, L"Colors in asciidesk.ini");
    }
    AppendMenuW(m, MF_POPUP, (UINT_PTR)themes, L"Theme");
    for (int i = 0; languageName(i); i++)
        AppendMenuW(languages, MF_STRING | (i == languageChosen() ? MF_CHECKED : 0), M_LANGUAGE + i, languageName(i));
    AppendMenuW(m, MF_POPUP, (UINT_PTR)languages, L"Wallpaper language");
    AppendMenuW(m, MF_STRING, M_SETTINGS, L"Settings...");
    AppendMenuW(m, MF_STRING, M_DIAGNOSTICS, L"Diagnostics...");
    AppendMenuW(m, MF_STRING | (startsWithWindows() ? MF_CHECKED : 0), M_STARTUP, L"Start with Windows");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, M_QUIT, L"Quit");
    GetCursorPos(&p);
    SetForegroundWindow(control);       /* otherwise the menu does not close when clicking elsewhere */
    TrackPopupMenu(m, TPM_RIGHTBUTTON, p.x, p.y, 0, control, NULL);
    PostMessageW(control, WM_NULL, 0, 0);
    DestroyMenu(m);
}

static LRESULT CALLBACK procControl(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == taskbarMsg && taskbarMsg) {  /* Explorer has restarted */
        trayIcon(NIM_ADD);
        showWallpaper();
        return 0;
    }
    switch (m) {
    case WM_TRAY:
        if (l == WM_RBUTTONUP || l == WM_LBUTTONUP) menu();
        else if (l == NIN_BALLOONUSERCLICK) SendMessageW(h, WM_COMMAND, M_SETTINGS, 0);
        return 0;
    case WM_COMMAND:
        if (LOWORD(w) >= M_WALLPAPER && LOWORD(w) < M_WALLPAPER + N_WALLPAPERS) {
            removeViews();              /* before switching: free what the current wallpaper owns */
            wallpaper = WALLPAPERS[LOWORD(w) - M_WALLPAPER];
            saveWallpaper();
            showWallpaper();
            return 0;
        }
        if (LOWORD(w) == M_CUSTOM_COLORS || (LOWORD(w) >= M_THEME && themeName(LOWORD(w) - M_THEME))) {
            char name[MAX_TEXT * 4 + 1];
            WideCharToMultiByte(CP_UTF8, 0, LOWORD(w) == M_CUSTOM_COLORS ? L"custom" : themeName(LOWORD(w) - M_THEME), -1, name, sizeof name, NULL, NULL);
            for (char *c = name; *c; c++) if (*c >= 'A' && *c <= 'Z') *c += 'a' - 'A';
            if (writeGeneral("theme", name)) reload();
            else MessageBoxW(NULL, L"The theme could not be saved in asciidesk.ini.", APP_NAME, MB_ICONWARNING);
            return 0;
        }
        if (LOWORD(w) >= M_LANGUAGE && LOWORD(w) < M_CUSTOM_COLORS && languageName(LOWORD(w) - M_LANGUAGE)) {
            char id[16];
            WideCharToMultiByte(CP_UTF8, 0, languageId(LOWORD(w) - M_LANGUAGE), -1, id, sizeof id, NULL, NULL);
            if (writeGeneral("language", id)) reload();
            else MessageBoxW(NULL, L"The language could not be saved in asciidesk.ini.", APP_NAME, MB_ICONWARNING);
            return 0;
        }
        switch (LOWORD(w)) {
        case M_PAUSE: paused = !paused; trayIcon(NIM_MODIFY); break;
        case M_SETTINGS: { wchar_t r[MAX_PATH + 16]; createIni(); iniPath(r); ShellExecuteW(NULL, L"open", L"notepad.exe", r, NULL, SW_SHOWNORMAL); break; }
        case M_DIAGNOSTICS: runDiagnostics(); break;
        case M_STARTUP: toggleStartup(); break;
        case M_QUIT: DestroyWindow(h); break;
        }
        return 0;
    case WM_TIMER: showWallpaper(); return 0;
    case WM_DISPLAYCHANGE: SetTimer(h, 1, 700, NULL); return 0;  /* resolution or monitors changed */
    case WM_WTSSESSION_CHANGE:
        if (w == WTS_SESSION_LOCK) locked = 1;
        if (w == WTS_SESSION_UNLOCK) locked = 0;
        return 0;
    case WM_DESTROY:
        removeViews();
        trayIcon(NIM_DELETE);
        WTSUnRegisterSessionNotification(h);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static LRESULT CALLBACK procWallpaper(HWND h, UINT m, WPARAM w, LPARAM l) {
    View *v = viewOf(h);
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        if (v) repaint(v, dc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_SIZE:
        if (windowed && v && w != SIZE_MINIMIZED) { prepareView(v); InvalidateRect(h, NULL, FALSE); }
        return 0;
    case WM_DESTROY:
        if (windowed && v) PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

/* -------------------------------- Main loop -------------------------------- */

static double seconds(void) {
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / f.QuadPart;
}

static int mainLoop(void) {
    HANDLE t = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!t) t = CreateWaitableTimerW(NULL, FALSE, NULL);
    double prev = seconds(), nextFrame = prev, nextCheck = 0, spentTotal = 0;
    int state = VISIBLE, measured = 0;
    for (;;) {
        MSG m;
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) { CloseHandle(t); return (int)m.wParam; }
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        double now = seconds(), wait;
        if (now >= nextCheck) {
            if (iniChanged()) reload();  /* saving the .ini is enough */
            state = visibility();
            nextCheck = now + (iniSettling ? 0.2 : 0.5);
        }
        if (paused || locked) state = STOPPED;
        if (state != VISIBLE) {
            if (state == HIDDEN && (wallpaper == &COLUMN || wallpaper == &DASHBOARD)) sysCovered();
            prev = now;
            nextFrame = now;
            wait = 0.5;                 /* asleep: only checks whether it becomes visible again */
        } else {
            if (now >= nextFrame) {
                float dt = (float)(now - prev < 0.25 ? now - prev : 0.25);
                animTime += dt;
                prev = now;
                for (int i = 0; i < nViews; i++) if (!views[i].covered) drawView(&views[i], dt);
                nextFrame += 1 / *wallpaper->fps;
                if (nextFrame < now) nextFrame = now + 1 / *wallpaper->fps;
                spentTotal += seconds() - now;
                if (windowed && ++measured >= (int)*wallpaper->fps * 2) {
                    wchar_t s[96];
                    swprintf(s, 96, L"%ls: %.2f ms per frame", wallpaper->name, spentTotal * 1000 / measured);
                    SetWindowTextW(views->window, s);
                    spentTotal = measured = 0;
                }
            }
            wait = nextFrame - seconds();
        }
        if (wait > 0) {
            LARGE_INTEGER d;
            d.QuadPart = -(LONGLONG)(wait * 1e7);
            SetWaitableTimer(t, &d, 0, NULL, NULL, FALSE);
            MsgWaitForMultipleObjects(1, &t, FALSE, INFINITE, QS_ALLINPUT);
        }
    }
}

/* ------------------- Coming from the first versions: donut.exe and fondos.exe ------------------- */

static void adoptOldIni(void) {
    wchar_t now[MAX_PATH + 16], old[MAX_PATH + 16];
    iniPath(now);
    wcscpy(old, now);
    wcscpy(wcsrchr(old, L'\\') + 1, L"fondos.ini");
    CopyFileW(old, now, TRUE);          /* does nothing if there is no old file or the new one exists */
}

/* Their "start with Windows" becomes ours; otherwise they would keep starting on their own */
static void adoptOldStartup(void) {
    static const wchar_t *const OLD[] = {L"DonutASCII", L"FondosASCII"};
    int enabled = startsWithWindows();
    for (int i = 0; i < 2; i++) if (RegDeleteKeyValueW(HKEY_CURRENT_USER, KEY_RUN, OLD[i]) == ERROR_SUCCESS) enabled = 1;
    if (enabled) enableStartup();
}

/* Otherwise there would be two wallpapers, one on top of the other */
static void quitOldVersions(void) {
    static const wchar_t *const OLD[] = {L"DonutControl", L"FondosControl"};
    for (int k = 0; k < 2; k++) {
        HWND old = FindWindowW(OLD[k], NULL);
        if (old) PostMessageW(old, WM_COMMAND, 5, 0);       /* 5: "Quit" in both */
        for (int i = 0; i < 30 && old && IsWindow(old); i++) Sleep(100);
    }
}

int WINAPI wWinMain(HINSTANCE self, HINSTANCE x, PWSTR args, int showMode) {
    (void)x; (void)showMode;
    windowed = args && (wcsstr(args, L"--window") || wcsstr(args, L"--ventana"));
    demo = args && wcsstr(args, L"--demo") != NULL;
    HANDLE single = CreateMutexW(NULL, FALSE, windowed ? L"AsciiDeskWindow" : L"AsciiDeskWallpaper");
    if (single && GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxW(NULL, L"AsciiDesk is already running: look for its icon next to the clock.", APP_NAME, MB_ICONINFORMATION);
        return 0;
    }
    if (!windowed) quitOldVersions();
    adoptOldIni();
    readSettings();
    wallpaper = savedWallpaper();
    if (!wallpaper) wallpaper = WALLPAPERS[0];
    for (const wchar_t *a = args ? args : L""; *a; ) {  /* wallpaper named on the command line */
        wchar_t id[32];
        size_t n = wcscspn(a, L" \t");
        if (n && n < 32) {
            wcsncpy(id, a, n);
            id[n] = 0;
            if (findWallpaper(id)) wallpaper = findWallpaper(id);
        }
        a += n + wcsspn(a + n, L" \t");
    }
    if (!windowed) { saveWallpaper(); adoptOldStartup(); }

    WNDCLASSW c = {0};
    c.hInstance = self;
    c.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    c.hIcon = LoadIconW(self, MAKEINTRESOURCEW(1));
    c.lpfnWndProc = procWallpaper;
    c.lpszClassName = L"AsciiDeskWallpaper";
    RegisterClassW(&c);
    c.lpfnWndProc = procControl;
    c.lpszClassName = L"AsciiDeskControl";
    RegisterClassW(&c);

    if (windowed) {
        if (!createViews()) return 1;
    } else {
        taskbarMsg = RegisterWindowMessageW(L"TaskbarCreated");
        control = CreateWindowExW(WS_EX_TOOLWINDOW, L"AsciiDeskControl", APP_NAME, WS_POPUP, 0, 0, 0, 0, NULL, NULL, self, NULL);
        if (!control) return 1;
        WTSRegisterSessionNotification(control, NOTIFY_FOR_THIS_SESSION);
        trayIcon(NIM_ADD);
        showWallpaper();
        notifyProblems();
    }
    int r = mainLoop();
    if (single) CloseHandle(single);
    return r;
}
