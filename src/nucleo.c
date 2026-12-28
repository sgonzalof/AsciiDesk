/* Fondos ASCII: fondos de pantalla animados para Windows, en C y sin navegador.
 *
 *   ajustes  ->  fondos.ini, junto al ejecutable (si no está, valen los de fábrica)
 *   fondo    ->  donut.c, reloj.c, panel.c: deciden qué letra toca en cada celda
 *   dibujo   ->  copia a la ventana solo las letras que han cambiado
 *   ventana  ->  se coloca detrás de los iconos del escritorio
 *   pausa    ->  no calcula nada si el fondo no se ve
 *
 * Uso: fondos.exe                   pone el último fondo elegido (menú en su icono, junto al reloj)
 *      fondos.exe reloj             pone ese fondo
 *      fondos.exe --ventana reloj   lo abre en una ventana normal, para probarlo
 *      --demo                       en las vistas con datos, los inventa
 */
#include "nucleo.h"
#include <shellapi.h>
#include <dwmapi.h>
#include <wtsapi32.h>

#ifndef WS_EX_NOREDIRECTIONBITMAP
#define WS_EX_NOREDIRECTIONBITMAP 0x00200000L
#endif
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

#define MAX_VISTAS 8
#define MAX_GLIFOS 4095
#define POR_FILA 64                     /* letras por fila en el atlas */
#define WM_ICONO (WM_APP + 1)
enum { M_PAUSA = 1, M_AJUSTES, M_RECARGAR, M_INICIO, M_SALIR, M_DIAGNOSTICO, M_FONDO = 100 };

static const wchar_t *NOMBRE = L"Fondos ASCII";
static const wchar_t *CLAVE_INICIO = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t *CLAVE_NUESTRA = L"Software\\ASCII-WP";

static const Fondo *const FONDOS[] = {&DONUT, &RELOJ, &COLUMNA, &CABINA};
#define N_FONDOS ((int)(sizeof FONDOS / sizeof *FONDOS))
static const Fondo *fondo;
int demo;

/* ------------------------------ Ajustes ------------------------------ */

static int todosLosMonitores, pausarConBateria;
static const Ajuste GENERALES[] = {
    {"todosLosMonitores", 'b', &todosLosMonitores, "1", 0, 0},
    {"pausarConBateria", 'b', &pausarConBateria, "0", 0, 0},
    {0}
};

static void rutaIni(wchar_t *r) {
    GetModuleFileNameW(NULL, r, MAX_PATH);
    wchar_t *b = wcsrchr(r, L'\\');
    wcscpy(b ? b + 1 : r, L"fondos.ini");
}

/* Si el valor no se entiende, se queda el que había */
static void asignar(const Ajuste *a, const char *v) {
    char t[MAX_LETRAS + 1], *fin;
    int n = 0;
    switch (a->tipo) {
    case 'f': case 'b': {
        snprintf(t, sizeof t, "%s", v);
        for (char *p = t; *p; p++) if (*p == ',') *p = '.';         /* admite coma o punto decimal */
        float x = strtof(t, &fin);
        if (a->tipo == 'f') { if (fin != t) *(float *)a->destino = limitar(x, a->min, a->max); }
        else if (fin != t) *(int *)a->destino = x != 0;
        else if (!_stricmp(t, "true") || !_stricmp(t, "si")) *(int *)a->destino = 1;
        else if (!_stricmp(t, "false") || !_stricmp(t, "no")) *(int *)a->destino = 0;
        break;
    }
    case 'c': {
        if (*v == '#') v++;
        long x = strtol(v, &fin, 16);
        if (fin - v == 6) *(int *)a->destino = (int)x;
        break;
    }
    case 'l':                                                       /* solo ASCII imprimible */
        for (; *v && n < MAX_LETRAS; v++) if (*v >= 32 && *v < 127) t[n++] = *v;
        t[n] = 0;
        if (n) memcpy(a->destino, t, n + 1);
        break;
    case 't': {
        wchar_t w[MAX_LETRAS + 1];
        if (*v && MultiByteToWideChar(CP_UTF8, 0, v, -1, w, MAX_LETRAS + 1)) wcscpy(a->destino, w);
        break;
    }
    case 'm':
        if (!MultiByteToWideChar(CP_UTF8, 0, v, -1, a->destino, MAX_LISTA + 1)) *(wchar_t *)a->destino = 0;
        break;
    }
}

static const Ajuste *seccion(const char *id) {
    if (!strcmp(id, "general")) return GENERALES;
    if (!strcmp(id, "datos")) return AJUSTES_DATOS;
    for (int i = 0; i < N_FONDOS; i++) if (!strcmp(id, FONDOS[i]->id)) return FONDOS[i]->ajustes;
    return NULL;
}

static void leerAjustes(void) {
    wchar_t r[MAX_PATH + 16];
    char l[512];
    const Ajuste *s = NULL;
    for (const Ajuste *a = GENERALES; a->clave; a++) asignar(a, a->defecto);
    for (const Ajuste *a = AJUSTES_DATOS; a->clave; a++) asignar(a, a->defecto);
    for (int i = 0; i < N_FONDOS; i++) for (const Ajuste *a = FONDOS[i]->ajustes; a->clave; a++) asignar(a, a->defecto);
    rutaIni(r);
    FILE *f = _wfopen(r, L"rb");
    if (!f) return;
    while (fgets(l, sizeof l, f)) {
        char *k = l, *v, *fin;
        if (!strncmp(k, "\xEF\xBB\xBF", 3)) k += 3;
        while (*k == ' ' || *k == '\t') k++;
        if (*k == '[') {
            if ((fin = strchr(k, ']'))) { *fin = 0; s = seccion(k + 1); }
            continue;
        }
        v = strchr(k, '=');
        if (!s || !v || *k == ';' || *k == '#') continue;
        for (fin = v; fin > k && (fin[-1] == ' ' || fin[-1] == '\t'); fin--) {}
        *fin = 0;
        for (v++; *v == ' ' || *v == '\t'; v++) {}
        if (*v == '"') {                                            /* entre comillas vale todo, también ; */
            fin = strchr(++v, '"');
            if (!fin) continue;
        } else {
            fin = v + strcspn(v, ";\r\n");
            while (fin > v && (fin[-1] == ' ' || fin[-1] == '\t')) fin--;
        }
        *fin = 0;
        for (const Ajuste *a = s; a->clave; a++) if (!strcmp(a->clave, k)) asignar(a, v);
    }
    fclose(f);
}

/* Si fondos.ini no está, se crea con la copia que va dentro del ejecutable */
static void crearIni(void) {
    wchar_t r[MAX_PATH + 16];
    HRSRC h = FindResourceW(NULL, MAKEINTRESOURCEW(2), (LPCWSTR)RT_RCDATA);
    HGLOBAL g = h ? LoadResource(NULL, h) : NULL;
    rutaIni(r);
    HANDLE f = g ? CreateFileW(r, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL) : INVALID_HANDLE_VALUE;    /* nunca pisa uno que ya exista */
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD hechos;
    WriteFile(f, LockResource(g), SizeofResource(NULL, h), &hechos, NULL);
    CloseHandle(f);
}

/* ¿Se ha guardado fondos.ini desde la última vez que se miró? */
static int iniCambiado(void) {
    static FILETIME antes;
    WIN32_FILE_ATTRIBUTE_DATA d;
    wchar_t r[MAX_PATH + 16];
    rutaIni(r);
    if (!GetFileAttributesExW(r, GetFileExInfoStandard, &d) || !CompareFileTime(&d.ftLastWriteTime, &antes)) return 0;
    antes = d.ftLastWriteTime;
    return 1;
}

static const Fondo *buscarFondo(const wchar_t *id) {
    char t[32];
    if (!WideCharToMultiByte(CP_UTF8, 0, id, -1, t, sizeof t, NULL, NULL)) return NULL;
    for (int i = 0; i < N_FONDOS; i++) if (!_stricmp(t, FONDOS[i]->id)) return FONDOS[i];
    return NULL;
}

/* El fondo elegido se recuerda en el registro; el .ini solo lo tocas tú */
static const Fondo *fondoGuardado(void) {
    wchar_t v[32];
    DWORD n = sizeof v;
    if (RegGetValueW(HKEY_CURRENT_USER, CLAVE_NUESTRA, L"Fondo", RRF_RT_REG_SZ, NULL, v, &n) != ERROR_SUCCESS) return NULL;
    return buscarFondo(v);
}

static void guardarFondo(void) {
    wchar_t v[32];
    int n = MultiByteToWideChar(CP_UTF8, 0, fondo->id, -1, v, 32);
    if (n) RegSetKeyValueW(HKEY_CURRENT_USER, CLAVE_NUESTRA, L"Fondo", REG_SZ, v, (DWORD)n * sizeof *v);
}

float azar(float a, float b) {
    static uint32_t s;
    if (!s) { LARGE_INTEGER c; QueryPerformanceCounter(&c); s = (uint32_t)c.QuadPart | 1; }
    s ^= s << 13; s ^= s >> 17; s ^= s << 5;
    return a + (b - a) * (float)(s >> 8) / 16777216.0f;
}

/* ------------------------------- Vista ------------------------------- */

/* Una por monitor */
typedef struct {
    HWND ventana;
    RECT pantalla;                      /* en coordenadas del escritorio */
    HMONITOR monitor;
    Rejilla r;
    int16_t *antes;                     /* celdas del fotograma anterior */
    void *estado;                       /* lo que el fondo necesite recordar */
    HDC dcBufer, dcAtlas;
    HBITMAP bmBufer, bmAtlas;
    HGDIOBJ viejoB, viejoA;
    uint32_t *bufer, *atlas;
    int pintados;                       /* glifos que ya están en el atlas */
    int tapada;
} Vista;

static Vista vistas[MAX_VISTAS];
static int nVistas;
static HWND control;                    /* ventana oculta: icono y avisos del sistema */
static HBRUSH pincel;
static int enVentana, pausado, bloqueado, reintentos;
static double reloj;                    /* tiempo de la animación: no avanza en pausa */
static UINT avisoBarra;

static struct { wchar_t letra; int color; } glifos[MAX_GLIFOS];
static int nGlifos;

static uint16_t indice[8192];           /* tabla hash: 0 = libre; si no, número de glifo + 1 */

int glifo(wchar_t letra, int color) {
    uint32_t h = ((uint32_t)color * 31u + letra) * 2654435761u >> 19;
    for (; indice[h]; h = (h + 1) & 8191)
        if (glifos[indice[h] - 1].letra == letra && glifos[indice[h] - 1].color == color) return indice[h] - 1;
    if (nGlifos >= MAX_GLIFOS) return -1;
    glifos[nGlifos].letra = letra;
    glifos[nGlifos].color = color;
    indice[h] = (uint16_t)++nGlifos;
    return nGlifos - 1;
}

static void olvidarGlifos(void) { nGlifos = 0; memset(indice, 0, sizeof indice); }

static COLORREF aRef(int c) { return RGB(c >> 16 & 255, c >> 8 & 255, c & 255); }

static HBITMAP crearLienzo(HDC dc, int w, int h, uint32_t **px) {
    BITMAPINFO b = {0};
    b.bmiHeader.biSize = sizeof b.bmiHeader;
    b.bmiHeader.biWidth = w;
    b.bmiHeader.biHeight = -h;          /* negativo: la primera fila es la de arriba */
    b.bmiHeader.biPlanes = 1;
    b.bmiHeader.biBitCount = 32;
    return CreateDIBSection(dc, &b, DIB_RGB_COLORS, (void **)px, NULL, 0);
}

static void soltarBuferes(Vista *v) {
    if (v->estado) fondo->soltar(v->estado);
    if (v->dcBufer) { SelectObject(v->dcBufer, v->viejoB); DeleteDC(v->dcBufer); }
    if (v->dcAtlas) { SelectObject(v->dcAtlas, v->viejoA); DeleteDC(v->dcAtlas); }
    if (v->bmBufer) DeleteObject(v->bmBufer);
    if (v->bmAtlas) DeleteObject(v->bmAtlas);
    free(v->r.celdas); free(v->antes);
    v->estado = NULL; v->dcBufer = v->dcAtlas = NULL; v->bmBufer = v->bmAtlas = NULL;
    v->bufer = v->atlas = NULL; v->r.celdas = v->antes = NULL;
}

/* Dibuja cada letra una sola vez, cuando aparece; después solo se copia. El hueco 0 es fondo liso */
static void pintarAtlas(Vista *v) {
    const int cw = v->r.cw, ch = v->r.ch;
    if (!v->pintados) {
        RECT r = {0, 0, cw * POR_FILA, ch * ((MAX_GLIFOS + 1) / POR_FILA)};
        FillRect(v->dcAtlas, &r, pincel);
    }
    HFONT f = CreateFontW(-ch, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                          CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    HGDIOBJ vieja = SelectObject(v->dcAtlas, f);
    TEXTMETRICW tm;
    GetTextMetricsW(v->dcAtlas, &tm);
    SetBkMode(v->dcAtlas, TRANSPARENT);
    SetTextAlign(v->dcAtlas, TA_CENTER | TA_TOP);
    for (int i = v->pintados; i < nGlifos; i++) {
        int x = (i + 1) % POR_FILA * cw, y = (i + 1) / POR_FILA * ch;
        RECT c = {x, y, x + cw, y + ch};
        SetTextColor(v->dcAtlas, aRef(glifos[i].color));
        const int tilde = glifos[i].letra >= 0xC0 && glifos[i].letra <= 0xDE;    /* À-Þ: se bajan un poco para que quepa la tilde */
        ExtTextOutW(v->dcAtlas, x + cw / 2, y + (tilde && tm.tmHeight > ch ? 0 : (ch - tm.tmHeight) / 2), ETO_CLIPPED, &c, &glifos[i].letra, 1, NULL);
    }
    v->pintados = nGlifos;
    SelectObject(v->dcAtlas, vieja);
    DeleteObject(f);
    GdiFlush();
}

static int prepararVista(Vista *v) {
    RECT t;
    Rejilla *r = &v->r;
    soltarBuferes(v);
    GetClientRect(v->ventana, &t);
    r->W = t.right > 0 ? t.right : 1;
    r->H = t.bottom > 0 ? t.bottom : 1;
    r->ch = (int)((r->W < r->H ? r->W : r->H) / *fondo->filas + 0.5f); if (r->ch < 8) r->ch = 8;
    r->cw = (int)(r->ch * 0.6f + 0.5f); if (r->cw < 5) r->cw = 5;
    r->c0 = r->f0 = 0;
    r->cols = (r->W + r->cw - 1) / r->cw;
    r->filas = (r->H + r->ch - 1) / r->ch;
    if (fondo->region) fondo->region(r);

    size_t n = sizeof(int16_t) * r->cols * r->filas;
    r->celdas = malloc(n);
    v->antes = malloc(n);
    v->pintados = 0;
    v->estado = fondo->crear(r);

    HDC dc = GetDC(v->ventana);
    v->dcBufer = CreateCompatibleDC(dc);
    v->dcAtlas = CreateCompatibleDC(dc);
    v->bmBufer = crearLienzo(dc, r->cols * r->cw, r->filas * r->ch, &v->bufer);
    v->bmAtlas = crearLienzo(dc, r->cw * POR_FILA, r->ch * ((MAX_GLIFOS + 1) / POR_FILA), &v->atlas);
    ReleaseDC(v->ventana, dc);
    if (v->bmBufer) v->viejoB = SelectObject(v->dcBufer, v->bmBufer);
    if (v->bmAtlas) v->viejoA = SelectObject(v->dcAtlas, v->bmAtlas);
    if (!r->celdas || !v->antes || !v->estado || !v->bmBufer || !v->bmAtlas) { soltarBuferes(v); return 0; }
    pintarAtlas(v);
    RECT b = {0, 0, r->cols * r->cw, r->filas * r->ch};
    FillRect(v->dcBufer, &b, pincel);
    GdiFlush();
    memset(v->antes, 255, n);                                /* todo vacío (-1), como el búfer */
    return 1;
}

/* Copia al búfer las celdas que han cambiado y manda a la ventana solo esos tramos */
static void dibujarVista(Vista *v, float dt) {
    Rejilla *r = &v->r;
    if (!v->estado) return;
    memset(r->celdas, 255, sizeof(int16_t) * r->cols * r->filas);
    fondo->avanzar(v->estado, r, dt, reloj);
    if (v->pintados < nGlifos) pintarAtlas(v);

    const int cw = r->cw, ch = r->ch, paso = r->cols * cw, pasoA = cw * POR_FILA;
    HDC dc = GetDC(v->ventana);
    GdiFlush();
    for (int f = 0; f < r->filas; f++) {
        int ini = -1, ult = -1;
        const int16_t *ahora = r->celdas + (size_t)f * r->cols;
        int16_t *antes = v->antes + (size_t)f * r->cols;
        for (int c = 0; c <= r->cols; c++) {
            if (ini >= 0 && (c == r->cols || c - ult > 12)) { /* fin del tramo */
                BitBlt(dc, (r->c0 + ini) * cw, (r->f0 + f) * ch, (ult - ini + 1) * cw, ch, v->dcBufer, ini * cw, f * ch, SRCCOPY);
                ini = -1;
            }
            if (c == r->cols || ahora[c] == antes[c]) continue;
            antes[c] = ahora[c];
            const int g = ahora[c] + 1;
            const uint32_t *o = v->atlas + (size_t)(g / POR_FILA) * ch * pasoA + (size_t)(g % POR_FILA) * cw;
            uint32_t *d = v->bufer + (size_t)f * ch * paso + (size_t)c * cw;
            for (int y = 0; y < ch; y++, o += pasoA, d += paso) memcpy(d, o, cw * sizeof *d);
            if (ini < 0) ini = c;
            ult = c;
        }
    }
    ReleaseDC(v->ventana, dc);
}

/* Repintado completo: lo pide Windows cuando la ventana queda al descubierto */
static void repintar(Vista *v, HDC dc) {
    const Rejilla *r = &v->r;
    RECT t = {0, 0, r->W, r->H};
    if (v->bufer) {
        int x = r->c0 * r->cw, y = r->f0 * r->ch, w = r->cols * r->cw, h = r->filas * r->ch;
        BitBlt(dc, x, y, w, h, v->dcBufer, 0, 0, SRCCOPY);
        ExcludeClipRect(dc, x, y, x + w, y + h);
    }
    FillRect(dc, &t, pincel);
}

static Vista *vistaDe(HWND h) {
    for (int i = 0; i < nVistas; i++) if (vistas[i].ventana == h) return &vistas[i];
    return NULL;
}

/* ------------------------- Detrás de los iconos ------------------------- */

static BOOL CALLBACK buscarCapa(HWND h, LPARAM p) {
    if (FindWindowExW(h, NULL, L"SHELLDLL_DefView", NULL)) {
        HWND w = FindWindowExW(NULL, h, L"WorkerW", NULL);
        if (w) *(HWND *)p = w;
    }
    return TRUE;
}

/* Windows no tiene una forma oficial de hacer esto. Hay dos escritorios posibles:
 *   hasta 23H2:   iconos en una ventana, y detrás otra (WorkerW) donde nos metemos
 *   desde 24H2:   iconos y fondo son hijos de Progman; nos ponemos entre los dos */
static int pegarAlEscritorio(Vista *v) {
    HWND progman = FindWindowW(L"Progman", NULL), capa = NULL;
    DWORD_PTR x;
    if (!progman) return 0;
    SendMessageTimeoutW(progman, 0x052C, 0xD, 0, SMTO_NORMAL, 1000, &x);
    SendMessageTimeoutW(progman, 0x052C, 0xD, 1, SMTO_NORMAL, 1000, &x);

    HWND iconos = FindWindowExW(progman, NULL, L"SHELLDLL_DefView", NULL);
    int nuevo = iconos && (GetWindowLongPtrW(progman, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP);
    LONG_PTR e = GetWindowLongPtrW(v->ventana, GWL_STYLE);
    SetWindowLongPtrW(v->ventana, GWL_STYLE, (e & ~(LONG_PTR)WS_POPUP) | WS_CHILD);

    if (nuevo) capa = progman;
    else {
        EnumWindows(buscarCapa, (LPARAM)&capa);
        if (!capa && iconos) capa = progman;                 /* escritorio sin separar todavía */
    }
    if (!capa) return 0;
    SetParent(v->ventana, capa);
    if (GetAncestor(v->ventana, GA_PARENT) != capa) return 0;

    POINT o = {v->pantalla.left, v->pantalla.top};
    MapWindowPoints(NULL, capa, &o, 1);
    int w = v->pantalla.right - v->pantalla.left, h = v->pantalla.bottom - v->pantalla.top;
    SetWindowPos(v->ventana, capa == progman ? iconos : HWND_TOP, o.x, o.y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_FRAMECHANGED);
    if (nuevo) {
        HWND fondo = FindWindowExW(progman, NULL, L"WorkerW", NULL);
        if (fondo) SetWindowPos(fondo, v->ventana, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    return 1;
}

static void quitarVistas(void) {
    for (int i = 0; i < nVistas; i++) {
        HWND h = vistas[i].ventana, padre = h && IsWindow(h) ? GetAncestor(h, GA_PARENT) : NULL;
        soltarBuferes(&vistas[i]);
        vistas[i].ventana = NULL;
        if (h && IsWindow(h)) DestroyWindow(h);
        if (padre && !enVentana) RedrawWindow(padre, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }
    nVistas = 0;
    olvidarGlifos();
}

static BOOL CALLBACK anotarMonitor(HMONITOR m, HDC dc, LPRECT r, LPARAM p) {
    MONITORINFO mi = {0};
    mi.cbSize = sizeof mi;
    (void)dc; (void)r; (void)p;
    if (nVistas < MAX_VISTAS && GetMonitorInfoW(m, &mi) && (todosLosMonitores || (mi.dwFlags & MONITORINFOF_PRIMARY))) {
        Vista *v = &vistas[nVistas++];
        memset(v, 0, sizeof *v);
        v->monitor = m;
        v->pantalla = mi.rcMonitor;
    }
    return TRUE;
}

static int crearVistas(void) {
    HINSTANCE yo = GetModuleHandleW(NULL);
    quitarVistas();
    if (pincel) DeleteObject(pincel);
    pincel = CreateSolidBrush(aRef(*fondo->color));

    if (enVentana) {
        nVistas = 1;
        memset(vistas, 0, sizeof *vistas);
        vistas->ventana = CreateWindowExW(0, L"FondosFondo", NOMBRE, WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, 1100, 700, NULL, NULL, yo, NULL);
        return vistas->ventana && prepararVista(vistas);
    }
    EnumDisplayMonitors(NULL, NULL, anotarMonitor, 0);
    for (int i = 0; i < nVistas; i++) {
        Vista *v = &vistas[i];
        /* Desde 24H2, Windows solo compone aquí ventanas con WS_EX_LAYERED */
        v->ventana = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"FondosFondo", NOMBRE, WS_POPUP,
                                     v->pantalla.left, v->pantalla.top, 1, 1, NULL, NULL, yo, NULL);
        if (!v->ventana) { quitarVistas(); return 0; }
        SetLayeredWindowAttributes(v->ventana, 0, 255, LWA_ALPHA);
        if (!pegarAlEscritorio(v) || !prepararVista(v)) { quitarVistas(); return 0; }
        InvalidateRect(v->ventana, NULL, FALSE);
    }
    return nVistas > 0;
}

/* El escritorio puede tardar en estar listo al arrancar Windows: se reintenta un minuto */
static void ponerFondo(void) {
    if (crearVistas()) { reintentos = 0; KillTimer(control, 1); return; }
    if (++reintentos <= 60) { SetTimer(control, 1, 1000, NULL); return; }
    KillTimer(control, 1);
    reintentos = 0;
    MessageBoxW(NULL, L"No he podido colocarme detrás de los iconos del escritorio.\n\n"
                      L"Prueba con: fondos.exe --ventana", NOMBRE, MB_ICONWARNING);
    DestroyWindow(control);
}

static void recargar(void) {
    leerAjustes();
    if (enVentana) {                                         /* misma ventana, contenido nuevo */
        DeleteObject(pincel);
        pincel = CreateSolidBrush(aRef(*fondo->color));
        olvidarGlifos();
        prepararVista(vistas);
        InvalidateRect(vistas->ventana, NULL, FALSE);
    }
    else ponerFondo();
}

/* -------------------------------- Pausa -------------------------------- */

/* ¿Hay alguna ventana que tape entero el monitor (maximizada o a pantalla completa)? */
static BOOL CALLBACK mirarTapado(HWND h, LPARAM p) {
    (void)p;
    RECT r;
    DWORD oculta = 0;
    wchar_t clase[32];
    if (!IsWindowVisible(h) || IsIconic(h)) return TRUE;
    LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
    if (ex & (WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW)) return TRUE;    /* capas flotantes */
    DwmGetWindowAttribute(h, DWMWA_CLOAKED, &oculta, sizeof oculta);
    if (oculta || !GetWindowRect(h, &r)) return TRUE;                                   /* otro escritorio virtual */
    GetClassNameW(h, clase, 32);
    if (!wcscmp(clase, L"Progman") || !wcscmp(clase, L"WorkerW") || !wcscmp(clase, L"Shell_TrayWnd")) return TRUE;
    for (int i = 0; i < nVistas; i++) {
        MONITORINFO mi = {0};
        mi.cbSize = sizeof mi;
        if (vistas[i].tapada || !GetMonitorInfoW(vistas[i].monitor, &mi)) continue;
        RECT t = mi.rcWork;
        if (r.left <= t.left && r.top <= t.top && r.right >= t.right && r.bottom >= t.bottom) vistas[i].tapada = 1;
    }
    return TRUE;
}

/* Devuelve si hay que dibujar en algún monitor */
static int seVe(void) {
    SYSTEM_POWER_STATUS s;
    int alguna = 0;
    if (pausado || bloqueado || !nVistas) return 0;
    if (enVentana) return !IsIconic(vistas->ventana);
    if (pausarConBateria && GetSystemPowerStatus(&s) && s.ACLineStatus == 0) return 0;
    for (int i = 0; i < nVistas; i++) vistas[i].tapada = 0;
    EnumWindows(mirarTapado, 0);
    for (int i = 0; i < nVistas; i++) alguna |= !vistas[i].tapada;
    return alguna;
}

/* ------------------------------ Icono y menú ------------------------------ */

static void icono(DWORD que) {
    NOTIFYICONDATAW n = {0};
    n.cbSize = sizeof n;
    n.hWnd = control;
    n.uID = 1;
    n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    n.uCallbackMessage = WM_ICONO;
    n.hIcon = LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(1));
    wcscpy(n.szTip, pausado ? L"Fondos ASCII (en pausa)" : NOMBRE);
    Shell_NotifyIconW(que, &n);
}

static int enInicio(void) {
    return RegGetValueW(HKEY_CURRENT_USER, CLAVE_INICIO, L"FondosASCII", RRF_RT_REG_SZ, NULL, NULL, NULL) == ERROR_SUCCESS;
}

static void cambiarInicio(void) {
    wchar_t r[MAX_PATH], v[MAX_PATH + 4];
    if (enInicio()) { RegDeleteKeyValueW(HKEY_CURRENT_USER, CLAVE_INICIO, L"FondosASCII"); return; }
    GetModuleFileNameW(NULL, r, MAX_PATH);
    int n = swprintf(v, MAX_PATH + 4, L"\"%ls\"", r);
    if (n <= 0) return;
    RegSetKeyValueW(HKEY_CURRENT_USER, CLAVE_INICIO, L"FondosASCII", REG_SZ, v, (DWORD)(n + 1) * sizeof(wchar_t));
    RegDeleteKeyValueW(HKEY_CURRENT_USER, CLAVE_INICIO, L"DonutASCII");      /* la primera versión, solo con el donut */
}

static void menu(void) {
    POINT p;
    HMENU m = CreatePopupMenu();
    for (int i = 0; i < N_FONDOS; i++)
        AppendMenuW(m, MF_STRING | (FONDOS[i] == fondo ? MF_CHECKED : 0), M_FONDO + i, FONDOS[i]->nombre);
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, M_PAUSA, pausado ? L"Continuar" : L"Pausar");
    AppendMenuW(m, MF_STRING, M_AJUSTES, L"Cambiar ajustes...");
    AppendMenuW(m, MF_STRING, M_DIAGNOSTICO, L"Diagnóstico de sensores...");
    AppendMenuW(m, MF_STRING | (enInicio() ? MF_CHECKED : 0), M_INICIO, L"Iniciar con Windows");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, M_SALIR, L"Salir");
    GetCursorPos(&p);
    SetForegroundWindow(control);                            /* sin esto el menú no se cierra al pulsar fuera */
    TrackPopupMenu(m, TPM_RIGHTBUTTON, p.x, p.y, 0, control, NULL);
    PostMessageW(control, WM_NULL, 0, 0);
    DestroyMenu(m);
}

static LRESULT CALLBACK procControl(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == avisoBarra && avisoBarra) {                     /* el Explorador se ha reiniciado */
        icono(NIM_ADD);
        ponerFondo();
        return 0;
    }
    switch (m) {
    case WM_ICONO:
        if (l == WM_RBUTTONUP || l == WM_LBUTTONUP) menu();
        return 0;
    case WM_COMMAND:
        if (LOWORD(w) >= M_FONDO && LOWORD(w) < M_FONDO + N_FONDOS) {
            quitarVistas();                                  /* antes de cambiar: suelta lo del fondo actual */
            fondo = FONDOS[LOWORD(w) - M_FONDO];
            guardarFondo();
            ponerFondo();
            return 0;
        }
        switch (LOWORD(w)) {
        case M_PAUSA: pausado = !pausado; icono(NIM_MODIFY); break;
        case M_AJUSTES: { wchar_t r[MAX_PATH + 16]; crearIni(); rutaIni(r); ShellExecuteW(NULL, L"open", L"notepad.exe", r, NULL, SW_SHOWNORMAL); break; }
        case M_RECARGAR: recargar(); break;
        case M_DIAGNOSTICO: diagnosticar(); break;
        case M_INICIO: cambiarInicio(); break;
        case M_SALIR: DestroyWindow(h); break;
        }
        return 0;
    case WM_TIMER: ponerFondo(); return 0;
    case WM_DISPLAYCHANGE: SetTimer(h, 1, 700, NULL); return 0;      /* cambio de resolución o de monitores */
    case WM_WTSSESSION_CHANGE:
        if (w == WTS_SESSION_LOCK) bloqueado = 1;
        if (w == WTS_SESSION_UNLOCK) bloqueado = 0;
        return 0;
    case WM_DESTROY:
        quitarVistas();
        icono(NIM_DELETE);
        WTSUnRegisterSessionNotification(h);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static LRESULT CALLBACK procFondo(HWND h, UINT m, WPARAM w, LPARAM l) {
    Vista *v = vistaDe(h);
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        if (v) repintar(v, dc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_SIZE:
        if (enVentana && v && w != SIZE_MINIMIZED) { prepararVista(v); InvalidateRect(h, NULL, FALSE); }
        return 0;
    case WM_DESTROY:
        if (enVentana && v) PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

/* -------------------------------- Bucle -------------------------------- */

static double segundos(void) {
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / f.QuadPart;
}

static int bucle(void) {
    HANDLE t = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!t) t = CreateWaitableTimerW(NULL, FALSE, NULL);
    double antes = segundos(), proximo = antes, revisar = 0, gasto = 0;
    int visible = 1, medidos = 0;
    for (;;) {
        MSG m;
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) { CloseHandle(t); return (int)m.wParam; }
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        double ahora = segundos(), espera;
        if (ahora >= revisar) {
            if (iniCambiado()) recargar();                   /* basta con guardar el .ini */
            visible = seVe();
            revisar = ahora + 0.5;
        }
        if (pausado || bloqueado) visible = 0;
        if (!visible) {
            antes = ahora;
            proximo = ahora;
            espera = 0.5;                                    /* dormido: solo mira si vuelve a verse */
        } else {
            if (ahora >= proximo) {
                float dt = (float)(ahora - antes < 0.25 ? ahora - antes : 0.25);
                reloj += dt;
                antes = ahora;
                for (int i = 0; i < nVistas; i++) if (!vistas[i].tapada) dibujarVista(&vistas[i], dt);
                proximo += 1 / *fondo->fps;
                if (proximo < ahora) proximo = ahora + 1 / *fondo->fps;
                gasto += segundos() - ahora;
                if (enVentana && ++medidos >= (int)*fondo->fps * 2) {
                    wchar_t s[96];
                    swprintf(s, 96, L"%ls: %.2f ms por fotograma", fondo->nombre, gasto * 1000 / medidos);
                    SetWindowTextW(vistas->ventana, s);
                    gasto = medidos = 0;
                }
            }
            espera = proximo - segundos();
        }
        if (espera > 0) {
            LARGE_INTEGER d;
            d.QuadPart = -(LONGLONG)(espera * 1e7);
            SetWaitableTimer(t, &d, 0, NULL, NULL, FALSE);
            MsgWaitForMultipleObjects(1, &t, FALSE, INFINITE, QS_ALLINPUT);
        }
    }
}

int WINAPI wWinMain(HINSTANCE yo, HINSTANCE x, PWSTR args, int modo) {
    (void)x; (void)modo;
    enVentana = args && wcsstr(args, L"--ventana") != NULL;
    demo = args && wcsstr(args, L"--demo") != NULL;
    HANDLE unico = CreateMutexW(NULL, FALSE, enVentana ? L"FondosASCIIVentana" : L"FondosASCIIFondo");
    if (unico && GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxW(NULL, L"Ya está en marcha: busca su icono junto al reloj.", NOMBRE, MB_ICONINFORMATION);
        return 0;
    }
    iniCambiado();
    leerAjustes();
    fondo = fondoGuardado();
    if (!fondo) fondo = FONDOS[0];
    for (int i = 0; i < N_FONDOS; i++) {                     /* nombre de un fondo en la línea de órdenes */
        wchar_t id[32];
        MultiByteToWideChar(CP_UTF8, 0, FONDOS[i]->id, -1, id, 32);
        if (args && wcsstr(args, id)) fondo = FONDOS[i];
    }
    if (!enVentana) guardarFondo();

    WNDCLASSW c = {0};
    c.hInstance = yo;
    c.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    c.hIcon = LoadIconW(yo, MAKEINTRESOURCEW(1));
    c.lpfnWndProc = procFondo;
    c.lpszClassName = L"FondosFondo";
    RegisterClassW(&c);
    c.lpfnWndProc = procControl;
    c.lpszClassName = L"FondosControl";
    RegisterClassW(&c);

    if (enVentana) {
        if (!crearVistas()) return 1;
    } else {
        avisoBarra = RegisterWindowMessageW(L"TaskbarCreated");
        control = CreateWindowExW(WS_EX_TOOLWINDOW, L"FondosControl", NOMBRE, WS_POPUP, 0, 0, 0, 0, NULL, NULL, yo, NULL);
        if (!control) return 1;
        WTSRegisterSessionNotification(control, NOTIFY_FOR_THIS_SESSION);
        icono(NIM_ADD);
        ponerFondo();
    }
    int r = bucle();
    if (unico) CloseHandle(unico);
    return r;
}
