/* System data, read by a separate thread and only while something is showing it */
#ifndef SYSDATA_H
#define SYSDATA_H
#include "core.h"

#define HISTORY 400
#define MAX_CORES 128
enum { D_CPU, D_CORES, D_RAM, D_GPU, D_VRAM, D_GPUTEMP, D_SENSOR, D_DOWNLOAD, D_UPLOAD, D_PING, D_DISK, D_BATTERY, D_UPTIME, N_ITEMS };

typedef struct {
    int available;                             /* 0 = this PC does not provide it */
    float value;                               /* 0-1 for bars; -1 if meaningless */
    wchar_t text[32], compact[12], extra[48];  /* "34 %", "34%" and details */
    float history[HISTORY];                    /* most recent last, in the units of the item; -1 is a gap */
    int n;
    unsigned total;                            /* values recorded since the start */
    int fresh, missed;                         /* updated in this reading, and readings in a row without an update */
    int warning;                        /* beyond the limit set in [data] */
} Reading;

typedef struct {
    int version;                        /* changes with every reading */
    Reading d[N_ITEMS];
    float cores[MAX_CORES];
    int nCores, onPower;
} SysData;

typedef struct { unsigned items; float every, warnUsage, warnTemp, warnBattery; wchar_t ping[MAX_LIST + 1], drive[MAX_TEXT + 1]; } DataCfg;   /* items: a bit for each D_ in use */

void sysUse(const DataCfg *);                      /* starts the thread or updates its settings */
void formatSize(wchar_t *t, int n, double bytes);  /* "4.2 GB" */
int sysCopy(SysData *);                            /* copies the latest data if new; calling it keeps the thread awake */
void sysDiagnostics(const wchar_t *settings);                         /* opens a report of what each sensor answers in Notepad */
#endif
