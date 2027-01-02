/* Reads system data through the Windows API, with no drivers and no administrator rights.
 * CPU temperature is missing on purpose: Windows does not provide it, and reading it takes a driver. */
#define COBJMACROS
#define INITGUID
#include <winsock2.h>
#include "sysdata.h"
#include "version.h"
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <icmpapi.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>
#include <winternl.h>
#include <dxgi.h>
#include <shellapi.h>
#include <wctype.h>

static CRITICAL_SECTION lock;
static HANDLE thread, wake;
static SysData sysData;                 /* guarded by "lock" */
static DataCfg cfg;                     /* guarded by "lock" */
static volatile LONG lastUse, lastCovered;      /* when the data was last asked for, and last known to be covered */
static volatile LONG asleep;
static DWORD patience = 3000;           /* ms without either of them before the thread sleeps */

/* They need slow queries to Windows, or hardly change: while covered, they are read every SLOW_EVERY seconds */
#define SLOW_ITEMS (1u << D_GPU | 1u << D_VRAM | 1u << D_GPUTEMP | 1u << D_SENSOR | 1u << D_DISK)
#define SLOW_EVERY 5

#define HAS(items, i) ((items) >> (i) & 1)

/* ------------------------------ Helpers ------------------------------ */

/* A value takes one column of the graph, plus those of the readings that were skipped: the time scale stays the same */
static void record(Reading *d, float v) {
    d->fresh = 1;
    for (int i = d->owed < HISTORY ? d->owed : HISTORY - 1; i >= 0; i--) {
        d->total++;
        if (d->n < HISTORY) d->history[d->n++] = v;
        else { memmove(d->history, d->history + 1, sizeof(float) * (HISTORY - 1)); d->history[HISTORY - 1] = v; }
    }
    d->owed = 0;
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

typedef struct { LARGE_INTEGER idle, kernel, user, dpc, interrupt; ULONG n; } CoreTimes;
typedef NTSTATUS(NTAPI *NtQueryFn)(int, PVOID, ULONG, PULONG);

static double toNumber(FILETIME f) { return (double)(((uint64_t)f.dwHighDateTime << 32) | f.dwLowDateTime); }

static void readCpu(SysData *o, unsigned items, int details) {
    static double prevIdle, prevTotal;
    static CoreTimes prev[MAX_CORES], now[MAX_CORES];
    static NtQueryFn queryFn;
    static int nPrev;
    FILETIME i, k, u;
    if (HAS(items, D_CPU) && GetSystemTimes(&i, &k, &u)) {   /* kernel time already includes idle time */
        double idleNow = toNumber(i), t = toNumber(k) + toNumber(u);
        if (prevTotal && t > prevTotal) setPercent(&o->d[D_CPU], (float)(1 - (idleNow - prevIdle) / (t - prevTotal)));
        prevIdle = idleNow; prevTotal = t;
    }
    PERFORMANCE_INFORMATION p = {0};
    p.cb = sizeof p;
    if (details && HAS(items, D_CPU) && K32GetPerformanceInfo(&p, sizeof p)) swprintf(o->d[D_CPU].extra, 48, tr(T_PROCESSES), (unsigned)p.ProcessCount, (unsigned)p.ThreadCount);

    if (!HAS(items, D_CORES)) return;
    if (!queryFn) queryFn = (NtQueryFn)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation");
    ULONG n = 0;
    if (queryFn && queryFn(8, now, sizeof now, &n) >= 0) {  /* 8: per-core times */
        int m = (int)(n / sizeof *now), max = 0;
        if (m > MAX_CORES) m = MAX_CORES;
        if (m == nPrev && m) {
            for (int c = 0; c < m; c++) {
                double t = (double)(now[c].kernel.QuadPart + now[c].user.QuadPart - prev[c].kernel.QuadPart - prev[c].user.QuadPart);
                o->cores[c] = t > 0 ? clampf((float)(1 - (now[c].idle.QuadPart - prev[c].idle.QuadPart) / t), 0, 1) : 0;
                if (o->cores[c] > o->cores[max]) max = c;
            }
            o->nCores = m;
            setPercent(&o->d[D_CORES], o->cores[max]);
            swprintf(o->d[D_CORES].text, 32, L"%d", m);
            swprintf(o->d[D_CORES].compact, 12, L"%d", m);
            swprintf(o->d[D_CORES].extra, 48, tr(T_BUSIEST), (int)(o->cores[max] * 100 + 0.5f));
        }
        memcpy(prev, now, sizeof prev);
        nPrev = m;
    }
}

static void usedOf(Reading *d, double used, double total) {
    wchar_t a[24], b[24];
    formatSize(a, 24, used);
    formatSize(b, 24, total);
    wchar_t *ua = wcschr(a, L' '), *ub = wcschr(b, L' ');
    if (ua && ub && !wcscmp(ua, ub)) *ua = 0;  /* "11.4 / 16 GB" */
    swprintf(d->extra, 48, L"%ls / %ls", a, b);
}

static void readMemory(SysData *o) {
    MEMORYSTATUSEX m = {0};
    m.dwLength = sizeof m;
    if (!GlobalMemoryStatusEx(&m) || !m.ullTotalPhys) return;
    double t = (double)m.ullTotalPhys, u = t - (double)m.ullAvailPhys;
    setPercent(&o->d[D_RAM], (float)(u / t));
    usedOf(&o->d[D_RAM], u, t);
}

/* --------------------------------- GPU --------------------------------- */

/* Minimal copies from d3dkmthk.h: this is what Windows itself uses for GPU temperature */
typedef struct { LUID luid; UINT adapter; } OpenByLuid;
typedef struct { UINT adapter; int type; void *sysData; UINT size; } AdapterQuery;
typedef struct {
    UINT32 physical;
    ULONGLONG frequency, maxFrequency, maxFrequencyOC, memBandwidth, pcieBandwidth;
    ULONG rpm, power, temperature;      /* temperature in tenths of a degree */
    UCHAR state;
} AdapterPerf;
typedef LONG(WINAPI *KmtCall)(void *);

#define MAX_GPUS 8
static struct { LUID luid; wchar_t name[64]; double memory; UINT adapter; LONG error; float temp; } gpus[MAX_GPUS];
static int nGpus, gpuMain;
static KmtCall kmtQuery;
static int nvStatus = -1000, nvFound; /* NVIDIA return code; -1000: its library is not installed */
static float nvDegrees;
static double gpuMemory;
static int gpuDedicated, hasGpu;        /* dedicated memory, or shared with the system */
static wchar_t gpuName[48];

/* The main GPU is the one with the most dedicated memory */
static void findGpus(void) {
    typedef HRESULT(WINAPI * CreateFn)(REFIID, void **);
    HMODULE m = LoadLibraryExW(L"dxgi.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    CreateFn create = m ? (CreateFn)(void *)GetProcAddress(m, "CreateDXGIFactory1") : NULL;
    IDXGIFactory1 *f = NULL;
    IDXGIAdapter1 *a = NULL;
    double best = -1;
    if (!create || FAILED(create(&IID_IDXGIFactory1, (void **)&f)) || !f) return;
    for (UINT i = 0; IDXGIFactory1_EnumAdapters1(f, i, &a) == S_OK; i++) {
        DXGI_ADAPTER_DESC1 d = {0};
        if (IDXGIAdapter1_GetDesc1(a, &d) == S_OK && !(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && nGpus < MAX_GPUS) {
            gpus[nGpus].luid = d.AdapterLuid;
            gpus[nGpus].memory = (double)d.DedicatedVideoMemory;
            swprintf(gpus[nGpus++].name, 64, L"%.60ls", d.Description);
        }
        if (nGpus && !memcmp(&gpus[nGpus - 1].luid, &d.AdapterLuid, sizeof(LUID)) && (double)d.DedicatedVideoMemory > best) {
            gpuMain = nGpus - 1;
            best = (double)d.DedicatedVideoMemory;
            gpuDedicated = best >= 1e9;
            gpuMemory = gpuDedicated ? best : (double)d.SharedSystemMemory;
            hasGpu = 1;
            swprintf(gpuName, 48, L"%.40ls", d.Description);
            CharUpperW(gpuName);
        }
        IDXGIAdapter1_Release(a);
    }
    IDXGIFactory1_Release(f);
    FreeLibrary(m);                     /* only needed for this */
}

/* What Windows knows about a GPU; -1 if it does not report a temperature */
static float degreesOf(int i) {
    AdapterPerf r = {0};
    AdapterQuery p = {gpus[i].adapter, 62, &r, sizeof r};  /* 62: KMTQAITYPE_ADAPTERPERFDATA */
    if (!gpus[i].adapter) return -1;
    gpus[i].error = kmtQuery(&p);
    gpus[i].temp = gpus[i].error >= 0 ? r.temperature / 10.0f : 0;
    return gpus[i].temp > 5 && gpus[i].temp < 130 ? gpus[i].temp : -1;
}

/* The main GPU first, then the NVIDIA library and, failing that, any other GPU in the PC */
static float gpuTemperature(void) {
    static int tried;
    static int (*nvInit)(void), (*nvCount)(unsigned *), (*nvGpu)(unsigned, void **), (*nvTemp)(void *, int, unsigned *);
    float t;
    if (!tried) {
        tried = 1;
        HMODULE g = LoadLibraryExW(L"gdi32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        KmtCall openFn = g ? (KmtCall)(void *)GetProcAddress(g, "D3DKMTOpenAdapterFromLuid") : NULL;
        kmtQuery = g ? (KmtCall)(void *)GetProcAddress(g, "D3DKMTQueryAdapterInfo") : NULL;
        for (int i = 0; openFn && kmtQuery && i < nGpus; i++) {
            OpenByLuid a = {gpus[i].luid, 0};
            gpus[i].error = openFn(&a);
            if (gpus[i].error >= 0) gpus[i].adapter = a.adapter;
        }
        HMODULE m = LoadLibraryExW(L"nvml.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!m) {                       /* old drivers leave it here */
            wchar_t r[MAX_PATH + 48];
            DWORD n = GetEnvironmentVariableW(L"ProgramW6432", r, MAX_PATH);
            if (n && n < MAX_PATH) { wcscat(r, L"\\NVIDIA Corporation\\NVSMI\\nvml.dll"); m = LoadLibraryExW(r, NULL, 0); }
        }
        if (m) {
            nvInit = (int (*)(void))(void *)GetProcAddress(m, "nvmlInit_v2");
            nvCount = (int (*)(unsigned *))(void *)GetProcAddress(m, "nvmlDeviceGetCount_v2");
            nvGpu = (int (*)(unsigned, void **))(void *)GetProcAddress(m, "nvmlDeviceGetHandleByIndex_v2");
            nvTemp = (int (*)(void *, int, unsigned *))(void *)GetProcAddress(m, "nvmlDeviceGetTemperature");
            nvStatus = nvInit && nvCount && nvGpu && nvTemp ? nvInit() : -999;
            unsigned n = 0;
            if (!nvStatus && !(nvStatus = nvCount(&n))) nvFound = (int)n;
        }
    }
    if (nGpus && (t = degreesOf(gpuMain)) > 0) return t;
    nvDegrees = 0;
    for (int i = 0; i < nvFound; i++) {
        void *d = NULL;
        unsigned v = 0;
        if (!(nvStatus = nvGpu((unsigned)i, &d)) && !(nvStatus = nvTemp(d, 0, &v)) && v > nvDegrees) nvDegrees = (float)v;
    }
    if (nvDegrees > 0) return nvDegrees;
    for (int i = 0; i < nGpus; i++) if (i != gpuMain && (t = degreesOf(i)) > 0) return t;
    return -1;
}

static PDH_HQUERY query;
static PDH_HCOUNTER cEngines, cMemory, cThermal;

static PDH_FMT_COUNTERVALUE_ITEM_W *counterArray(PDH_HCOUNTER c, DWORD *n) {
    DWORD b = 0;
    *n = 0;
    if (!c || PdhGetFormattedCounterArrayW(c, PDH_FMT_DOUBLE, &b, n, NULL) != (PDH_STATUS)PDH_MORE_DATA) return NULL;
    PDH_FMT_COUNTERVALUE_ITEM_W *l = malloc(b);
    if (l && PdhGetFormattedCounterArrayW(c, PDH_FMT_DOUBLE, &b, n, l) != ERROR_SUCCESS) { free(l); l = NULL; }
    if (!l) *n = 0;
    return l;
}

/* Asks Windows only for the counters in use: the one for GPU engines has an entry per process and engine */
static void useCounter(PDH_HCOUNTER *c, int *retry, int needed, const wchar_t *path) {
    if (!needed) {
        if (*c) PdhRemoveCounter(*c);
        *c = NULL;
        *retry = 0;
    } else if (!*c && --*retry < 0) {   /* a PC may not have it: try again only once in a while */
        *retry = 60;
        if (PdhAddEnglishCounterW(query, path, 0, c) != ERROR_SUCCESS) *c = NULL;
    }
}

static void readCounters(unsigned items) {
    static int searched, retry[3];
    if (!searched && (items & (1u << D_GPU | 1u << D_VRAM | 1u << D_GPUTEMP))) { searched = 1; findGpus(); }
    if (!query && PdhOpenQueryW(NULL, 0, &query) != ERROR_SUCCESS) { query = NULL; return; }
    useCounter(&cEngines, &retry[0], HAS(items, D_GPU), L"\\GPU Engine(*)\\Utilization Percentage");
    useCounter(&cMemory, &retry[1], HAS(items, D_VRAM), gpuDedicated ? L"\\GPU Adapter Memory(*)\\Dedicated Usage" : L"\\GPU Adapter Memory(*)\\Shared Usage");
    useCounter(&cThermal, &retry[2], HAS(items, D_SENSOR), L"\\Thermal Zone Information(*)\\Temperature");
    if (cEngines || cMemory || cThermal) PdhCollectQueryData(query);
}

/* Windows may list the same GPU several times, for example with virtual displays: any of them counts as the main one.
 * Returns its position in the list, or -1 if the counter belongs to another GPU */
static int mainGpu(const wchar_t *luid) {
    for (int i = 0; i < nGpus; i++) {
        wchar_t self[48];
        swprintf(self, 48, L"luid_0x%08X_0x%08X", (unsigned)gpus[i].luid.HighPart, (unsigned)gpus[i].luid.LowPart);
        if (!_wcsnicmp(luid, self, wcslen(self))) return wcscmp(gpus[i].name, gpus[gpuMain].name) ? -1 : i;
    }
    return -1;
}

static void readGpu(SysData *o, unsigned items) {
    DWORD n;
    PDH_FMT_COUNTERVALUE_ITEM_W *l;
    Reading *g = &o->d[D_GPU];
    /* Like Task Manager: add up what each process uses of each engine, and the busiest engine wins */
    if ((l = counterArray(cEngines, &n))) {
        static struct { wchar_t engine[96]; double sum; } m[256];
        int nm = 0;
        double max = 0;
        for (DWORD i = 0; i < n; i++) {
            const wchar_t *id = wcsstr(l[i].szName, L"luid_");  /* pid_1234_luid_..._eng_0_engtype_3D */
            if (!id || l[i].FmtValue.CStatus > PDH_CSTATUS_NEW_DATA || (hasGpu && mainGpu(id) < 0)) continue;
            int j = 0;
            while (j < nm && wcsncmp(m[j].engine, id, 95)) j++;
            if (j == nm) { if (nm == 256) continue; wcsncpy(m[nm].engine, id, 95); m[nm].engine[95] = 0; m[nm++].sum = 0; }
            m[j].sum += l[i].FmtValue.doubleValue;
            if (m[j].sum > max) max = m[j].sum;
        }
        free(l);
        if (nm || g->available) { setPercent(g, (float)(max / 100)); wcscpy(g->extra, gpuName); }
    }
    if (hasGpu && gpuMemory > 0 && (l = counterArray(cMemory, &n))) {
        double used[MAX_GPUS] = {0}, u = 0;
        for (DWORD i = 0; i < n; i++) {
            const int k = mainGpu(l[i].szName);
            if (k >= 0 && (used[k] += l[i].FmtValue.doubleValue) > u) u = used[k];
        }
        free(l);
        setPercent(&o->d[D_VRAM], (float)(u / gpuMemory));
        usedOf(&o->d[D_VRAM], u, gpuMemory);
    }
    float t = HAS(items, D_GPUTEMP) ? gpuTemperature() : -1;
    if (HAS(items, D_GPUTEMP) && t <= 0 && o->d[D_GPUTEMP].available) {  /* on laptops, the GPU powers down when idle */
        wcscpy(o->d[D_GPUTEMP].text, tr(T_ASLEEP));
        wcscpy(o->d[D_GPUTEMP].compact, L"-");
        o->d[D_GPUTEMP].value = 0;
        record(&o->d[D_GPUTEMP], 20);
    }
    if (t > 0) { setDegrees(&o->d[D_GPUTEMP], t); if (g->fresh) swprintf(g->text + wcslen(g->text), 12, L"  %ls", o->d[D_GPUTEMP].text); }

    /* General thermal sensor: many PCs lack one or report a fixed value */
    if ((l = counterArray(cThermal, &n))) {
        double max = 0;
        for (DWORD i = 0; i < n; i++) if (l[i].FmtValue.doubleValue > max) max = l[i].FmtValue.doubleValue;
        free(l);
        if (max > 283 && max < 393) setDegrees(&o->d[D_SENSOR], (float)(max - 273.15));
    }
}

/* --------------------------------- Network --------------------------------- */

/* The ping runs in the background: a slow answer must not delay the other readings */
static HANDLE pong;                     /* set when the answer, or the lack of it, is ready */
static int pinging;
static char pingReply[sizeof(ICMP_ECHO_REPLY) + 128];
static wchar_t pingTarget[MAX_LIST + 1];

static void startPing(const wchar_t *target) {
    static HANDLE icmp = INVALID_HANDLE_VALUE;
    static char hello[8] = "asciidsk";
    unsigned n[4];
    if (pinging || swscanf(target, L"%u.%u.%u.%u", &n[0], &n[1], &n[2], &n[3]) != 4) return;
    if (icmp == INVALID_HANDLE_VALUE) icmp = IcmpCreateFile();
    if (!pong) pong = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (icmp == INVALID_HANDLE_VALUE || !pong) return;
    memset(pingReply, 0, sizeof pingReply);
    wcscpy(pingTarget, target);
    pinging = 1;
    if (!IcmpSendEcho2(icmp, pong, NULL, NULL, n[0] | n[1] << 8 | n[2] << 16 | n[3] << 24, hello, sizeof hello, NULL, pingReply, sizeof pingReply, 900)
        && GetLastError() != ERROR_IO_PENDING) SetEvent(pong);      /* it failed at once: counts as no reply */
}

static void finishPing(SysData *o, const wchar_t *target) {
    Reading *p = &o->d[D_PING];
    const ICMP_ECHO_REPLY *a = (const ICMP_ECHO_REPLY *)pingReply;
    pinging = 0;
    if (wcscmp(target, pingTarget)) return;     /* the address has changed in the meantime */
    if (IcmpParseReplies(pingReply, sizeof pingReply) && a->Status == 0) {
        const float ms = (float)a->RoundTripTime;
        p->value = clampf(ms / 150, 0, 1);
        swprintf(p->text, 32, L"%d ms", (int)ms);
        swprintf(p->compact, 12, L"%d", (int)ms);
        record(p, ms);
    } else {
        p->value = -1;
        wcscpy(p->text, tr(T_NOREPLY));
        wcscpy(p->compact, L"-");
        record(p, -1);
    }
    p->available = 1;
    swprintf(p->extra, 48, tr(T_MSTO), target);
}

static void readNetwork(SysData *o, unsigned items, double sec, const wchar_t *target) {
    static ULONG64 prevIn, prevOut;
    static DWORD prevIf;
    static double wait;
    static wchar_t prevTarget[MAX_LIST + 1];
    MIB_IF_ROW2 f = {0};
    DWORD i = 0;
    Reading *b = &o->d[D_DOWNLOAD], *s = &o->d[D_UPLOAD], *p = &o->d[D_PING];
    if (!(items & (1u << D_DOWNLOAD | 1u << D_UPLOAD))) prevIf = 0;        /* starts over when it is needed again */
    else if (GetBestInterface(0x08080808, &i) == NO_ERROR && (f.InterfaceIndex = i, GetIfEntry2(&f) == NO_ERROR)) {  /* the one that reaches the internet */
        if (prevIf == i && f.InOctets >= prevIn && f.OutOctets >= prevOut && sec > 0) {
            setSpeed(b, (double)(f.InOctets - prevIn) / sec);
            setSpeed(s, (double)(f.OutOctets - prevOut) / sec);
        }
        prevIf = i; prevIn = f.InOctets; prevOut = f.OutOctets;
        const wchar_t *type = f.Type == IF_TYPE_IEEE80211 ? L"WIFI" : f.Type == IF_TYPE_ETHERNET_CSMACD ? tr(T_WIRED) : tr(T_CONNECTED);
        if (p->available && p->value >= 0) swprintf(b->extra, 48, L"%ls  PING %ls", type, p->text);
        else wcscpy(b->extra, type);
        wchar_t t[24];
        formatSize(t, 24, (double)f.InOctets);
        swprintf(s->extra, 48, tr(T_RECEIVED), t);
    } else {                            /* offline: say so instead of hiding it */
        prevIf = 0;
        setSpeed(b, 0); setSpeed(s, 0);
        wcscpy(b->text, tr(T_OFFLINE));
        b->extra[0] = s->extra[0] = 0;
    }
    static const wchar_t *prevText;
    if (wcscmp(prevTarget, target) || prevText != tr(T_NOREPLY)) {     /* new address or language: ask again now */
        prevText = tr(T_NOREPLY);
        wcscpy(prevTarget, target);
        wait = 0;
        memset(p, 0, sizeof *p);
    }
    if (!HAS(items, D_PING)) prevTarget[0] = 0;     /* asks at once when it is needed again */
    if (!HAS(items, D_PING) || !*target || (wait -= sec) > 0) return;
    wait = 5;
    startPing(target);
}

/* ---------------------------- Disk, battery, uptime ---------------------------- */

static void readRest(SysData *o, unsigned items, const wchar_t *drive) {
    wchar_t r[] = L"C:\\", t[24];
    ULARGE_INTEGER freeSpace, total;
    if (iswalpha(drive[0])) r[0] = (wchar_t)towupper(drive[0]);
    if (HAS(items, D_DISK) && GetDiskFreeSpaceExW(r, NULL, &total, &freeSpace) && total.QuadPart) {
        Reading *d = &o->d[D_DISK];
        setPercent(d, (float)(1 - (double)freeSpace.QuadPart / (double)total.QuadPart));
        formatSize(t, 24, (double)freeSpace.QuadPart);
        swprintf(d->extra, 48, tr(T_FREE), t);
    }
    SYSTEM_POWER_STATUS b;
    Reading *d = &o->d[D_BATTERY];
    if (HAS(items, D_BATTERY) && GetSystemPowerStatus(&b) && !(b.BatteryFlag & 128) && b.BatteryLifePercent <= 100) {
        setPercent(d, b.BatteryLifePercent / 100.0f);
        o->onPower = b.ACLineStatus == 1;
        if (o->onPower) wcscpy(d->extra, b.BatteryLifePercent >= 100 ? tr(T_PLUGGED) : tr(T_CHARGING));
        else if (b.BatteryLifeTime != (DWORD)-1) swprintf(d->extra, 48, tr(T_HOURMIN), (unsigned)(b.BatteryLifeTime / 3600), (unsigned)(b.BatteryLifeTime / 60 % 60));
        else wcscpy(d->extra, tr(T_UNPLUGGED));
    }
    unsigned m = (unsigned)(GetTickCount64() / 60000);
    d = &o->d[D_UPTIME];
    d->available = d->fresh = 1;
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

static wchar_t settingsText[2048];       /* guarded by "lock" */
static volatile LONG requested;         /* readings of everything left to do before writing it */

static void writeDiagnostics(const SysData *o) {
    static const wchar_t *const N[N_ITEMS] = {L"cpu", L"cores", L"ram", L"gpu", L"vram", L"gputemp", L"sensor", L"download", L"upload", L"ping", L"disk", L"battery", L"uptime"};
    wchar_t path[MAX_PATH + 32];
    DWORD n = GetTempPathW(MAX_PATH, path);
    if (!n || n > MAX_PATH) return;
    wcscat(path, L"asciidesk-diagnostics.txt");
    FILE *f = _wfopen(path, L"wb");
    if (!f) return;
    char u[256];
#define LINE(...) do { wchar_t w_[128]; if (swprintf(w_, 128, __VA_ARGS__) >= 0 && WideCharToMultiByte(CP_UTF8, 0, w_, -1, u, sizeof u, NULL, NULL)) fprintf(f, "%s\r\n", u); } while (0)
    fputs("\xEF\xBB\xBF", f);
    LINE(L"ASCIIDESK %hs DIAGNOSTICS%ls", VERSION, demo ? L" (sample data)" : L"");
    LINE(L"");
    LINE(L"GPUs found: %d", nGpus);
    for (int i = 0; i < nGpus; i++) {
        LINE(L"  %d. %ls%ls", i + 1, gpus[i].name, i == gpuMain ? L"  <- main" : L"");
        LINE(L"     dedicated memory: %.1f GB", gpus[i].memory / 1073741824.0);
        LINE(L"     Windows: code 0x%08X, temperature %.1f", (unsigned)gpus[i].error, gpus[i].temp);
    }
    if (nvStatus == -1000) LINE(L"NVIDIA library: not installed");
    else LINE(L"NVIDIA library: code %d, GPUs %d, temperature %.0f", nvStatus, nvFound, nvDegrees);
    LINE(L"");
    LINE(L"asciidesk.ini:");
    char settings[sizeof settingsText * 2];
    EnterCriticalSection(&lock);
    WideCharToMultiByte(CP_UTF8, 0, settingsText, -1, settings, sizeof settings, NULL, NULL);
    LeaveCriticalSection(&lock);
    fprintf(f, "%s\r\n", settings);
    LINE(L"Data:");
    for (int i = 0; i < N_ITEMS; i++) LINE(L"  %-10ls %ls", N[i], o->d[i].available ? o->d[i].text : L"not provided by this PC");
#undef LINE
    fclose(f);
    ShellExecuteW(NULL, L"open", L"notepad.exe", path, NULL, SW_SHOWNORMAL);
}

/* Written by the reading thread, which owns the data; sysUse must have been called before */
void sysDiagnostics(const wchar_t *settings) {
    EnterCriticalSection(&lock);
    swprintf(settingsText, 2048, L"%.2000ls", settings);
    LeaveCriticalSection(&lock);
    InterlockedExchange(&requested, 3);
    SetEvent(wake);
}

/* ----------------------------------- Thread ----------------------------------- */

/* A sensor that stops answering must not leave its last value on screen as if it were current */
static void dropStale(SysData *o, unsigned items) {
    for (int i = 0; i < N_ITEMS; i++) {
        Reading *d = &o->d[i];
        if (i == D_PING || !HAS(items, i) || !d->available) continue;     /* the ping has its own rhythm */
        if (d->fresh) { d->missed = 0; continue; }
        if (++d->missed < 3 && !d->owed) continue;
        wcscpy(d->text, L"--");
        wcscpy(d->compact, L"-");
        d->extra[0] = 0;
        d->value = 0;
        record(d, -1);
    }
}

/* Leaves a gap in the graphs: there is no data for the time that has passed */
static void leaveGap(SysData *o) {
    for (int i = 0; i < N_ITEMS; i++) if (o->d[i].n) { o->d[i].owed = 0; record(&o->d[i], -1); }
}

/* What to read this time. While covered, the slow items wait for their turn and owe a column to their graphs */
static unsigned itemsNow(SysData *o, unsigned items, int covered, float every) {
    static int waited;
    if (!covered || ++waited * every >= SLOW_EVERY) { waited = 0; return items; }
    for (int i = 0; i < N_ITEMS; i++) if (HAS(items & SLOW_ITEMS, i) && o->d[i].n) o->d[i].owed++;
    return items & ~SLOW_ITEMS;
}

enum { NOBODY, COVERED, WATCHED };
static int audience(int whenCovered) {
    const DWORD t = GetTickCount();
    return t - (DWORD)lastUse <= patience ? WATCHED : whenCovered && t - (DWORD)lastCovered <= patience ? COVERED : NOBODY;
}

static void publish(SysData *o) {
    o->version++;
    EnterCriticalSection(&lock);
    sysData = *o;
    LeaveCriticalSection(&lock);
}

static DWORD WINAPI worker(void *x) {
    static SysData o;                   /* working copy, published as a whole */
    ULONGLONG prev = 0;
    (void)x;
    for (;;) {
        DataCfg c;
        EnterCriticalSection(&lock);
        c = cfg;
        LeaveCriticalSection(&lock);
        ULONGLONG t = GetTickCount64();
        double sec = prev ? (t - prev) / 1000.0 : 0;
        /* The PC has been suspended in between */
        if (prev && sec > c.every + 10) { leaveGap(&o); sec = 0; }
        prev = t;
        /* Reads only what is on the wallpaper, plus what those items mention in their details */
        const LONG pending = requested;
        unsigned items = c.items;
        if (HAS(items, D_GPU)) items |= 1u << D_GPUTEMP;
        if (HAS(items, D_DOWNLOAD)) items |= 1u << D_PING;
        if (pending) items = ~0u;
        if (demo) makeUp(&o);
        else {
            for (int i = 0; i < N_ITEMS; i++) if (!HAS(items, i)) memset(&o.d[i], 0, sizeof o.d[i]);
            for (int i = 0; i < N_ITEMS; i++) o.d[i].fresh = 0;
            const int covered = !pending && audience(c.whenCovered) == COVERED;
            const unsigned now = itemsNow(&o, items, covered, c.every);
            if (now == items) { readCounters(items); readGpu(&o, items); }
            readCpu(&o, items, !covered);
            if (HAS(items, D_RAM)) readMemory(&o);
            readNetwork(&o, items, sec, c.ping);
            readRest(&o, now, c.drive);
            dropStale(&o, now);
        }
        for (int i = 0; i < N_ITEMS; i++) {
            Reading *d = &o.d[i];
            float v = d->n ? d->history[d->n - 1] : 0;
            d->warning = d->available && d->n && v >= 0 && (i == D_GPUTEMP || i == D_SENSOR ? v >= c.warnTemp : i == D_BATTERY ? v * 100 <= c.warnBattery && !o.onPower :
                       i == D_CPU || i == D_RAM || i == D_GPU || i == D_VRAM || i == D_DISK ? v * 100 >= c.warnUsage : 0);
        }
        if (o.d[D_GPUTEMP].warning) o.d[D_GPU].warning = 1;
        publish(&o);

        if (pending && !InterlockedDecrement(&requested)) writeDiagnostics(&o);

        const ULONGLONG next = t + (ULONGLONG)(requested ? 500 : c.every * 1000);
        for (;;) {                      /* until the next reading, only the answer to the ping matters */
            const HANDLE events[2] = {wake, pong};
            const ULONGLONG now = GetTickCount64();
            if (WaitForMultipleObjects(pong ? 2 : 1, events, FALSE, now < next ? (DWORD)(next - now) : 1) != WAIT_OBJECT_0 + 1) break;
            finishPing(&o, HAS(items, D_PING) ? c.ping : L"");
            publish(&o);
        }
        /* No use for the data (paused, locked or another wallpaper): sleep until there is */
        if (!requested && audience(c.whenCovered) == NOBODY) {
            InterlockedExchange(&asleep, 1);
            if (audience(c.whenCovered) != NOBODY && InterlockedExchange(&asleep, 0)) continue;     /* it was needed just now */
            WaitForSingleObject(wake, INFINITE);
            InterlockedExchange(&asleep, 0);
            prev = 0;
            leaveGap(&o);
        }
    }
    return 0;
}

void sysUse(const DataCfg *c) {
    static int ready;
    if (!ready) {
        ready = 1;
        InitializeCriticalSection(&lock);
        wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    }
    EnterCriticalSection(&lock);
    cfg = *c;
    LeaveCriticalSection(&lock);
    InterlockedExchange(&lastUse, (LONG)GetTickCount());
    if (!thread) thread = CreateThread(NULL, 0, worker, NULL, 0, NULL);
    else SetEvent(wake);
}

/* Wakes the thread only if it is asleep: an extra reading, too close to the last one, would show false peaks */
static void touch(volatile LONG *when) {
    InterlockedExchange(when, (LONG)GetTickCount());
    if (InterlockedExchange(&asleep, 0)) SetEvent(wake);
}

void sysCovered(void) { if (thread && cfg.whenCovered) touch(&lastCovered); }      /* cfg is only written by the thread that calls this */

int sysCopy(SysData *d) {
    int raised = 0;
    touch(&lastUse);
    EnterCriticalSection(&lock);
    if (sysData.version != d->version) { *d = sysData; raised = 1; }
    LeaveCriticalSection(&lock);
    return raised;
}
