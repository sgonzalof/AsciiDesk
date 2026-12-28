/* Turns the raw answers of the sensors into texts, histories and warnings, on a separate thread */
#include "platform.h"
#include "sysdata.h"
#include <stdarg.h>
#include <stdatomic.h>

static SysData sysData;                 /* guarded by dataLock */
static DataCfg cfg;                     /* guarded by dataLock */
static atomic_uint lastUse;             /* in milliseconds */

static unsigned milliseconds(void) { return (unsigned)(uint64_t)(seconds() * 1000); }

/* ------------------------------ Helpers ------------------------------ */

static void record(Reading *d, float v) {
    if (d->n < HISTORY) d->history[d->n++] = v;
    else { memmove(d->history, d->history + 1, sizeof(float) * (HISTORY - 1)); d->history[HISTORY - 1] = v; }
}

static void localizeDecimal(wchar_t *t) { for (; *t; t++) if (*t == L'.') *t = decimalMark(); }

static void setPercent(Reading *d, float v) {
    v = clampf(v, 0, 1);
    d->available = 1;
    d->value = v;
    swprintf(d->text, 32, L"%d %%", (int)(v * 100 + 0.5f));
    swprintf(d->compact, 12, L"%d%%", (int)(v * 100 + 0.5f));
    record(d, v);
}

static void setDegrees(Reading *d, float t) {
    d->available = 1;
    d->value = clampf((t - 20) / 80, 0, 1);  /* from 20 to 100 degrees */
    swprintf(d->text, 32, L"%d \u00B0C", (int)(t + 0.5f));
    swprintf(d->compact, 12, L"%d\u00B0", (int)(t + 0.5f));
    record(d, t);
}

void formatSize(wchar_t *t, int n, double b) {
    const wchar_t *u[] = {L"B", L"KB", L"MB", L"GB", L"TB"};
    int i = 0;
    while (b >= 1000 && i < 4) { b /= 1024; i++; }
    swprintf(t, n, b < 100 && i > 1 ? L"%.1f %ls" : L"%.0f %ls", b, u[i]);
    localizeDecimal(t);
}

static void setSpeed(Reading *d, double bs) {
    wchar_t t[24];
    d->available = 1;
    d->value = -1;
    formatSize(t, 24, bs);
    swprintf(d->text, 32, L"%ls/s", t);
    swprintf(d->compact, 12, L"%ls", t);
    if (wcschr(d->compact, L' ')) *wcschr(d->compact, L' ') = 0;
    record(d, (float)bs);
}

/* ------------------------------ CPU and memory ------------------------------ */

static void showCpu(SysData *o, const Sensors *s) {
    static double prevIdle, prevTotal, idle[MAX_CORES], total[MAX_CORES];
    static int nPrev;
    if (s->cpuTotal > 0) {
        if (prevTotal && s->cpuTotal > prevTotal) setPercent(&o->d[D_CPU], (float)(1 - (s->cpuIdle - prevIdle) / (s->cpuTotal - prevTotal)));
        prevIdle = s->cpuIdle; prevTotal = s->cpuTotal;
    }
    if (s->processes) swprintf(o->d[D_CPU].extra, 48, tr(T_PROCESSES), s->processes, s->threads);

    const int m = s->nCores;
    if (!m) return;
    if (m == nPrev) {
        int max = 0;
        for (int c = 0; c < m; c++) {
            const double t = s->coreTotal[c] - total[c];
            o->cores[c] = t > 0 ? clampf((float)(1 - (s->coreIdle[c] - idle[c]) / t), 0, 1) : 0;
            if (o->cores[c] > o->cores[max]) max = c;
        }
        o->nCores = m;
        setPercent(&o->d[D_CORES], o->cores[max]);
        swprintf(o->d[D_CORES].text, 32, L"%d", m);
        swprintf(o->d[D_CORES].compact, 12, L"%d", m);
        swprintf(o->d[D_CORES].extra, 48, tr(T_BUSIEST), (int)(o->cores[max] * 100 + 0.5f));
    }
    memcpy(idle, s->coreIdle, sizeof idle);
    memcpy(total, s->coreTotal, sizeof total);
    nPrev = m;
}

static void usedOf(Reading *d, double used, double total) {
    wchar_t a[24], b[24];
    formatSize(a, 24, used);
    formatSize(b, 24, total);
    wchar_t *ua = wcschr(a, L' '), *ub = wcschr(b, L' ');
    if (ua && ub && !wcscmp(ua, ub)) *ua = 0;  /* "11.4 / 16 GB" */
    swprintf(d->extra, 48, L"%ls / %ls", a, b);
}

static void showMemory(Reading *d, double used, double total) {
    if (total <= 0) return;
    setPercent(d, (float)(used / total));
    usedOf(d, used, total);
}

/* --------------------------------- GPU --------------------------------- */

static void showGpu(SysData *o, const Sensors *s) {
    Reading *g = &o->d[D_GPU], *t = &o->d[D_GPUTEMP];
    if (s->gpu >= 0) { setPercent(g, s->gpu); wcscpy(g->extra, s->gpuName); }
    showMemory(&o->d[D_VRAM], s->vramUsed, s->vramTotal);
    if (s->gpuTemp > 0) {
        setDegrees(t, s->gpuTemp);
        if (s->gpu >= 0) swprintf(g->text + wcslen(g->text), 12, L"  %ls", t->text);
    } else if (t->available) {          /* on laptops, the GPU powers down when idle */
        wcscpy(t->text, tr(T_ASLEEP));
        wcscpy(t->compact, L"-");
        t->value = 0;
        record(t, 20);
    }
    if (s->sensor > 0) setDegrees(&o->d[D_SENSOR], s->sensor);
}

/* --------------------------------- Network --------------------------------- */

static void showNetwork(SysData *o, const Sensors *s, double sec) {
    static double prevIn, prevOut;
    static unsigned prevId;
    Reading *b = &o->d[D_DOWNLOAD], *u = &o->d[D_UPLOAD], *p = &o->d[D_PING];
    if (s->online) {
        if (prevId == s->netId && s->netIn >= prevIn && s->netOut >= prevOut && sec > 0) {
            setSpeed(b, (s->netIn - prevIn) / sec);
            setSpeed(u, (s->netOut - prevOut) / sec);
        }
        prevId = s->netId; prevIn = s->netIn; prevOut = s->netOut;
        const wchar_t *type = s->link == LINK_WIFI ? L"WIFI" : s->link == LINK_WIRED ? tr(T_WIRED) : tr(T_CONNECTED);
        if (p->available && p->value >= 0) swprintf(b->extra, 48, L"%ls  PING %ls", type, p->text);
        else wcscpy(b->extra, type);
        wchar_t t[24];
        formatSize(t, 24, s->netIn);
        swprintf(u->extra, 48, tr(T_RECEIVED), t);
    } else {                            /* offline: say so instead of hiding it */
        prevId = 0;
        setSpeed(b, 0); setSpeed(u, 0);
        wcscpy(b->text, tr(T_OFFLINE));
        b->extra[0] = u->extra[0] = 0;
    }
}

static void showPing(Reading *p, double sec, const wchar_t *target) {
    static double wait;
    static wchar_t prevTarget[MAX_LIST + 1];
    static const wchar_t *prevText;
    if (wcscmp(prevTarget, target) || prevText != tr(T_NOREPLY)) {     /* new address or language: ask again now */
        prevText = tr(T_NOREPLY);
        wcscpy(prevTarget, target);
        wait = 0;
        memset(p, 0, sizeof *p);
    }
    if (!*target || (wait -= sec) > 0) return;
    wait = 5;
    const int ms = ping(target);
    if (ms == PING_SKIPPED) return;
    if (ms >= 0) {
        p->value = clampf(ms / 150.0f, 0, 1);
        swprintf(p->text, 32, L"%d ms", ms);
        swprintf(p->compact, 12, L"%d", ms);
        record(p, (float)ms);
    } else {
        p->value = -1;
        wcscpy(p->text, tr(T_NOREPLY));
        wcscpy(p->compact, L"-");
    }
    p->available = 1;
    swprintf(p->extra, 48, tr(T_MSTO), target);
}

/* ---------------------------- Disk, battery, uptime ---------------------------- */

static void showRest(SysData *o, const Sensors *s) {
    wchar_t t[24];
    if (s->diskTotal > 0) {
        Reading *d = &o->d[D_DISK];
        setPercent(d, (float)(1 - s->diskFree / s->diskTotal));
        formatSize(t, 24, s->diskFree);
        swprintf(d->extra, 48, tr(T_FREE), t);
    }
    Reading *d = &o->d[D_BATTERY];
    if (s->battery >= 0) {
        setPercent(d, s->battery);
        o->onPower = s->onPower;
        if (o->onPower) wcscpy(d->extra, s->charging ? tr(T_CHARGING) : tr(T_PLUGGED));
        else if (s->batteryMinutes >= 0) swprintf(d->extra, 48, tr(T_HOURMIN), (unsigned)s->batteryMinutes / 60, (unsigned)s->batteryMinutes % 60);
        else wcscpy(d->extra, tr(T_UNPLUGGED));
    }
    const unsigned m = (unsigned)(s->uptime / 60);
    d = &o->d[D_UPTIME];
    d->available = 1;
    d->value = -1;
    if (m >= 1440) swprintf(d->text, 32, tr(T_DAYHOUR), m / 1440, m / 60 % 24);
    else swprintf(d->text, 32, tr(T_HOURMIN), m / 60, m % 60);
    swprintf(d->compact, 12, L"%u", m / 60);
    wcscpy(d->extra, tr(T_HOURSON));
}

/* Believable data to try the layouts without having the hardware */
static void makeUp(SysData *o) {
    static float f;
    static const float base[N_ITEMS] = {.38f, .5f, .71f, .55f, .62f, 66, 52, 3.2e7f, 2.4e6f, 13, .69f, .82f, 0};
    f += 0.13f;
    for (int i = 0; i < N_ITEMS; i++) {
        Reading *d = &o->d[i];
        float v = base[i] * (1 + 0.35f * sinf(f + i * 1.7f) + randf(-.15f, .15f));
        if (i == D_GPUTEMP || i == D_SENSOR) setDegrees(d, base[i] + 5 * sinf(f * .4f + i) + randf(-1, 1));
        else if (i == D_DOWNLOAD || i == D_UPLOAD) setSpeed(d, v * (randf(0, 1) < .1f ? 2.2f : 1));
        else if (i == D_PING) { d->available = 1; d->value = v / 150; swprintf(d->text, 32, L"%d ms", (int)v); swprintf(d->compact, 12, L"%d", (int)v); record(d, v); }
        else if (i != D_UPTIME) setPercent(d, i == D_RAM || i >= D_DISK ? base[i] : v);
    }
    o->nCores = 16;
    for (int i = 0; i < 16; i++) o->cores[i] = clampf(o->cores[i] * .6f + randf(0, .45f), 0, 1);
    wchar_t t[24], u[24];
    wcscpy(o->d[D_CORES].text, L"16");
    wcscpy(o->d[D_CORES].compact, L"16");
    swprintf(o->d[D_CORES].extra, 48, tr(T_BUSIEST), 74);
    swprintf(o->d[D_CPU].extra, 48, tr(T_PROCESSES), 212, 2840);
    wcscpy(o->d[D_GPU].extra, tr(T_SAMPLE));
    swprintf(o->d[D_GPU].text + wcslen(o->d[D_GPU].text), 12, L"  %ls", o->d[D_GPUTEMP].text);
    usedOf(&o->d[D_RAM], 11.4 * 1073741824, 16.0 * 1073741824);
    usedOf(&o->d[D_VRAM], 5.1 * 1073741824, 8.0 * 1073741824);
    wcscpy(o->d[D_DOWNLOAD].extra, L"WIFI  PING 12 ms");
    formatSize(t, 24, 12.4 * 1073741824);
    swprintf(o->d[D_UPLOAD].extra, 48, tr(T_RECEIVED), t);
    swprintf(o->d[D_PING].extra, 48, tr(T_MSTO), L"1.1.1.1");
    formatSize(u, 24, 312.0 * 1073741824);
    swprintf(o->d[D_DISK].extra, 48, tr(T_FREE), u);
    swprintf(o->d[D_BATTERY].extra, 48, tr(T_HOURMIN), 3, 10);
    o->d[D_UPTIME].available = 1;
    o->d[D_UPTIME].value = -1;
    swprintf(o->d[D_UPTIME].text, 32, tr(T_DAYHOUR), 3, 13);
    wcscpy(o->d[D_UPTIME].compact, L"85");
    wcscpy(o->d[D_UPTIME].extra, tr(T_HOURSON));
}

/* -------------------------------- Diagnostics -------------------------------- */

static atomic_int requested;

void reportLine(FILE *f, const wchar_t *format, ...) {
    wchar_t w[128];
    char u[384];
    va_list a;
    va_start(a, format);
    const int n = vswprintf(w, 128, format, a);
    va_end(a);
    if (n >= 0 && toUtf8(u, sizeof u, w)) fprintf(f, "%s\r\n", u);
}

static void writeDiagnostics(const SysData *o) {
    static const wchar_t *const N[N_ITEMS] = {L"cpu", L"cores", L"ram", L"gpu", L"vram", L"gputemp", L"sensor", L"download", L"upload", L"ping", L"disk", L"battery", L"uptime"};
    FILE *f = reportOpen();
    if (!f) return;
    fputs("\xEF\xBB\xBF", f);
    reportLine(f, L"ASCIIDESK DIAGNOSTICS%ls", demo ? L" (sample data)" : L"");
    reportLine(f, L"");
    sensorsReport(f);
    reportLine(f, L"");
    reportLine(f, L"Data:");
    for (int i = 0; i < N_ITEMS; i++) reportLine(f, L"  %-10ls %ls", N[i], o->d[i].available ? o->d[i].text : L"not provided by this computer");
    fclose(f);
    reportShow();
}

/* Written by the reading thread, which owns the data; sysUse must have been called before */
void sysDiagnostics(void) { requested = 1; threadWake(); }

/* ----------------------------------- Thread ----------------------------------- */

static void work(void) {
    static SysData o;                   /* working copy, published as a whole */
    static Sensors s;
    double prev = 0;
    if (!demo) sensorsStart();
    for (;;) {
        dataLock();
        const DataCfg c = cfg;
        dataUnlock();
        const double t = seconds(), sec = prev ? t - prev : 0;
        prev = t;
        if (demo) makeUp(&o);
        else {
            sensorsRead(&s, c.drive);
            showCpu(&o, &s);
            showMemory(&o.d[D_RAM], s.ramUsed, s.ramTotal);
            showGpu(&o, &s);
            showNetwork(&o, &s, sec);
            showPing(&o.d[D_PING], sec, c.ping);
            showRest(&o, &s);
        }
        for (int i = 0; i < N_ITEMS; i++) {
            Reading *d = &o.d[i];
            float v = d->n ? d->history[d->n - 1] : 0;
            d->warning = d->available && d->n && (i == D_GPUTEMP || i == D_SENSOR ? v >= c.warnTemp : i == D_BATTERY ? v * 100 <= c.warnBattery && !o.onPower :
                       i == D_CPU || i == D_RAM || i == D_GPU || i == D_VRAM || i == D_DISK ? v * 100 >= c.warnUsage : 0);
        }
        if (o.d[D_GPUTEMP].warning) o.d[D_GPU].warning = 1;
        o.version++;
        dataLock();
        sysData = o;
        dataUnlock();

        if (o.version >= 3 && atomic_exchange(&requested, 0)) writeDiagnostics(&o);

        const double left = (requested ? 0.5 : c.every) - (seconds() - t);
        threadSleep(left > 0.001 ? left : 0.001);
        /* Nobody is watching (paused, covered desktop or another wallpaper): sleep until they return */
        if (!requested && milliseconds() - lastUse > 3000) { threadSleep(-1); prev = 0; }
    }
}

void sysUse(const DataCfg *c) {
    static int ready;
    lastUse = milliseconds();
    if (!ready) {
        cfg = *c;
        ready = 1;
        threadStart(work);
        return;
    }
    dataLock();
    cfg = *c;
    dataUnlock();
    threadWake();
}

int sysCopy(SysData *d) {
    int raised = 0;
    const unsigned t = milliseconds();
    if (t - lastUse > 2500) threadWake();
    lastUse = t;
    dataLock();
    if (sysData.version != d->version) { *d = sysData; raised = 1; }
    dataUnlock();
    return raised;
}
