/* Everything the common code asks of the system. src/windows and src/macos each implement it all. */
#ifndef PLATFORM_H
#define PLATFORM_H
#include "core.h"

#define MAX_LOCALE 85

/* ------------------------------- Drawing ------------------------------- */

/* Pixels are 0xRRGGBB, first row on top. The top byte belongs to the system: copy it, do not read it */
typedef struct {
    uint32_t *px;
    int w, h, stride;                   /* stride in pixels */
    void *native;
} Canvas;

int canvasCreate(Canvas *, int w, int h, int onScreen);   /* onScreen: it will be shown, not only copied from */
void canvasDestroy(Canvas *);                             /* harmless on an empty one */
void canvasFill(Canvas *, int color);

/* Letters of the wallpaper, each clipped to its cell. px is up to date after lettersEnd */
void lettersBegin(Canvas *, int cw, int ch);
void letterDraw(int x, int y, wchar_t letter, int color);
void lettersEnd(void);

/* One white digit of the clock, centered. Falls back to another font if that one is missing */
void drawDigit(Canvas *, wchar_t symbol, int size, int baseline, const wchar_t *font);

/* ------------------------------ Time and language ------------------------------ */

typedef struct { int hour, minute, second; } TimeOfDay;
double seconds(void);                   /* never goes back; it may start anywhere */
void timeNow(TimeOfDay *);
void dateToday(wchar_t *t, int n, const wchar_t *locale);   /* "MONDAY, DECEMBER 28" */

int systemLocale(wchar_t locale[MAX_LOCALE]);
int isLocale(const wchar_t *);
extern const wchar_t *const AUTOMATIC_LANGUAGE;             /* menu text */

/* 0 if it does not fit */
int toWide(wchar_t *t, int n, const char *utf8);
int toUtf8(char *t, int n, const wchar_t *wide);

/* -------------------------------- Files -------------------------------- */

FILE *settingsOpen(void);               /* NULL if there is no asciidesk.ini */
void settingsCreate(void);              /* writes the default one, never over an existing one */
int settingsChanged(void);              /* saved since the last call? */
FILE *settingsRewrite(void);            /* a temporary file... */
int settingsReplace(int okay);          /* ...that takes the place of asciidesk.ini, or is deleted */

FILE *reportOpen(void);                 /* sensor diagnostics */
void reportShow(void);

/* ----------------------------- Reading thread ----------------------------- */

void threadStart(void (*work)(void));   /* call before the rest */
void dataLock(void);
void dataUnlock(void);
void threadWake(void);
void threadSleep(double seconds);       /* until then or until threadWake; negative: only threadWake */

/* ------------------------------- Sensors ------------------------------- */

#define MAX_CORES 128
enum { LINK_OTHER, LINK_WIFI, LINK_WIRED };
enum { PING_LOST = -1, PING_SKIPPED = -2 };

/* What the system answers, unformatted. Totals that stay at 0 mean it does not provide that */
typedef struct {
    double cpuIdle, cpuTotal, coreIdle[MAX_CORES], coreTotal[MAX_CORES];  /* counters that only grow */
    int nCores;
    unsigned processes, threads;
    double ramUsed, ramTotal, vramUsed, vramTotal, diskFree, diskTotal;   /* bytes */
    float gpu;                          /* 0-1; -1 = unknown */
    wchar_t gpuName[48];
    float gpuTemp, sensor;              /* degrees Celsius; 0 = unknown */
    int online, link;
    unsigned netId;                     /* changes with the network interface */
    double netIn, netOut;               /* bytes since it was connected */
    float battery;                      /* 0-1; -1 = there is none */
    int onPower, charging;
    int batteryMinutes;                 /* -1 = unknown */
    double uptime;                      /* seconds */
} Sensors;

void sensorsStart(void);                /* both are called from the reading thread */
void sensorsRead(Sensors *, const wchar_t *drive);
int ping(const wchar_t *address);       /* milliseconds, PING_LOST, or PING_SKIPPED if it could not be sent */
void sensorsReport(FILE *);             /* its part of the diagnostics; see reportLine */
wchar_t driveLetter(const wchar_t *drive);                  /* for the title of the disk; 0 = none */
#endif
