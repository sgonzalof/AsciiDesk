/* Color themes for the clock and the layouts with data. The donut keeps its own colors.
 *   theme = neon       one of THEMES
 *   [theme.neon]       in asciidesk.ini: changes only the colors written there
 *   [theme.mine]       a name that is not in THEMES: a new theme, which starts from "base"
 *   rain, katakana     in any of those sections: the effects of Matrix (rain.c)
 *   theme = custom     no theme: the colors in [clock], [column], [dashboard] and [data] */
#include "core.h"

/* Same order as KEYS */
enum { B_BACKGROUND, B_CLOCK, B_DATA = B_CLOCK + 4, N_THEME_COLORS = B_DATA + 12 };
#define MAX_OWN 24

typedef struct {
    const wchar_t *name;                /* also the value of the setting, in any case */
    int one;                            /* built around one color, instead of one for each item */
    int color[N_THEME_COLORS];          /* background; clock, from darkest to brightest; cpu, gpu, temp, ram,
                                         * download, upload, ping, disk, battery, uptime, warning, text */
} Theme;

static const Theme THEMES[] = {
    {L"Aurora", 0, {0x070b0c, 0x163a3a, 0x2a8a7e, 0x92debe, 0xfafae6, 0xff9646, 0xba8cff, 0xff6e8c, 0x60beff,
                    0x6eec96, 0x3cc8b4, 0xa0dc5a, 0xfad260, 0xff78c8, 0xb4c8c8, 0xff3228, 0x7c9090}},
    {L"Neon", 0, {0x0d0518, 0x3a1260, 0xa01f9c, 0xff4fb8, 0xffe6fb, 0xff4fa0, 0xa06bff, 0xff7a59, 0x3fd8ff,
                  0x4ff5d8, 0x3fa0ff, 0xf8f06a, 0xffb13f, 0xf58cff, 0xb8a0e0, 0xffe600, 0x8a74b0}},
    {L"Pastel", 0, {0x11131c, 0x343a5c, 0x7a7fc0, 0xc3b5f0, 0xfdf6ff, 0xf5b88a, 0xc0aff8, 0xf59a9c, 0x96c6f8,
                    0x9ee8ae, 0x80d8dc, 0xc8ec8e, 0xfbdc88, 0xf2aaea, 0xc4c9dc, 0xff4c5c, 0x868da8}},
    {L"Tropical", 0, {0x04110f, 0x0f4a42, 0x12a08a, 0xff8f6b, 0xfff3d6, 0xff7f5c, 0xb58cff, 0xff5d8f, 0x38c8ff,
                      0x9be84a, 0x1fd6b0, 0xf4f06a, 0xffb52e, 0xff9fd0, 0xa8c8c0, 0xff2a2a, 0x6f9a90}},
    {L"Arcade", 0, {0x000000, 0x1a2a8a, 0x2f6bff, 0xffe02e, 0xffffff, 0xff8c1a, 0xb455ff, 0xff4060, 0x3aa0ff,
                    0x3dff5a, 0x00e0d0, 0xd8ff30, 0xffe02e, 0xff5ad8, 0xc8c8c8, 0xff0000, 0x8890a0}},
    {L"Sunset", 0, {0x140a1a, 0x4a1f5c, 0xb8406e, 0xff9a5a, 0xffe8b8, 0xff9a4a, 0xa884ff, 0xff5f6e, 0x5fa8f0,
                    0xa8d86a, 0x4fc8b8, 0xf0e878, 0xffc83a, 0xff7ec0, 0xc8b0c0, 0xff1f3a, 0x947898}},
    {L"Reef", 0, {0x03101f, 0x0c3a5e, 0x1485b0, 0x6fe0e8, 0xf0fffb, 0xff8d6a, 0x9a95ff, 0xff6a88, 0x4fa8ff,
                  0x7fe8a0, 0x20d0c8, 0xd0f07a, 0xffd05a, 0xff9ad0, 0xa8c0d0, 0xff3a30, 0x6890a8}},
    {L"Jewels", 0, {0x08070f, 0x2a1f5a, 0x6a3fc0, 0xd4a83a, 0xfff2c8, 0xf08a2a, 0x9d6bf5, 0xf04a68, 0x3f8cff,
                    0x2fc873, 0x12b8a8, 0xb8d83a, 0xf5c83a, 0xe860c0, 0xb0a8c8, 0xff2020, 0x8078a0}},
    {L"Galaxy", 0, {0x070818, 0x232a6a, 0x5a5fe0, 0x8fd0ff, 0xffffff, 0xffa060, 0xa080ff, 0xff7088, 0x50b0ff,
                    0x70e8a0, 0x40d8e0, 0xd8e880, 0xffd070, 0xff88e0, 0xb0b8e0, 0xff3040, 0x7880b0}},
    {L"Matrix", 1, {0x000000, 0x083a08, 0x148a15, 0x3cfa3e, 0xaeffb8, 0x3cfa3e, 0x3ad83b, 0x86ff78, 0x30c031,
                    0x66ff66, 0x38d038, 0x78f06a, 0x50e050, 0x40f058, 0x68c068, 0xff4438, 0x449a44}},
    {L"Amber", 1, {0x0c0702, 0x4a2600, 0xa85c00, 0xffae2e, 0xfff0cc, 0xffb02e, 0xff8f1f, 0xff6a3a, 0xffcf66,
                   0xffc247, 0xe0902a, 0xffdd8a, 0xf0a030, 0xffb878, 0xd0a878, 0xff3020, 0x9a7848}},
    {L"Mono", 1, {0x08090a, 0x2c3034, 0x6c7278, 0xb8bec4, 0xffffff, 0xf0f2f4, 0xc0c6cc, 0xd8dce0, 0xa4abb2,
                  0xe4e8ea, 0xb0b6bc, 0xd0d4d8, 0x989fa6, 0xccd1d6, 0xa8aeb4, 0xff3b30, 0x747b82}},
};
#define N_THEMES ((int)(sizeof THEMES / sizeof *THEMES))

/* The [theme.x] sections. A value of -1 is not written there */
typedef struct { wchar_t name[MAX_TEXT + 1], base[MAX_TEXT + 1]; int color[N_THEME_COLORS], rain, katakana; } Own;
static Own own[MAX_OWN], current;
static int nOwn;

wchar_t theme[MAX_TEXT + 1];
int rain, katakana;

static const Setting KEYS[] = {
    {"background", 'c', &current.color[B_BACKGROUND], "", 0, 0},
    {"color1", 'c', &current.color[B_CLOCK], "", 0, 0},
    {"color2", 'c', &current.color[B_CLOCK + 1], "", 0, 0},
    {"color3", 'c', &current.color[B_CLOCK + 2], "", 0, 0},
    {"color4", 'c', &current.color[B_CLOCK + 3], "", 0, 0},
    {"colorCpu", 'c', &current.color[B_DATA], "", 0, 0},
    {"colorGpu", 'c', &current.color[B_DATA + 1], "", 0, 0},
    {"colorTemp", 'c', &current.color[B_DATA + 2], "", 0, 0},
    {"colorRam", 'c', &current.color[B_DATA + 3], "", 0, 0},
    {"colorDownload", 'c', &current.color[B_DATA + 4], "", 0, 0},
    {"colorUpload", 'c', &current.color[B_DATA + 5], "", 0, 0},
    {"colorPing", 'c', &current.color[B_DATA + 6], "", 0, 0},
    {"colorDisk", 'c', &current.color[B_DATA + 7], "", 0, 0},
    {"colorBattery", 'c', &current.color[B_DATA + 8], "", 0, 0},
    {"colorUptime", 'c', &current.color[B_DATA + 9], "", 0, 0},
    {"colorWarning", 'c', &current.color[B_DATA + 10], "", 0, 0},
    {"colorText", 'c', &current.color[B_DATA + 11], "", 0, 0},
    {"rain", 'b', &current.rain, "", 0, 0},
    {"katakana", 'b', &current.katakana, "", 0, 0},
    {"base", 't', current.base, "", 0, 0},
    {0}
};

static int findTheme(const wchar_t *name) {
    for (int i = 0; i < N_THEMES; i++) if (!_wcsicmp(name, THEMES[i].name)) return i;
    return -1;
}

static int findOwn(const wchar_t *name) {
    for (int i = 0; i < nOwn; i++) if (!_wcsicmp(name, own[i].name)) return i;
    return -1;
}

static int isCustom(const wchar_t *name) { return !*name || !_wcsicmp(name, L"custom"); }
int themeExists(const wchar_t *name) { return isCustom(name) || findTheme(name) >= 0 || findOwn(name) >= 0; }

/* ------------------------ Reading asciidesk.ini ------------------------ */

void themeForget(void) { nOwn = 0; theme[0] = current.name[0] = 0; }

/* Starts a [theme.name] section. NULL if it cannot be used */
const Setting *themeSection(const char *name) {
    wchar_t w[MAX_TEXT + 1];
    themeSectionEnd();
    if (!MultiByteToWideChar(CP_UTF8, 0, name, -1, w, MAX_TEXT + 1) || isCustom(w)) return NULL;
    const int i = findOwn(w);
    if (i < 0 && nOwn == MAX_OWN) return NULL;
    if (i >= 0) current = own[i];       /* the same section twice: they add up */
    else {
        for (int c = 0; c < N_THEME_COLORS; c++) current.color[c] = -1;
        current.rain = current.katakana = -1;
        current.base[0] = 0;
    }
    wcscpy(current.name, w);
    return KEYS;
}

/* Keeps the section that was being read, if any. Returns 0 if its base does not exist */
int themeSectionEnd(void) {
    if (!current.name[0]) return 1;
    const int i = findOwn(current.name);
    const int okay = !*current.base || findTheme(current.base) >= 0;
    own[i < 0 ? nOwn++ : i] = current;
    current.name[0] = 0;
    return okay;
}

static void set(const Setting *a, const char *key, int color) {
    for (; a->key; a++) if (!strcmp(a->key, key)) *(int *)a->target = color;
}

/* Replaces the colors of the settings with the ones of the theme */
void themeApply(void) {
    const int mine = findOwn(theme);
    int i = findTheme(theme);
    rain = katakana = 0;
    if (isCustom(theme) || (i < 0 && mine < 0)) return;
    if (i < 0) i = findTheme(own[mine].base);
    const Theme *t = &THEMES[i < 0 ? 0 : i];
    rain = katakana = !wcscmp(t->name, L"Matrix");
    if (mine >= 0 && own[mine].rain >= 0) rain = own[mine].rain;
    if (mine >= 0 && own[mine].katakana >= 0) katakana = own[mine].katakana;
    for (int c = 0; c < N_THEME_COLORS; c++) {
        const int color = mine >= 0 && own[mine].color[c] >= 0 ? own[mine].color[c] : t->color[c];
        if (c < B_DATA) set(CLOCK.settings, KEYS[c].key, color);
        else set(DATA_SETTINGS, KEYS[c].key, color);
        if (c == B_BACKGROUND) {
            set(COLUMN.settings, KEYS[c].key, color);
            set(DASHBOARD.settings, KEYS[c].key, color);
        }
    }
}

/* --------------------------------- Menu --------------------------------- */

/* The built-in ones and then those of the user. NULL after the last one */
const wchar_t *themeName(int i) {
    if (i < N_THEMES) return THEMES[i].name;
    i -= N_THEMES;
    for (int k = 0; k < nOwn; k++) if (findTheme(own[k].name) < 0 && !i--) return own[k].name;
    return NULL;
}

/* 0: a color for each item, 1: one color, 2: made by the user */
int themeGroup(int i) { return i < N_THEMES ? THEMES[i].one : 2; }
int themeIsCustom(void) { return isCustom(theme) || !themeExists(theme); }
