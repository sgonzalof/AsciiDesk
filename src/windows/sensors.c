/* Reads the sensors through the Windows API, with no drivers and no administrator rights.
 * CPU temperature is missing on purpose: Windows does not provide it, and reading it takes a driver. */
#define COBJMACROS
#define INITGUID
#include <winsock2.h>
#include "win.h"
#include "sysdata.h"
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <icmpapi.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>
#include <winternl.h>
#include <dxgi.h>
#include <wctype.h>

/* ------------------------------ CPU and memory ------------------------------ */

typedef struct { LARGE_INTEGER idle, kernel, user, dpc, interrupt; ULONG n; } CoreTimes;
typedef NTSTATUS(NTAPI *NtQueryFn)(int, PVOID, ULONG, PULONG);

static double toNumber(FILETIME f) { return (double)(((uint64_t)f.dwHighDateTime << 32) | f.dwLowDateTime); }

static void readCpu(Sensors *s) {
    static CoreTimes now[MAX_CORES];
    static NtQueryFn queryFn;
    FILETIME i, k, u;
    if (GetSystemTimes(&i, &k, &u)) {   /* kernel time already includes idle time */
        s->cpuIdle = toNumber(i);
        s->cpuTotal = toNumber(k) + toNumber(u);
    }
    PERFORMANCE_INFORMATION p = {0};
    p.cb = sizeof p;
    if (K32GetPerformanceInfo(&p, sizeof p)) { s->processes = p.ProcessCount; s->threads = p.ThreadCount; }

    if (!queryFn) queryFn = (NtQueryFn)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation");
    ULONG n = 0;
    s->nCores = 0;
    if (!queryFn || queryFn(8, now, sizeof now, &n) < 0) return;  /* 8: per-core times */
    s->nCores = (int)(n / sizeof *now);
    if (s->nCores > MAX_CORES) s->nCores = MAX_CORES;
    for (int c = 0; c < s->nCores; c++) {
        s->coreIdle[c] = (double)now[c].idle.QuadPart;
        s->coreTotal[c] = (double)(now[c].kernel.QuadPart + now[c].user.QuadPart);
    }
}

static void readMemory(Sensors *s) {
    MEMORYSTATUSEX m = {0};
    m.dwLength = sizeof m;
    s->ramTotal = 0;
    if (!GlobalMemoryStatusEx(&m)) return;
    s->ramTotal = (double)m.ullTotalPhys;
    s->ramUsed = s->ramTotal - (double)m.ullAvailPhys;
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
static LUID gpuLuid;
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
            gpuLuid = d.AdapterLuid;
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

static void readGpu(Sensors *s) {
    static int seen;
    DWORD n;
    PDH_FMT_COUNTERVALUE_ITEM_W *l;
    s->gpu = -1;
    s->vramTotal = 0;
    /* Like Task Manager: add up what each process uses of each engine, and the busiest engine wins */
    if ((l = counterArray(cEngines, &n))) {
        static struct { wchar_t engine[96]; double sum; } m[256];
        int nm = 0;
        double max = 0;
        wchar_t self[48];
        swprintf(self, 48, L"luid_0x%08X_0x%08X", (unsigned)gpuLuid.HighPart, (unsigned)gpuLuid.LowPart);
        for (DWORD i = 0; i < n; i++) {
            const wchar_t *id = wcsstr(l[i].szName, L"luid_");  /* pid_1234_luid_..._eng_0_engtype_3D */
            if (!id || l[i].FmtValue.CStatus > PDH_CSTATUS_NEW_DATA || (hasGpu && _wcsnicmp(id, self, wcslen(self)))) continue;
            int j = 0;
            while (j < nm && wcsncmp(m[j].engine, id, 95)) j++;
            if (j == nm) { if (nm == 256) continue; wcsncpy(m[nm].engine, id, 95); m[nm].engine[95] = 0; m[nm++].sum = 0; }
            m[j].sum += l[i].FmtValue.doubleValue;
            if (m[j].sum > max) max = m[j].sum;
        }
        free(l);
        if (nm) seen = 1;
        if (seen) { s->gpu = (float)(max / 100); wcscpy(s->gpuName, gpuName); }
    }
    if (hasGpu && gpuMemory > 0 && (l = counterArray(cMemory, &n))) {
        wchar_t self[48];
        double u = 0;
        swprintf(self, 48, L"luid_0x%08X_0x%08X", (unsigned)gpuLuid.HighPart, (unsigned)gpuLuid.LowPart);
        for (DWORD i = 0; i < n; i++) if (!_wcsnicmp(l[i].szName, self, wcslen(self))) u += l[i].FmtValue.doubleValue;
        free(l);
        s->vramUsed = u;
        s->vramTotal = gpuMemory;
    }
    const float t = gpuTemperature();
    s->gpuTemp = t > 0 ? t : 0;

    /* General thermal sensor: many PCs lack one or report a fixed value */
    s->sensor = 0;
    if ((l = counterArray(cThermal, &n))) {
        double max = 0;
        for (DWORD i = 0; i < n; i++) if (l[i].FmtValue.doubleValue > max) max = l[i].FmtValue.doubleValue;
        free(l);
        if (max > 283 && max < 393) s->sensor = (float)(max - 273.15);
    }
}

/* --------------------------------- Network --------------------------------- */

static void readNetwork(Sensors *s) {
    MIB_IF_ROW2 f = {0};
    DWORD i = 0;
    s->online = GetBestInterface(0x08080808, &i) == NO_ERROR && (f.InterfaceIndex = i, GetIfEntry2(&f) == NO_ERROR);  /* the one that reaches the internet */
    if (!s->online) return;
    s->netId = i;
    s->netIn = (double)f.InOctets;
    s->netOut = (double)f.OutOctets;
    s->link = f.Type == IF_TYPE_IEEE80211 ? LINK_WIFI : f.Type == IF_TYPE_ETHERNET_CSMACD ? LINK_WIRED : LINK_OTHER;
}

int ping(const wchar_t *address) {
    static HANDLE icmp = INVALID_HANDLE_VALUE;
    unsigned n[4];
    char reply[sizeof(ICMP_ECHO_REPLY) + 40], hello[] = "asciidsk";
    if (icmp == INVALID_HANDLE_VALUE) icmp = IcmpCreateFile();
    if (icmp == INVALID_HANDLE_VALUE || swscanf(address, L"%u.%u.%u.%u", &n[0], &n[1], &n[2], &n[3]) != 4) return PING_SKIPPED;
    const IPAddr ip = n[0] | n[1] << 8 | n[2] << 16 | n[3] << 24;
    if (!IcmpSendEcho(icmp, ip, hello, sizeof hello - 1, NULL, reply, sizeof reply, 900) || ((ICMP_ECHO_REPLY *)reply)->Status) return PING_LOST;
    return (int)((ICMP_ECHO_REPLY *)reply)->RoundTripTime;
}

/* ---------------------------- Disk, battery, uptime ---------------------------- */

wchar_t driveLetter(const wchar_t *drive) { return (wchar_t)towupper(drive[0]); }

static void readRest(Sensors *s, const wchar_t *drive) {
    wchar_t r[] = L"C:\\";
    ULARGE_INTEGER freeSpace, total;
    if (iswalpha(drive[0])) r[0] = driveLetter(drive);
    s->diskTotal = 0;
    if (GetDiskFreeSpaceExW(r, NULL, &total, &freeSpace)) {
        s->diskFree = (double)freeSpace.QuadPart;
        s->diskTotal = (double)total.QuadPart;
    }
    SYSTEM_POWER_STATUS b;
    s->battery = -1;
    if (GetSystemPowerStatus(&b) && !(b.BatteryFlag & 128) && b.BatteryLifePercent <= 100) {
        s->battery = b.BatteryLifePercent / 100.0f;
        s->onPower = b.ACLineStatus == 1;
        s->charging = b.BatteryLifePercent < 100;
        s->batteryMinutes = b.BatteryLifeTime != (DWORD)-1 ? (int)(b.BatteryLifeTime / 60) : -1;
    }
    s->uptime = (double)GetTickCount64() / 1000;
}

/* -------------------------------------------------------------------------- */

void sensorsStart(void) {
    findGpus();
    if (PdhOpenQueryW(NULL, 0, &query) != ERROR_SUCCESS) return;
    PdhAddEnglishCounterW(query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &cEngines);
    PdhAddEnglishCounterW(query, gpuDedicated ? L"\\GPU Adapter Memory(*)\\Dedicated Usage" : L"\\GPU Adapter Memory(*)\\Shared Usage", 0, &cMemory);
    PdhAddEnglishCounterW(query, L"\\Thermal Zone Information(*)\\Temperature", 0, &cThermal);
}

void sensorsRead(Sensors *s, const wchar_t *drive) {
    if (query) PdhCollectQueryData(query);
    readCpu(s);
    readMemory(s);
    readGpu(s);
    readNetwork(s);
    readRest(s, drive);
}

void sensorsReport(FILE *f) {
    reportLine(f, L"GPUs found: %d", nGpus);
    for (int i = 0; i < nGpus; i++) {
        reportLine(f, L"  %d. %ls%ls", i + 1, gpus[i].name, i == gpuMain ? L"  <- main" : L"");
        reportLine(f, L"     dedicated memory: %.1f GB", gpus[i].memory / 1073741824.0);
        reportLine(f, L"     Windows: code 0x%08X, temperature %.1f", (unsigned)gpus[i].error, gpus[i].temp);
    }
    if (nvStatus == -1000) reportLine(f, L"NVIDIA library: not installed");
    else reportLine(f, L"NVIDIA library: code %d, GPUs %d, temperature %.0f", nvStatus, nvFound, nvDegrees);
}
