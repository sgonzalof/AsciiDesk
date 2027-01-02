/* What the core and the wallpapers share. A new wallpaper is a .c file that fills in a
 * "Wallpaper" and is added to the WALLPAPERS list in core.c. */
#ifndef CORE_H
#define CORE_H
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FULL_TURN 6.28318530718f
#define MAX_TEXT 64
#define MAX_LIST 1000

/* Grid of letters. Each cell holds a glyph number, or -1 if empty.
 * It may cover just a region of the screen: c0 and f0 say where it starts. */
typedef struct {
    int W, H, cw, ch;                   /* screen and cell, in pixels */
    int c0, f0, cols, rows;             /* region being drawn, in cells */
    int16_t *cells;
} Grid;

/* One line of the .ini. Types: f number, b yes/no, c color, l ASCII letters, t text, m long text,
 * a IPv4 address or nothing, i language */
typedef struct {
    const char *key;
    char type;
    void *target;                       /* float, int, int 0xRRGGBB, char[65], wchar_t[65] or wchar_t[1001] */
    const char *fallback;
    float min, max;
} Setting;

typedef struct {
    const char *id;                     /* section of the .ini */
    const wchar_t *name;                /* menu text */
    const Setting *settings;            /* ends with {0} */
    const float *fps, *rows;
    const int *color;                   /* screen background */
    void (*region)(Grid *);             /* optional: shrinks c0, f0, cols and rows */
    void *(*create)(const Grid *);      /* NULL on failure */
    void (*advance)(void *, Grid *, float dt, double t);
    void (*destroy)(void *);
} Wallpaper;

/* Added to a color, draws the letter as in the film (rain.c): "size" cells high and wide, of which this is cell "part" */
#define FILM(size, part) ((int)(1u << 24 | (unsigned)(size) << 25 | (unsigned)(part) << 28))

int glyph(wchar_t letter, int color);   /* number for a letter in a color; can be requested at any time */

static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

static inline int mix(int a, int b, float t) {
    int r = 0;
    for (int d = 16; d >= 0; d -= 8) {
        int x = a >> d & 255, y = b >> d & 255;
        r |= (int)(x + (y - x) * t + 0.5f) << d;
    }
    return r;
}

/* Color at position t (0-1) of a list */
static inline int gradient(const int *c, int n, float t) {
    float p = clampf(t, 0, 1) * (n - 1);
    int i = (int)p;
    if (i > n - 2) i = n - 2;
    return mix(c[i], c[i + 1], p - i);
}

float randf(float a, float b);

/* Texts of the wallpapers, in the language chosen in the settings (lang.c) */
enum {
    T_CPU, T_CORES, T_RAM, T_GPU, T_VRAM, T_GPUTEMP, T_SENSOR, T_DOWNLOAD, T_UPLOAD, T_PING, T_DISK, T_BATTERY, T_UPTIME,  /* like D_ in sysdata.h */
    T_PROCESSES, T_BUSIEST, T_ASLEEP, T_WIRED, T_CONNECTED, T_RECEIVED, T_OFFLINE, T_NOREPLY, T_MSTO, T_FREE,
    T_PLUGGED, T_CHARGING, T_UNPLUGGED, T_HOURMIN, T_DAYHOUR, T_HOURSON, T_PEAK, T_SAMPLE, N_TEXTS
};
extern wchar_t language[MAX_TEXT + 1], oldLocale[MAX_TEXT + 1];
void languageApply(void);
const wchar_t *tr(int id);
wchar_t decimalMark(void);
const wchar_t *dateLocale(void);
const wchar_t *languageName(int i), *languageId(int i);
int languageChosen(void);
int languageIsKnown(const wchar_t *);

const char *modernName(const char *);   /* old Spanish names of the settings (compat.c) */

/* The sand clock, for use inside other wallpapers */
typedef struct {
    float fps, rows, size, centerX, centerY, wind, looseGrains;
    int h24, date, seconds, background, color[4];
    wchar_t font[MAX_TEXT + 1];
    int textWidth, dateGap;             /* in columns and rows; 0 = automatic */
    float secondsGap;
} ClockCfg;
extern ClockCfg clockCfg;               /* whatever the [clock] section says */
void *clockCreate(const Grid *, const ClockCfg *);
void clockAdvance(void *, Grid *, float dt);
void clockDestroy(void *);
void clockQuiet(void *, const Grid *, void *rain);      /* keeps the rain away from it */

extern const Setting DATA_SETTINGS[];   /* [data] section, shared by the layouts with system data */
void runDiagnostics(void);
const wchar_t *settingsReport(void);     /* mistakes found in asciidesk.ini, one per line */
extern int refreshing;                  /* the wallpaper is being created again only to apply a setting: skip the entrance */
extern int demo;                        /* sample data, for testing */
/* Color themes (theme.c) */
extern wchar_t theme[MAX_TEXT + 1];
void themeForget(void);
const Setting *themeSection(const char *name);
int themeSectionEnd(void);
void themeApply(void);
int themeExists(const wchar_t *name), themeIsCustom(void), themeGroup(int i);
const wchar_t *themeName(int i);

/* Code rain, behind everything else (rain.c) */
extern int rain, katakana;              /* whatever the theme says */
enum { QUIET_DIM = 1, QUIET_EMPTY };
void *rainCreate(const Grid *);
void rainQuiet(void *, const Grid *, int c, int f, int w, int h, int how), rainLoud(void *, const Grid *);
void rainAdvance(void *, Grid *, float dt);
void rainDestroy(void *);
int filmLetters(void);                  /* does the theme draw with katakana? */
wchar_t filmLetter(unsigned i);
void filmPaint(uint32_t *out, int stride, int cw, int ch, wchar_t letter, int color, int background), filmForget(void);

extern const Wallpaper DONUT, CLOCK, COLUMN, DASHBOARD;
#endif
