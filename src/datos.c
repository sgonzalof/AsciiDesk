/* Lectura de datos del PC con las API de Windows, sin controladores ni permisos de administrador.
 * La temperatura de la CPU no está: Windows no la ofrece, y leerla exige un controlador propio. */
#define COBJMACROS
#define INITGUID
#include <winsock2.h>
#include "datos.h"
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

static CRITICAL_SECTION llave;
static HANDLE hilo, despertar;
static Datos datos;                     /* protegido por "llave" */
static CfgDatos cfg;                    /* protegido por "llave" */
static volatile LONG ultimoUso;

/* ------------------------------ Utilidades ------------------------------ */

static void apuntar(Dato *d, float v) {
    if (d->n < HISTORIA) d->historia[d->n++] = v;
    else { memmove(d->historia, d->historia + 1, sizeof(float) * (HISTORIA - 1)); d->historia[HISTORIA - 1] = v; }
}

static void comas(wchar_t *t) { for (; *t; t++) if (*t == L'.') *t = L','; }

static void porciento(Dato *d, float v) {
    v = limitar(v, 0, 1);
    d->hay = 1;
    d->valor = v;
    swprintf(d->texto, 32, L"%d %%", (int)(v * 100 + 0.5f));
    swprintf(d->corto, 12, L"%d%%", (int)(v * 100 + 0.5f));
    apuntar(d, v);
}

static void grados(Dato *d, float t) {
    d->hay = 1;
    d->valor = limitar((t - 20) / 80, 0, 1);                        /* de 20 a 100 grados */
    swprintf(d->texto, 32, L"%d \u00B0C", (int)(t + 0.5f));
    swprintf(d->corto, 12, L"%d\u00B0", (int)(t + 0.5f));
    apuntar(d, t);
}

void datosTamano(wchar_t *t, int n, double b) {
    const wchar_t *u[] = {L"B", L"KB", L"MB", L"GB", L"TB"};
    int i = 0;
    while (b >= 1000 && i < 4) { b /= 1024; i++; }
    swprintf(t, n, b < 100 && i > 1 ? L"%.1f %ls" : L"%.0f %ls", b, u[i]);
    comas(t);
}

static void velocidad(Dato *d, double bs) {
    wchar_t t[24];
    d->hay = 1;
    d->valor = -1;
    datosTamano(t, 24, bs);
    swprintf(d->texto, 32, L"%ls/s", t);
    swprintf(d->corto, 12, L"%ls", t);
    if (wcschr(d->corto, L' ')) *wcschr(d->corto, L' ') = 0;
    apuntar(d, (float)bs);
}

/* ------------------------------ CPU y memoria ------------------------------ */

typedef struct { LARGE_INTEGER ocioso, nucleo, usuario, dpc, inter; ULONG n; } TiempoNucleo;
typedef NTSTATUS(NTAPI *PreguntarNt)(int, PVOID, ULONG, PULONG);

static double aNumero(FILETIME f) { return (double)(((uint64_t)f.dwHighDateTime << 32) | f.dwLowDateTime); }

static void leerCpu(Datos *o) {
    static double aO, aT;
    static TiempoNucleo antes[MAX_NUCLEOS], ahora[MAX_NUCLEOS];
    static PreguntarNt preguntar;
    static int nAntes;
    FILETIME i, k, u;
    if (GetSystemTimes(&i, &k, &u)) {                               /* el tiempo de núcleo ya incluye el ocioso */
        double oc = aNumero(i), t = aNumero(k) + aNumero(u);
        if (aT && t > aT) porciento(&o->d[D_CPU], (float)(1 - (oc - aO) / (t - aT)));
        aO = oc; aT = t;
    }
    PERFORMANCE_INFORMATION p = {0};
    p.cb = sizeof p;
    if (K32GetPerformanceInfo(&p, sizeof p)) swprintf(o->d[D_CPU].extra, 48, L"%u PROCESOS  %u HILOS", (unsigned)p.ProcessCount, (unsigned)p.ThreadCount);

    if (!preguntar) preguntar = (PreguntarNt)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation");
    ULONG n = 0;
    if (preguntar && preguntar(8, ahora, sizeof ahora, &n) >= 0) {  /* 8: tiempos de cada núcleo */
        int m = (int)(n / sizeof *ahora), max = 0;
        if (m > MAX_NUCLEOS) m = MAX_NUCLEOS;
        if (m == nAntes && m) {
            for (int c = 0; c < m; c++) {
                double t = (double)(ahora[c].nucleo.QuadPart + ahora[c].usuario.QuadPart - antes[c].nucleo.QuadPart - antes[c].usuario.QuadPart);
                o->nucleos[c] = t > 0 ? limitar((float)(1 - (ahora[c].ocioso.QuadPart - antes[c].ocioso.QuadPart) / t), 0, 1) : 0;
                if (o->nucleos[c] > o->nucleos[max]) max = c;
            }
            o->nNucleos = m;
            porciento(&o->d[D_NUCLEOS], o->nucleos[max]);
            swprintf(o->d[D_NUCLEOS].texto, 32, L"%d", m);
            swprintf(o->d[D_NUCLEOS].corto, 12, L"%d", m);
            swprintf(o->d[D_NUCLEOS].extra, 48, L"EL MÁS OCUPADO: %d %%", (int)(o->nucleos[max] * 100 + 0.5f));
        }
        memcpy(antes, ahora, sizeof antes);
        nAntes = m;
    }
}

static void deCuanto(Dato *d, double usado, double total) {
    wchar_t a[24], b[24];
    datosTamano(a, 24, usado);
    datosTamano(b, 24, total);
    wchar_t *ua = wcschr(a, L' '), *ub = wcschr(b, L' ');
    if (ua && ub && !wcscmp(ua, ub)) *ua = 0;                       /* "11,4 / 16 GB" */
    swprintf(d->extra, 48, L"%ls / %ls", a, b);
}

static void leerMemoria(Datos *o) {
    MEMORYSTATUSEX m = {0};
    m.dwLength = sizeof m;
    if (!GlobalMemoryStatusEx(&m) || !m.ullTotalPhys) return;
    double t = (double)m.ullTotalPhys, u = t - (double)m.ullAvailPhys;
    porciento(&o->d[D_RAM], (float)(u / t));
    deCuanto(&o->d[D_RAM], u, t);
}

/* --------------------------------- Gráfica --------------------------------- */

/* Copias mínimas de d3dkmthk.h: es lo que usa Windows para la temperatura de la GPU */
typedef struct { LUID luid; UINT adaptador; } AbrirPorLuid;
typedef struct { UINT adaptador; int tipo; void *datos; UINT tamano; } PreguntarAdaptador;
typedef struct {
    UINT32 fisico;
    ULONGLONG frecuencia, maxFrecuencia, maxFrecuenciaOC, anchoMemoria, anchoPcie;
    ULONG rpm, energia, temperatura;    /* temperatura en décimas de grado */
    UCHAR estado;
} RendimientoAdaptador;
typedef LONG(WINAPI *LlamadaKmt)(void *);

#define MAX_GPUS 8
static struct { LUID luid; wchar_t nombre[64]; double memoria; UINT adaptador; LONG error; float temp; } gpus[MAX_GPUS];
static int nGpus, gpuElegida;
static LlamadaKmt kmtPreguntar;
static int nvEstado = -1000, nvCuantas; /* código de NVIDIA; -1000: no está su biblioteca */
static float nvGrados;
static LUID gpuLuid;
static double gpuMemoria;
static int gpuPropia, hayGpu;           /* memoria propia o compartida con el sistema */
static wchar_t gpuNombre[48];

/* Se queda con la gráfica que más memoria propia tenga */
static void buscarGpu(void) {
    typedef HRESULT(WINAPI * Crear)(REFIID, void **);
    HMODULE m = LoadLibraryExW(L"dxgi.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    Crear crear = m ? (Crear)(void *)GetProcAddress(m, "CreateDXGIFactory1") : NULL;
    IDXGIFactory1 *f = NULL;
    IDXGIAdapter1 *a = NULL;
    double mejor = -1;
    if (!crear || FAILED(crear(&IID_IDXGIFactory1, (void **)&f)) || !f) return;
    for (UINT i = 0; IDXGIFactory1_EnumAdapters1(f, i, &a) == S_OK; i++) {
        DXGI_ADAPTER_DESC1 d = {0};
        if (IDXGIAdapter1_GetDesc1(a, &d) == S_OK && !(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && nGpus < MAX_GPUS) {
            gpus[nGpus].luid = d.AdapterLuid;
            gpus[nGpus].memoria = (double)d.DedicatedVideoMemory;
            swprintf(gpus[nGpus++].nombre, 64, L"%.60ls", d.Description);
        }
        if (nGpus && !memcmp(&gpus[nGpus - 1].luid, &d.AdapterLuid, sizeof(LUID)) && (double)d.DedicatedVideoMemory > mejor) {
            gpuElegida = nGpus - 1;
            mejor = (double)d.DedicatedVideoMemory;
            gpuPropia = mejor >= 1e9;
            gpuMemoria = gpuPropia ? mejor : (double)d.SharedSystemMemory;
            gpuLuid = d.AdapterLuid;
            hayGpu = 1;
            swprintf(gpuNombre, 48, L"%.40ls", d.Description);
            CharUpperW(gpuNombre);
        }
        IDXGIAdapter1_Release(a);
    }
    IDXGIFactory1_Release(f);
    FreeLibrary(m);                     /* solo hacía falta para esto */
}

/* Lo que Windows sabe de una gráfica; -1 si no da la temperatura */
static float gradosDe(int i) {
    RendimientoAdaptador r = {0};
    PreguntarAdaptador p = {gpus[i].adaptador, 62, &r, sizeof r};   /* 62: KMTQAITYPE_ADAPTERPERFDATA */
    if (!gpus[i].adaptador) return -1;
    gpus[i].error = kmtPreguntar(&p);
    gpus[i].temp = gpus[i].error >= 0 ? r.temperatura / 10.0f : 0;
    return gpus[i].temp > 5 && gpus[i].temp < 130 ? gpus[i].temp : -1;
}

/* Primero la gráfica principal, luego la biblioteca de NVIDIA y, si no, cualquier otra del equipo */
static float temperaturaGpu(void) {
    static int probado;
    static int (*nvInicio)(void), (*nvContar)(unsigned *), (*nvGpu)(unsigned, void **), (*nvTemp)(void *, int, unsigned *);
    float t;
    if (!probado) {
        probado = 1;
        HMODULE g = LoadLibraryExW(L"gdi32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        LlamadaKmt abrir = g ? (LlamadaKmt)(void *)GetProcAddress(g, "D3DKMTOpenAdapterFromLuid") : NULL;
        kmtPreguntar = g ? (LlamadaKmt)(void *)GetProcAddress(g, "D3DKMTQueryAdapterInfo") : NULL;
        for (int i = 0; abrir && kmtPreguntar && i < nGpus; i++) {
            AbrirPorLuid a = {gpus[i].luid, 0};
            gpus[i].error = abrir(&a);
            if (gpus[i].error >= 0) gpus[i].adaptador = a.adaptador;
        }
        HMODULE m = LoadLibraryExW(L"nvml.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!m) {                                                   /* controladores antiguos la dejan aquí */
            wchar_t r[MAX_PATH + 48];
            DWORD n = GetEnvironmentVariableW(L"ProgramW6432", r, MAX_PATH);
            if (n && n < MAX_PATH) { wcscat(r, L"\\NVIDIA Corporation\\NVSMI\\nvml.dll"); m = LoadLibraryExW(r, NULL, 0); }
        }
        if (m) {
            nvInicio = (int (*)(void))(void *)GetProcAddress(m, "nvmlInit_v2");
            nvContar = (int (*)(unsigned *))(void *)GetProcAddress(m, "nvmlDeviceGetCount_v2");
            nvGpu = (int (*)(unsigned, void **))(void *)GetProcAddress(m, "nvmlDeviceGetHandleByIndex_v2");
            nvTemp = (int (*)(void *, int, unsigned *))(void *)GetProcAddress(m, "nvmlDeviceGetTemperature");
            nvEstado = nvInicio && nvContar && nvGpu && nvTemp ? nvInicio() : -999;
            unsigned n = 0;
            if (!nvEstado && !(nvEstado = nvContar(&n))) nvCuantas = (int)n;
        }
    }
    if (nGpus && (t = gradosDe(gpuElegida)) > 0) return t;
    nvGrados = 0;
    for (int i = 0; i < nvCuantas; i++) {
        void *d = NULL;
        unsigned v = 0;
        if (!(nvEstado = nvGpu((unsigned)i, &d)) && !(nvEstado = nvTemp(d, 0, &v)) && v > nvGrados) nvGrados = (float)v;
    }
    if (nvGrados > 0) return nvGrados;
    for (int i = 0; i < nGpus; i++) if (i != gpuElegida && (t = gradosDe(i)) > 0) return t;
    return -1;
}

static PDH_HQUERY consulta;
static PDH_HCOUNTER cMotores, cMemoria, cTermico;

static PDH_FMT_COUNTERVALUE_ITEM_W *lista(PDH_HCOUNTER c, DWORD *n) {
    DWORD b = 0;
    *n = 0;
    if (!c || PdhGetFormattedCounterArrayW(c, PDH_FMT_DOUBLE, &b, n, NULL) != (PDH_STATUS)PDH_MORE_DATA) return NULL;
    PDH_FMT_COUNTERVALUE_ITEM_W *l = malloc(b);
    if (l && PdhGetFormattedCounterArrayW(c, PDH_FMT_DOUBLE, &b, n, l) != ERROR_SUCCESS) { free(l); l = NULL; }
    if (!l) *n = 0;
    return l;
}

static void leerGrafica(Datos *o) {
    DWORD n;
    PDH_FMT_COUNTERVALUE_ITEM_W *l;
    Dato *g = &o->d[D_GPU];
    /* Como el Administrador de tareas: se suma lo que cada proceso gasta de cada motor, y manda el más ocupado */
    if ((l = lista(cMotores, &n))) {
        static struct { wchar_t motor[96]; double suma; } m[256];
        int nm = 0;
        double max = 0;
        wchar_t yo[48];
        swprintf(yo, 48, L"luid_0x%08X_0x%08X", (unsigned)gpuLuid.HighPart, (unsigned)gpuLuid.LowPart);
        for (DWORD i = 0; i < n; i++) {
            const wchar_t *id = wcsstr(l[i].szName, L"luid_");      /* pid_1234_luid_..._eng_0_engtype_3D */
            if (!id || l[i].FmtValue.CStatus > PDH_CSTATUS_NEW_DATA || (hayGpu && _wcsnicmp(id, yo, wcslen(yo)))) continue;
            int j = 0;
            while (j < nm && wcsncmp(m[j].motor, id, 95)) j++;
            if (j == nm) { if (nm == 256) continue; wcsncpy(m[nm].motor, id, 95); m[nm].motor[95] = 0; m[nm++].suma = 0; }
            m[j].suma += l[i].FmtValue.doubleValue;
            if (m[j].suma > max) max = m[j].suma;
        }
        free(l);
        if (nm || g->hay) { porciento(g, (float)(max / 100)); wcscpy(g->extra, gpuNombre); }
    }
    if (hayGpu && gpuMemoria > 0 && (l = lista(cMemoria, &n))) {
        wchar_t yo[48];
        double u = 0;
        swprintf(yo, 48, L"luid_0x%08X_0x%08X", (unsigned)gpuLuid.HighPart, (unsigned)gpuLuid.LowPart);
        for (DWORD i = 0; i < n; i++) if (!_wcsnicmp(l[i].szName, yo, wcslen(yo))) u += l[i].FmtValue.doubleValue;
        free(l);
        porciento(&o->d[D_VRAM], (float)(u / gpuMemoria));
        deCuanto(&o->d[D_VRAM], u, gpuMemoria);
    }
    float t = temperaturaGpu();
    if (t <= 0 && o->d[D_TEMPGPU].hay) {                            /* en portátiles, la gráfica se apaga si no se usa */
        wcscpy(o->d[D_TEMPGPU].texto, L"DORMIDA");
        wcscpy(o->d[D_TEMPGPU].corto, L"-");
        o->d[D_TEMPGPU].valor = 0;
        apuntar(&o->d[D_TEMPGPU], 20);
    }
    if (t > 0) { grados(&o->d[D_TEMPGPU], t); if (g->hay) swprintf(g->texto + wcslen(g->texto), 12, L"  %ls", o->d[D_TEMPGPU].texto); }

    /* Sensor térmico general del equipo: muchos no lo tienen o dan un valor fijo */
    if ((l = lista(cTermico, &n))) {
        double max = 0;
        for (DWORD i = 0; i < n; i++) if (l[i].FmtValue.doubleValue > max) max = l[i].FmtValue.doubleValue;
        free(l);
        if (max > 283 && max < 393) grados(&o->d[D_SENSOR], (float)(max - 273.15));
    }
}

/* ----------------------------------- Red ----------------------------------- */

static void leerRed(Datos *o, double seg, const wchar_t *destino) {
    static ULONG64 aE, aS;
    static DWORD aIf;
    static HANDLE icmp = INVALID_HANDLE_VALUE;
    static double espera;
    static wchar_t aDestino[MAX_LISTA + 1];
    MIB_IF_ROW2 f = {0};
    DWORD i = 0;
    Dato *b = &o->d[D_BAJADA], *s = &o->d[D_SUBIDA], *p = &o->d[D_PING];
    if (GetBestInterface(0x08080808, &i) == NO_ERROR && (f.InterfaceIndex = i, GetIfEntry2(&f) == NO_ERROR)) {    /* la que sale a internet */
        if (aIf == i && f.InOctets >= aE && f.OutOctets >= aS && seg > 0) {
            velocidad(b, (double)(f.InOctets - aE) / seg);
            velocidad(s, (double)(f.OutOctets - aS) / seg);
        }
        aIf = i; aE = f.InOctets; aS = f.OutOctets;
        const wchar_t *tipo = f.Type == IF_TYPE_IEEE80211 ? L"WIFI" : f.Type == IF_TYPE_ETHERNET_CSMACD ? L"CABLE" : L"CONECTADO";
        if (p->hay && p->valor >= 0) swprintf(b->extra, 48, L"%ls  PING %ls", tipo, p->texto);
        else wcscpy(b->extra, tipo);
        wchar_t t[24];
        datosTamano(t, 24, (double)f.InOctets);
        swprintf(s->extra, 48, L"RECIBIDO: %ls", t);
    } else {                                                        /* sin conexión: se dice, no se esconde */
        aIf = 0;
        velocidad(b, 0); velocidad(s, 0);
        wcscpy(b->texto, L"SIN CONEXIÓN");
        b->extra[0] = s->extra[0] = 0;
    }
    if (wcscmp(aDestino, destino)) { wcscpy(aDestino, destino); espera = 0; memset(p, 0, sizeof *p); }
    if (!*destino || (espera -= seg) > 0) return;
    espera = 5;
    IN_ADDR ip;
    unsigned n[4];
    char resp[sizeof(ICMP_ECHO_REPLY) + 40], hola[8] = "ascii-wp";
    if (icmp == INVALID_HANDLE_VALUE) icmp = IcmpCreateFile();
    if (icmp == INVALID_HANDLE_VALUE || swscanf(destino, L"%u.%u.%u.%u", &n[0], &n[1], &n[2], &n[3]) != 4) return;
    ip.S_un.S_addr = n[0] | n[1] << 8 | n[2] << 16 | n[3] << 24;
    if (IcmpSendEcho(icmp, ip.S_un.S_addr, hola, sizeof hola, NULL, resp, sizeof resp, 900) && ((ICMP_ECHO_REPLY *)resp)->Status == 0) {
        float ms = (float)((ICMP_ECHO_REPLY *)resp)->RoundTripTime;
        p->valor = limitar(ms / 150, 0, 1);
        swprintf(p->texto, 32, L"%d ms", (int)ms);
        swprintf(p->corto, 12, L"%d", (int)ms);
        apuntar(p, ms);
    } else {
        p->valor = -1;
        wcscpy(p->texto, L"SIN RESPUESTA");
        wcscpy(p->corto, L"-");
    }
    p->hay = 1;
    wcscpy(p->extra, L"MS HASTA ");
    wcsncat(p->extra, destino, 30);
}

/* ---------------------------- Disco, batería, tiempo ---------------------------- */

static void leerResto(Datos *o, const wchar_t *unidad) {
    wchar_t r[] = L"C:\\", t[24];
    ULARGE_INTEGER libre, total;
    if (iswalpha(unidad[0])) r[0] = (wchar_t)towupper(unidad[0]);
    if (GetDiskFreeSpaceExW(r, NULL, &total, &libre) && total.QuadPart) {
        Dato *d = &o->d[D_DISCO];
        porciento(d, (float)(1 - (double)libre.QuadPart / (double)total.QuadPart));
        datosTamano(t, 24, (double)libre.QuadPart);
        swprintf(d->extra, 48, L"%ls LIBRES", t);
    }
    SYSTEM_POWER_STATUS b;
    Dato *d = &o->d[D_BATERIA];
    if (GetSystemPowerStatus(&b) && !(b.BatteryFlag & 128) && b.BatteryLifePercent <= 100) {
        porciento(d, b.BatteryLifePercent / 100.0f);
        if (b.ACLineStatus == 1) wcscpy(d->extra, b.BatteryLifePercent >= 100 ? L"ENCHUFADO" : L"CARGANDO");
        else if (b.BatteryLifeTime != (DWORD)-1) swprintf(d->extra, 48, L"%u H %02u MIN", (unsigned)(b.BatteryLifeTime / 3600), (unsigned)(b.BatteryLifeTime / 60 % 60));
        else wcscpy(d->extra, L"SIN ENCHUFAR");
    }
    unsigned m = (unsigned)(GetTickCount64() / 60000);
    d = &o->d[D_ENCENDIDO];
    d->hay = 1;
    d->valor = -1;
    if (m >= 1440) swprintf(d->texto, 32, L"%u D %u H", m / 1440, m / 60 % 24);
    else swprintf(d->texto, 32, L"%u H %02u MIN", m / 60, m % 60);
    swprintf(d->corto, 12, L"%u", m / 60);
    wcscpy(d->extra, L"HORAS ENCENDIDO");
}

/* Datos creíbles para probar las vistas sin tener ese hardware */
static void inventar(Datos *o) {
    static float f;
    static const float base[N_DATOS] = {.38f, .5f, .71f, .55f, .62f, 66, 52, 3.2e7f, 2.4e6f, 13, .69f, .82f, 0};
    f += 0.13f;
    for (int i = 0; i < N_DATOS; i++) {
        Dato *d = &o->d[i];
        float v = base[i] * (1 + 0.35f * sinf(f + i * 1.7f) + azar(-.15f, .15f));
        if (i == D_TEMPGPU || i == D_SENSOR) grados(d, base[i] + 5 * sinf(f * .4f + i) + azar(-1, 1));
        else if (i == D_BAJADA || i == D_SUBIDA) velocidad(d, v * (azar(0, 1) < .1f ? 2.2f : 1));
        else if (i == D_PING) { d->hay = 1; d->valor = v / 150; swprintf(d->texto, 32, L"%d ms", (int)v); swprintf(d->corto, 12, L"%d", (int)v); apuntar(d, v); }
        else if (i != D_ENCENDIDO) porciento(d, i == D_RAM || i >= D_DISCO ? base[i] : v);
    }
    o->nNucleos = 16;
    for (int i = 0; i < 16; i++) o->nucleos[i] = limitar(o->nucleos[i] * .6f + azar(0, .45f), 0, 1);
    wcscpy(o->d[D_NUCLEOS].texto, L"16"); wcscpy(o->d[D_NUCLEOS].corto, L"16"); wcscpy(o->d[D_NUCLEOS].extra, L"EL MÁS OCUPADO: 74 %");
    wcscpy(o->d[D_CPU].extra, L"212 PROCESOS  2840 HILOS"); wcscpy(o->d[D_GPU].extra, L"GRÁFICA DE EJEMPLO");
    swprintf(o->d[D_GPU].texto + wcslen(o->d[D_GPU].texto), 12, L"  %ls", o->d[D_TEMPGPU].texto);
    wcscpy(o->d[D_RAM].extra, L"11,4 / 16 GB"); wcscpy(o->d[D_VRAM].extra, L"5,1 / 8 GB"); wcscpy(o->d[D_BAJADA].extra, L"WIFI  PING 12 ms");
    wcscpy(o->d[D_SUBIDA].extra, L"RECIBIDO: 12,4 GB"); wcscpy(o->d[D_PING].extra, L"MS HASTA 1.1.1.1"); wcscpy(o->d[D_DISCO].extra, L"312 GB LIBRES"); wcscpy(o->d[D_BATERIA].extra, L"3 H 10 MIN");
}

/* -------------------------------- Diagnóstico -------------------------------- */

static volatile LONG pedido;

static void escribirDiagnostico(const Datos *o) {
    static const wchar_t *const N[N_DATOS] = {L"cpu", L"nucleos", L"ram", L"gpu", L"vram", L"tempgpu", L"sensor", L"bajada", L"subida", L"ping", L"disco", L"bateria", L"encendido"};
    wchar_t ruta[MAX_PATH + 32];
    DWORD n = GetTempPathW(MAX_PATH, ruta);
    if (!n || n > MAX_PATH) return;
    wcscat(ruta, L"fondos-diagnostico.txt");
    FILE *f = _wfopen(ruta, L"wb");
    if (!f) return;
    char u[256];
#define LINEA(...) do { wchar_t w_[128]; if (swprintf(w_, 128, __VA_ARGS__) >= 0 && WideCharToMultiByte(CP_UTF8, 0, w_, -1, u, sizeof u, NULL, NULL)) fprintf(f, "%s\r\n", u); } while (0)
    fputs("\xEF\xBB\xBF", f);
    LINEA(L"DIAGNÓSTICO DE FONDOS ASCII%ls", demo ? L" (datos inventados)" : L"");
    LINEA(L"");
    LINEA(L"Gráficas encontradas: %d", nGpus);
    for (int i = 0; i < nGpus; i++) {
        LINEA(L"  %d. %ls%ls", i + 1, gpus[i].nombre, i == gpuElegida ? L"  <- principal" : L"");
        LINEA(L"     memoria propia: %.1f GB", gpus[i].memoria / 1073741824.0);
        LINEA(L"     Windows: código 0x%08X, temperatura %.1f", (unsigned)gpus[i].error, gpus[i].temp);
    }
    if (nvEstado == -1000) LINEA(L"Biblioteca de NVIDIA: no está");
    else LINEA(L"Biblioteca de NVIDIA: código %d, gráficas %d, temperatura %.0f", nvEstado, nvCuantas, nvGrados);
    LINEA(L"");
    LINEA(L"Datos:");
    for (int i = 0; i < N_DATOS; i++) LINEA(L"  %-10ls %ls", N[i], o->d[i].hay ? o->d[i].texto : L"este PC no lo da");
#undef LINEA
    fclose(f);
    ShellExecuteW(NULL, L"open", L"notepad.exe", ruta, NULL, SW_SHOWNORMAL);
}

/* Lo escribe el hilo de lectura, que es quien tiene los datos; hay que haber llamado a datosUsar */
void datosDiagnostico(void) { InterlockedExchange(&pedido, 1); SetEvent(despertar); }

/* ----------------------------------- Hilo ----------------------------------- */

static DWORD WINAPI trabajar(void *x) {
    static Datos o;                     /* copia de trabajo: se publica entera */
    ULONGLONG antes = 0;
    (void)x;
    if (!demo) {
        buscarGpu();
        if (PdhOpenQueryW(NULL, 0, &consulta) == ERROR_SUCCESS) {
            PdhAddEnglishCounterW(consulta, L"\\GPU Engine(*)\\Utilization Percentage", 0, &cMotores);
            PdhAddEnglishCounterW(consulta, gpuPropia ? L"\\GPU Adapter Memory(*)\\Dedicated Usage" : L"\\GPU Adapter Memory(*)\\Shared Usage", 0, &cMemoria);
            PdhAddEnglishCounterW(consulta, L"\\Thermal Zone Information(*)\\Temperature", 0, &cTermico);
        }
    }
    for (;;) {
        CfgDatos c;
        EnterCriticalSection(&llave);
        c = cfg;
        LeaveCriticalSection(&llave);
        ULONGLONG t = GetTickCount64();
        double seg = antes ? (t - antes) / 1000.0 : 0;
        antes = t;
        if (demo) inventar(&o);
        else {
            if (consulta) PdhCollectQueryData(consulta);
            leerCpu(&o);
            leerMemoria(&o);
            leerGrafica(&o);
            leerRed(&o, seg, c.ping);
            leerResto(&o, c.unidad);
        }
        for (int i = 0; i < N_DATOS; i++) {
            Dato *d = &o.d[i];
            float v = d->n ? d->historia[d->n - 1] : 0;
            d->aviso = d->hay && d->n && (i == D_TEMPGPU || i == D_SENSOR ? v >= c.avisoTemp : i == D_BATERIA ? v * 100 <= c.avisoBateria && wcscmp(d->extra, L"CARGANDO") :
                       i == D_CPU || i == D_RAM || i == D_GPU || i == D_VRAM || i == D_DISCO ? v * 100 >= c.avisoUso : 0);
        }
        if (o.d[D_TEMPGPU].aviso) o.d[D_GPU].aviso = 1;
        o.version++;
        EnterCriticalSection(&llave);
        datos = o;
        LeaveCriticalSection(&llave);

        if (o.version >= 3 && InterlockedExchange(&pedido, 0)) escribirDiagnostico(&o);

        ULONGLONG gastado = GetTickCount64() - t, cada = (ULONGLONG)(pedido ? 500 : c.cada * 1000);
        WaitForSingleObject(despertar, gastado < cada ? (DWORD)(cada - gastado) : 1);
        /* Nadie mira (pausa, escritorio tapado u otro fondo): a dormir hasta que vuelvan */
        if (!pedido && GetTickCount() - (DWORD)ultimoUso > 3000) { WaitForSingleObject(despertar, INFINITE); antes = 0; }
    }
    return 0;
}

void datosUsar(const CfgDatos *c) {
    static int listo;
    if (!listo) {
        listo = 1;
        InitializeCriticalSection(&llave);
        despertar = CreateEventW(NULL, FALSE, FALSE, NULL);
    }
    EnterCriticalSection(&llave);
    cfg = *c;
    LeaveCriticalSection(&llave);
    InterlockedExchange(&ultimoUso, (LONG)GetTickCount());
    if (!hilo) hilo = CreateThread(NULL, 0, trabajar, NULL, 0, NULL);
    else SetEvent(despertar);
}

int datosCopiar(Datos *d) {
    int nuevo = 0;
    DWORD t = GetTickCount();
    if (t - (DWORD)ultimoUso > 2500) SetEvent(despertar);
    InterlockedExchange(&ultimoUso, (LONG)t);
    EnterCriticalSection(&llave);
    if (datos.version != d->version) { *d = datos; nuevo = 1; }
    LeaveCriticalSection(&llave);
    return nuevo;
}
