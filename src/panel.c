/* Reloj con datos del PC. Dos vistas (columna y cabina) hechas con las mismas piezas:
 *   lista del .ini  ->  piezas (dato + forma)  ->  colocar  ->  pintar */
#include "datos.h"
#include <wctype.h>

#define MAX_PIEZAS 16                   /* por zona */
#define NT 12                           /* tonos de cada color */
enum { F_GRAFICA, F_LINEA, F_BARRA, F_CIFRA, F_TEXTO, F_NUCLEOS, N_FORMAS };
enum { Z_IZQUIERDA, Z_DERECHA, Z_ABAJO, N_ZONAS };
static const wchar_t *const FORMAS[N_FORMAS] = {L"grafica", L"linea", L"barra", L"cifra", L"texto", L"nucleos"};

/* ------------------------------- Ajustes ------------------------------- */

static CfgDatos cfgDatos;
enum { C_CPU, C_GPU, C_TEMP, C_RAM, C_BAJADA, C_SUBIDA, C_PING, C_DISCO, C_BATERIA, C_ENCENDIDO, C_AVISO, C_TEXTO, N_COLORES };
static int colores[N_COLORES];

const Ajuste AJUSTES_DATOS[] = {
    {"cada", 'f', &cfgDatos.cada, "1", 0.5f, 60},
    {"unidad", 't', cfgDatos.unidad, "C", 0, 0},
    {"ping", 'm', cfgDatos.ping, "1.1.1.1", 0, 0},
    {"avisoUso", 'f', &cfgDatos.avisoUso, "95", 1, 101},
    {"avisoTemp", 'f', &cfgDatos.avisoTemp, "80", 20, 200},
    {"avisoBateria", 'f', &cfgDatos.avisoBateria, "15", 0, 100},
    {"colorCpu", 'c', &colores[C_CPU], "#ff9646", 0, 0},
    {"colorGpu", 'c', &colores[C_GPU], "#ba8cff", 0, 0},
    {"colorTemp", 'c', &colores[C_TEMP], "#ff6e8c", 0, 0},
    {"colorRam", 'c', &colores[C_RAM], "#60beff", 0, 0},
    {"colorBajada", 'c', &colores[C_BAJADA], "#6eec96", 0, 0},
    {"colorSubida", 'c', &colores[C_SUBIDA], "#3cc8b4", 0, 0},
    {"colorPing", 'c', &colores[C_PING], "#a0dc5a", 0, 0},
    {"colorDisco", 'c', &colores[C_DISCO], "#fad260", 0, 0},
    {"colorBateria", 'c', &colores[C_BATERIA], "#ff78c8", 0, 0},
    {"colorEncendido", 'c', &colores[C_ENCENDIDO], "#b4c8c8", 0, 0},
    {"colorAviso", 'c', &colores[C_AVISO], "#ff3228", 0, 0},
    {"colorTexto", 'c', &colores[C_TEXTO], "#7c9090", 0, 0},
    {0}
};

static const struct { const wchar_t *id, *titulo; int color, forma; } DATOS[N_DATOS] = {
    [D_CPU] = {L"cpu", L"CPU", C_CPU, F_GRAFICA},
    [D_NUCLEOS] = {L"nucleos", L"NÚCLEOS", C_CPU, F_NUCLEOS},
    [D_RAM] = {L"ram", L"RAM", C_RAM, F_BARRA},
    [D_GPU] = {L"gpu", L"GPU", C_GPU, F_GRAFICA},
    [D_VRAM] = {L"vram", L"VRAM", C_GPU, F_BARRA},
    [D_TEMPGPU] = {L"tempgpu", L"TEMP GPU", C_TEMP, F_LINEA},
    [D_SENSOR] = {L"sensor", L"SENSOR", C_TEMP, F_LINEA},
    [D_BAJADA] = {L"bajada", L"BAJADA", C_BAJADA, F_GRAFICA},
    [D_SUBIDA] = {L"subida", L"SUBIDA", C_SUBIDA, F_GRAFICA},
    [D_PING] = {L"ping", L"PING", C_PING, F_LINEA},
    [D_DISCO] = {L"disco", L"DISCO", C_DISCO, F_BARRA},
    [D_BATERIA] = {L"bateria", L"BATERÍA", C_BATERIA, F_BARRA},
    [D_ENCENDIDO] = {L"encendido", L"ENCENDIDO", C_ENCENDIDO, F_TEXTO},
};

typedef struct {
    float fps, filas, ancho, altoGrafica, margen, margenAbajo;
    int reloj, fondo;
    wchar_t zona[N_ZONAS][MAX_LISTA + 1], lado[MAX_LETRAS + 1];
} CfgVista;

static CfgVista columna, cabina;

static const Ajuste AJUSTES_COLUMNA[] = {
    {"piezas", 'm', columna.zona[Z_DERECHA], "cpu:grafica, gpu:grafica, bajada:grafica, tempgpu:barra, ram:barra, disco:barra, bateria:barra", 0, 0},
    {"lado", 't', columna.lado, "derecha", 0, 0},
    {"ancho", 'f', &columna.ancho, "0.32", 0.15f, 1},
    {"reloj", 'b', &columna.reloj, "1", 0, 0},
    {"altoGrafica", 'f', &columna.altoGrafica, "7", 2, 40},
    {"margen", 'f', &columna.margen, "5", 0, 200},
    {"margenAbajo", 'f', &columna.margenAbajo, "5", 0, 60},
    {"filas", 'f', &columna.filas, "70", 40, 200},
    {"fps", 'f', &columna.fps, "24", 1, 60},
    {"fondo", 'c', &columna.fondo, "#070b0c", 0, 0},
    {0}
};

static const Ajuste AJUSTES_CABINA[] = {
    {"izquierda", 'm', cabina.zona[Z_IZQUIERDA], "cpu:grafica, gpu:grafica, ram:grafica", 0, 0},
    {"derecha", 'm', cabina.zona[Z_DERECHA], "bajada:grafica, subida:grafica, ping:texto, sensor:linea", 0, 0},
    {"abajo", 'm', cabina.zona[Z_ABAJO], "nucleos:nucleos, disco:barra, bateria:barra", 0, 0},
    {"ancho", 'f', &cabina.ancho, "0.21", 0.1f, 0.4f},
    {"reloj", 'b', &cabina.reloj, "1", 0, 0},
    {"altoGrafica", 'f', &cabina.altoGrafica, "10", 2, 40},
    {"margen", 'f', &cabina.margen, "4", 0, 200},
    {"margenAbajo", 'f', &cabina.margenAbajo, "30", 0, 60},
    {"filas", 'f', &cabina.filas, "90", 40, 200},
    {"fps", 'f', &cabina.fps, "24", 1, 60},
    {"fondo", 'c', &cabina.fondo, "#070b0c", 0, 0},
    {0}
};

/* -------------------------------- Piezas -------------------------------- */

typedef struct {
    int dato, forma;                    /* dato -1: nombre que no existe */
    int c, f, w, h;                     /* sitio; h = alto de la gráfica */
    int puesta;
    float suave, tope, cambio;          /* barra que se desliza, escala, y tiempo desde el último cambio */
    wchar_t texto[32], antes[32], mal[24];
} Pieza;

typedef struct { int c, f, w, h; } Caja;

typedef struct {
    const CfgVista *v;
    Rejilla *g;                         /* solo durante avanzar */
    void *reloj;
    Pieza p[N_ZONAS][MAX_PIEZAS];
    int n[N_ZONAS];
    Caja caja[N_ZONAS];
    Datos d;
    unsigned hay;                       /* qué datos había al colocar */
    int tono[N_COLORES][NT], eje;
    float t;
} Panel;

static void leerLista(Panel *p, int z) {
    wchar_t t[MAX_LISTA + 2] = {0};     /* con dos ceros al final */
    wcscpy(t, p->v->zona[z]);
    for (wchar_t *k = t + wcsspn(t, L", \t"), *sig; *k && p->n[z] < MAX_PIEZAS; k = sig + wcsspn(sig, L", \t")) {
        sig = k + wcscspn(k, L", \t");
        *sig++ = 0;
        Pieza *q = &p->p[z][p->n[z]++];
        wchar_t *forma = wcschr(k, L':');
        if (forma) *forma++ = 0;
        q->dato = -1;
        q->cambio = 9;
        for (int i = 0; i < N_DATOS; i++) if (!_wcsicmp(k, DATOS[i].id)) { q->dato = i; q->forma = DATOS[i].forma; }
        if (q->dato < 0) { swprintf(q->mal, 24, L"%.20ls", k); q->forma = F_TEXTO; continue; }
        if (forma && *forma) {
            int cual = -1;
            for (int i = 0; i < N_FORMAS; i++) if (!_wcsicmp(forma, FORMAS[i])) cual = i;
            if (cual < 0) { q->dato = -1; q->forma = F_TEXTO; swprintf(q->mal, 24, L"%.20ls", forma); continue; }
            q->forma = cual;
        }
        if (q->forma == F_NUCLEOS && q->dato != D_NUCLEOS) q->forma = F_GRAFICA;
        if (q->dato == D_ENCENDIDO && q->forma != F_CIFRA) q->forma = F_TEXTO;     /* no tiene escala */
    }
}

static int flexible(const Pieza *q) { return q->forma == F_GRAFICA || q->forma == F_LINEA || q->forma == F_NUCLEOS; }
static int altoFijo(const Pieza *q, int w) {
    switch (q->forma) {
    case F_TEXTO: return 1;
    case F_BARRA: return w >= 50 ? 1 : 2;
    case F_CIFRA: return 8;
    }
    return 3;                           /* título, eje y detalle; la gráfica va aparte */
}
static int hueco(const Pieza *q) { return q->forma == F_TEXTO || q->forma == F_BARRA ? 1 : 2; }

/* Apila las piezas de una zona. Las gráficas se reparten lo que sobra; si no cabe todo, caen las últimas */
static void apilar(Panel *p, int z) {
    const Caja k = p->caja[z];
    Pieza *q = p->p[z];
    int n = p->n[z], flex, fijo, h = 0;
    for (int i = 0; i < n; i++) q[i].puesta = 0;
    for (; n > 0; n--) {
        flex = fijo = 0;
        for (int i = 0, ult = -1; i < n; i++) {
            if (q[i].dato >= 0 && !p->d.d[q[i].dato].hay) continue;
            if (ult >= 0) fijo += hueco(&q[ult]);
            fijo += altoFijo(&q[i], k.w);
            flex += flexible(&q[i]);
            ult = i;
        }
        h = flex ? (k.h - fijo) / flex : 0;
        if (flex ? h >= 2 : fijo <= k.h) break;
    }
    if (h > (int)p->v->altoGrafica) h = (int)p->v->altoGrafica;
    int f = k.f;
    for (int i = 0; i < n; i++) {
        if (q[i].dato >= 0 && !p->d.d[q[i].dato].hay) continue;
        q[i].puesta = 1;
        q[i].c = k.c; q[i].f = f; q[i].w = k.w; q[i].h = h;
        f += altoFijo(&q[i], k.w) + (flexible(&q[i]) ? h : 0) + hueco(&q[i]);
    }
}

/* Lo mismo, pero una al lado de otra */
static void alinear(Panel *p, int z) {
    const Caja k = p->caja[z];
    int n = 0, i = 0, caben = (k.w + 4) / 26;
    for (int j = 0; j < p->n[z]; j++) {
        Pieza *q = &p->p[z][j];
        q->puesta = (q->dato < 0 || p->d.d[q->dato].hay) && n < caben;
        n += q->puesta;
    }
    if (!n) return;
    const int w = (k.w - 4 * (n - 1)) / n;
    for (int j = 0; j < p->n[z]; j++) {
        Pieza *q = &p->p[z][j];
        if (!q->puesta) continue;
        q->c = k.c + i++ * (w + 4);
        q->w = w;
        q->h = k.h - 3;
        q->f = k.f + (flexible(q) ? 0 : (k.h - altoFijo(q, w)) / 2);
    }
}

static void colocar(Panel *p) {
    p->hay = 0;
    for (int i = 0; i < N_DATOS; i++) if (p->d.d[i].hay) p->hay |= 1u << i;
    apilar(p, Z_IZQUIERDA);
    apilar(p, Z_DERECHA);
    alinear(p, Z_ABAJO);
}

/* -------------------------------- Pintar -------------------------------- */

static void pon(Panel *p, int c, int f, wchar_t l, int color) {
    Rejilla *g = p->g;
    if (c >= 0 && c < g->cols && f >= 0 && f < g->filas) g->celdas[f * g->cols + c] = (int16_t)glifo(l, color);
}

static int tono(const Panel *p, int color, float t) { return p->tono[color][(int)(limitar(t, 0, 1) * (NT - 1) + 0.5f)]; }

static unsigned revuelto(unsigned x) { x ^= x >> 15; x *= 0x2c1b3c6d; x ^= x >> 12; x *= 0x297a2d39; return x ^ x >> 15; }

static int texto(Panel *p, int c, int f, int max, const wchar_t *s, int color) {
    int n = 0;
    for (; s[n] && n < max; n++) if (s[n] != L' ') pon(p, c + n, f, s[n], color);
    return n;
}

/* Las cifras que cambian pasan un momento por letras al azar */
static void valor(Panel *p, const Pieza *q, int der, int f, int max, int color) {
    const int n = (int)wcslen(q->texto), m = (int)wcslen(q->antes);
    for (int i = 0; i < n && i < max; i++) {
        wchar_t l = q->texto[n - 1 - i];
        int otra = i >= m || q->antes[m - 1 - i] != l;
        if (l == L' ') continue;
        if (otra && q->cambio < 0.12f + 0.05f * i) l = L"0123456789#%&*"[revuelto((unsigned)(p->t * 24) * 31 + (unsigned)(i + f * 64)) % 14];
        pon(p, der - 1 - i, f, l, color);
    }
}

static void titulo(Panel *p, const Pieza *q, int color, int conValor) {
    wchar_t t[32];
    swprintf(t, 32, q->dato == D_DISCO ? L"%ls %lc" : L"%ls", DATOS[q->dato].titulo, towupper(cfgDatos.unidad[0]));
    int n = texto(p, q->c, q->f, q->w, t, tono(p, color, 1)), v = conValor ? (int)wcslen(q->texto) : 0;
    if (v > q->w - n - 1) v = q->w - n - 1;
    if (v > 0) valor(p, q, q->c + q->w, q->f, v, tono(p, color, 1));
    for (int c = q->c + n + 1; c < q->c + q->w - v - (v > 0); c++) pon(p, c, q->f, L'.', p->eje);
}

/* Altura (0-1) de una lectura: en red y ping la escala se adapta a lo que se ve */
static float aEscala(const Pieza *q, float v) {
    switch (q->dato) {
    case D_TEMPGPU: case D_SENSOR: return limitar((v - 20) / 80, 0, 1);
    case D_BAJADA: case D_SUBIDA: case D_PING: return limitar(v / q->tope, 0, 1);
    }
    return limitar(v, 0, 1);
}

static void ajustarEscala(const Panel *p, Pieza *q, int w, float dt) {
    const Dato *d = &p->d.d[q->dato];
    float max = q->dato == D_PING ? 40 : 100 * 1024.0f;
    for (int i = d->n > w ? d->n - w : 0; i < d->n; i++) if (d->historia[i] > max) max = d->historia[i];
    max *= 1.1f;
    q->tope = q->tope <= 0 ? max : q->tope + (max - q->tope) * limitar(dt * 5, 0, 1);
}

static void grafica(Panel *p, const Pieza *q, int c0, int f0, int w, int h, int color) {
    static const wchar_t RELLENO[] = L":=+*", CRESTA[] = L"#%8@", PUNTA[] = L".-=+*";
    const Dato *d = &p->d.d[q->dato];
    for (int i = 0; i < w; i++) {
        const int j = d->n - w + i;     /* la última lectura, pegada a la derecha */
        if (j < 0) continue;
        const float a = aEscala(q, d->historia[j]) * h;
        const unsigned quien = (unsigned)(p->d.version - w + i);     /* cada columna conserva sus letras al desplazarse */
        for (int y = 0; y < h; y++) {
            const float resto = a - y, luz = 0.12f + 0.55f * y / h;
            if (resto >= 1) {
                int cresta = resto < 2.2f;
                pon(p, c0 + i, f0 + h - 1 - y, cresta ? CRESTA[revuelto(quien * 57 + y) & 3] : RELLENO[(int)limitar(4.0f * y / h, 0, 3)],
                    tono(p, color, luz + (cresta ? 0.33f : 0)));
            } else if (resto > 0.05f || !y) pon(p, c0 + i, f0 + h - 1 - y, PUNTA[(int)limitar(resto * 5, 0, 4)], tono(p, color, 0.9f));
        }
    }
}

static void linea(Panel *p, const Pieza *q, int c0, int f0, int w, int h, int color) {
    const Dato *d = &p->d.d[q->dato];
    int antes = -1;
    for (int i = 0; i < w; i++) {
        const int j = d->n - w + i;
        if (j < 0) continue;
        const int y = (int)((1 - aEscala(q, d->historia[j])) * (h - 1) + 0.5f);
        if (antes >= 0) for (int k = (antes < y ? antes : y) + 1; k < (antes > y ? antes : y); k++) pon(p, c0 + i, f0 + k, L'|', tono(p, color, 0.5f));
        for (int k = y + 1; k < h; k++) if ((k + p->d.version + i) % 3 == 0 && k > antes) pon(p, c0 + i, f0 + k, L'.', tono(p, color, 0.12f));
        pon(p, c0 + i, f0 + y, i == w - 1 ? L'@' : antes < 0 || antes == y ? L'=' : L'*', tono(p, color, 0.55f + 0.45f * i / w));
        antes = y;
    }
}

static void eje(Panel *p, int c, int f, int w) {
    for (int i = 0; i < w; i++) pon(p, c + i, f, (w - 1 - i) % 10 ? L'-' : L'+', p->eje);
}

static void barra(Panel *p, int c, int f, int w, float v, int color) {
    if (w < 4) return;
    pon(p, c, f, L'[', p->tono[C_TEXTO][NT - 1]);
    pon(p, c + w - 1, f, L']', p->tono[C_TEXTO][NT - 1]);
    const float lleno = v * (w - 2);
    for (int i = 0; i < w - 2; i++) {
        const float x = lleno - i;
        if (x > 0.15f) pon(p, c + 1 + i, f, x >= 1 ? L'#' : L"-=+*"[(int)limitar(x * 4, 0, 3)], tono(p, color, 0.3f + 0.7f * i / (w - 2)));
        else pon(p, c + 1 + i, f, L'.', p->eje);
    }
}

/* Cifras de 3x5 puntos; cada punto son dos letras */
static int puntos(wchar_t l, uint16_t *q) {
    static const struct { wchar_t l; uint16_t q; int w; } P[] = {
        {L'0', 075557, 3}, {L'1', 026227, 3}, {L'2', 071747, 3}, {L'3', 071717, 3}, {L'4', 055711, 3}, {L'5', 074717, 3},
        {L'6', 074757, 3}, {L'7', 071122, 3}, {L'8', 075757, 3}, {L'9', 075717, 3}, {L'%', 051245, 3}, {L'-', 000700, 3},
        {L'\u00B0', 075700, 3}, {L',', 000024, 2},
    };
    for (size_t i = 0; i < sizeof P / sizeof *P; i++) if (P[i].l == l) { *q = P[i].q; return P[i].w; }
    *q = 0;
    return 1;
}

static int cifra(Panel *p, const Pieza *q, int max, const wchar_t *s, int color) {
    int c = q->c;
    for (int i = 0; s[i]; i++) {
        uint16_t b;
        const int w = puntos(s[i], &b);
        if (c + w * 2 > q->c + max) break;
        for (int y = 0; y < 5; y++) for (int x = 0; x < w * 2; x++) {
            if (!(b >> ((4 - y) * 3 + 2 - x / 2) & 1)) continue;
            unsigned r = revuelto((unsigned)(c + x + y * 200) + (q->cambio < 0.25f ? (unsigned)(p->t * 20) * 977 : 0));
            if (q->cambio < 0.25f && r % 3 == 0) pon(p, c + x, q->f + 2 + y, L".:*o"[r >> 8 & 3], tono(p, color, 0.5f));
            else pon(p, c + x, q->f + 2 + y, L"#%@8"[r >> 4 & 3], tono(p, color, 1 - 0.12f * y));
        }
        c += w * 2 + 2;
    }
    return c - q->c;
}

static void nucleos(Panel *p, const Pieza *q, int color) {
    static float suave[MAX_NUCLEOS];
    const int n = p->d.nNucleos;
    if (!n) return;
    const int grupo = (n * 2 + q->w - 1) / q->w, m = (n + grupo - 1) / grupo, paso = q->w / m;       /* si no caben, de dos en dos */
    const int ancho = paso > 2 ? paso - 1 : 1, x0 = q->c + (q->w - paso * m + paso - ancho) / 2;
    for (int i = 0; i < m; i++) {
        float v = 0;
        for (int j = i * grupo; j < (i + 1) * grupo && j < n; j++) if (p->d.nucleos[j] > v) v = p->d.nucleos[j];
        suave[i] += (v - suave[i]) * 0.2f;
        const float a = suave[i] * q->h;
        for (int y = 0; y < q->h; y++) for (int x = 0; x < ancho; x++) {
            const float resto = a - y;
            if (resto >= 1) pon(p, x0 + i * paso + x, q->f + q->h - y, L'#', tono(p, color, 0.25f + 0.75f * y / q->h));
            else if (resto > 0.1f || !y) pon(p, x0 + i * paso + x, q->f + q->h - y, L".-=+*"[(int)limitar(resto * 5, 0, 4)], tono(p, color, 0.6f));
        }
    }
}

static void pintarPieza(Panel *p, Pieza *q, float dt) {
    if (q->dato < 0) {
        wchar_t t[48];
        swprintf(t, 48, L"NO CONOZCO \"%ls\"", q->mal);
        texto(p, q->c, q->f, q->w, t, tono(p, C_AVISO, 1));
        return;
    }
    const Dato *d = &p->d.d[q->dato];
    const int color = d->aviso ? C_AVISO : DATOS[q->dato].color, gris = p->tono[C_TEXTO][NT - 1];
    const wchar_t *nuevo = d->texto;
    if (wcscmp(q->texto, nuevo)) { wcscpy(q->antes, q->texto); wcscpy(q->texto, nuevo); q->cambio = 0; }
    q->cambio += dt;
    q->suave += ((d->valor > 0 ? d->valor : 0) - q->suave) * limitar(dt * 6, 0, 1);
    const int red = q->dato == D_BAJADA || q->dato == D_SUBIDA;

    switch (q->forma) {
    case F_TEXTO: titulo(p, q, color, 1); return;
    case F_BARRA: {
        float v = q->suave;
        if (red) { ajustarEscala(p, q, 60, dt); v = d->n ? aEscala(q, d->historia[d->n - 1]) : 0; }
        if (altoFijo(q, q->w) == 2) { titulo(p, q, color, 1); barra(p, q->c, q->f + 1, q->w, v, color); return; }
        wchar_t t[32];
        swprintf(t, 32, q->dato == D_DISCO ? L"%ls %lc" : L"%ls", DATOS[q->dato].titulo, towupper(cfgDatos.unidad[0]));
        texto(p, q->c, q->f, 9, t, tono(p, color, 1));
        /* A la derecha, el detalle si lo hay: "11,4 / 16 GB" dice más que el tanto por ciento */
        const wchar_t *s = q->dato == D_RAM || q->dato == D_VRAM || q->dato == D_DISCO ? d->extra : d->texto;
        const int n = (int)wcslen(s) < 16 ? (int)wcslen(s) : 16;
        barra(p, q->c + 10, q->f, q->w - 27, v, color);
        texto(p, q->c + q->w - n, q->f, 16, s, gris);
        return;
    }
    case F_CIFRA: {
        titulo(p, q, color, 0);
        const wchar_t *u = wcschr(d->texto, L' ');
        if ((red || q->dato == D_PING) && u) { int n = (int)wcslen(u); texto(p, q->c + q->w - n, q->f, n, u, tono(p, color, 1)); }
        const int usado = cifra(p, q, q->w, d->corto, color), libre = q->w - usado - 2;
        if (d->n && libre >= 8) {       /* si sobra sitio, su gráfica al lado */
            ajustarEscala(p, q, libre, dt);
            grafica(p, q, q->c + q->w - libre, q->f + 2, libre, 5, color);
        }
        texto(p, q->c, q->f + 7, q->w, d->extra, gris);
        return;
    }
    }
    titulo(p, q, color, 1);
    if (q->forma == F_NUCLEOS) nucleos(p, q, color);
    else {
        ajustarEscala(p, q, q->w, dt);
        (q->forma == F_LINEA ? linea : grafica)(p, q, q->c, q->f + 1, q->w, q->h, color);
    }
    eje(p, q->c, q->f + q->h + 1, q->w);
    int n = texto(p, q->c, q->f + q->h + 2, q->w, d->extra, gris);
    if (red) {                          /* cuánto vale lo más alto de la gráfica */
        wchar_t t[24], s[40];
        datosTamano(t, 24, q->tope);
        swprintf(s, 40, L"TOPE %ls/s", t);
        const int m = (int)wcslen(s);
        if (n + m + 2 <= q->w) texto(p, q->c + q->w - m, q->f + q->h + 2, m, s, p->tono[C_TEXTO][NT / 2]);
    }
}

/* -------------------------------- Vistas -------------------------------- */

static void soltar(void *e) {
    Panel *p = e;
    if (!p) return;
    relojSoltar(p->reloj);
    free(p);
}

/* Mete el reloj en una caja: los números, los segundos y la fecha. Devuelve las filas que ocupa */
static int ponerReloj(Panel *p, const Rejilla *g, Caja k, int centrado) {
    CfgReloj c = cfgReloj;
    const int pie = (c.segundos ? 2 : 0) + (c.fecha ? 2 : 0) + 1;
    float alto = k.w * 0.6f * 0.92f / 2.86f * 0.72f;                /* lo que da el ancho... */
    const int tope = centrado ? k.h * 6 / 10 : k.h / 3;
    if (alto > tope - pie) alto = (float)(tope - pie);              /* ...y lo que da el alto */
    if (alto < 4) alto = 4;
    const float y0 = (float)(k.f + (centrado ? (int)(k.h - alto - pie) / 2 : 0));
    c.tamano = alto / g->filas;
    c.centroX = (k.c + k.w / 2.0f) / g->cols;
    c.centroY = (y0 + alto / 2) / g->filas;
    c.anchoTexto = k.w;
    c.sepSegundos = 2;
    c.sepFecha = c.segundos ? 2 : 1;
    p->reloj = relojCrear(g, &c);
    return (int)ceilf(alto) + pie + 1;
}

static Panel *nuevo(const CfgVista *v) {
    Panel *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    p->v = v;
    for (int c = 0; c < N_COLORES; c++) for (int i = 0; i < NT; i++) {
        float t = (float)i / (NT - 1);
        p->tono[c][i] = t < 0.75f ? mezclar(v->fondo, colores[c], 0.22f + 0.78f * t / 0.75f) : mezclar(colores[c], 0xffffff, (t - 0.75f) * (c == C_TEXTO ? 0 : 1.2f));
    }
    p->eje = mezclar(v->fondo, colores[C_TEXTO], 0.42f);
    for (int z = 0; z < N_ZONAS; z++) leerLista(p, z);
    datosUsar(&cfgDatos);
    return p;
}

static void *crearColumna(const Rejilla *g) {
    Panel *p = nuevo(&columna);
    if (!p) return NULL;
    const int m = (int)columna.margen;
    int w = (int)(g->cols * columna.ancho);
    if (w < 60) w = 60;
    if (w > g->cols - m - 1) w = g->cols - m - 1;
    if (w < 20) w = 20;
    Caja k = {_wcsicmp(columna.lado, L"izquierda") ? g->cols - m - w : m, 3, w, g->filas - 3 - (int)columna.margenAbajo};
    if (columna.reloj) {
        int n = ponerReloj(p, g, k, 0) + 1;
        if (!p->reloj) { soltar(p); return NULL; }
        k.f += n; k.h -= n;
    }
    p->caja[Z_DERECHA] = k;
    return p;
}

static void *crearCabina(const Rejilla *g) {
    Panel *p = nuevo(&cabina);
    if (!p) return NULL;
    const int m = (int)cabina.margen, alto = g->filas - 3 - (int)cabina.margenAbajo;
    int w = (int)(g->cols * cabina.ancho);
    if (w < 28) w = 28;
    const int wi = p->n[Z_IZQUIERDA] ? w : 0, wd = p->n[Z_DERECHA] ? w : 0;
    Caja centro = {m + wi + (wi ? 5 : 0), 3, 0, alto};
    centro.w = g->cols - m - wd - (wd ? 5 : 0) - centro.c;
    /* Lo de abajo: alto si lleva alguna gráfica, bajo si son solo barras */
    int ha = 0;
    for (int i = 0; i < p->n[Z_ABAJO]; i++) {
        const Pieza *q = &p->p[Z_ABAJO][i];
        int h = altoFijo(q, 30) + (flexible(q) ? 5 : 0);
        if (h > ha) ha = h;
    }
    if (centro.w >= 64) {
        p->caja[Z_IZQUIERDA] = (Caja){m, 3, wi, alto};
        p->caja[Z_DERECHA] = (Caja){g->cols - m - wd, 3, wd, alto};
        p->caja[Z_ABAJO] = (Caja){centro.c, 3 + alto - ha, centro.w, ha};
        centro.h -= ha + (ha ? 2 : 0);
    } else {                            /* pantalla vertical: el reloj arriba y los laterales debajo */
        const int total = g->cols - 2 * m, mitad = wi && wd ? (total - 5) / 2 : total, hr = cabina.reloj ? alto / 3 : 0;
        centro = (Caja){m, 3, total, hr};
        p->caja[Z_ABAJO] = (Caja){m, 3 + alto - ha, total, ha};
        const Caja lat = {m, 3 + hr, mitad, alto - hr - ha - (ha ? 2 : 0)};
        p->caja[Z_IZQUIERDA] = p->caja[Z_DERECHA] = lat;
        if (wi) p->caja[Z_DERECHA].c = m + total - mitad;
    }
    if (cabina.reloj) {
        ponerReloj(p, g, centro, 1);
        if (!p->reloj) { soltar(p); return NULL; }
    }
    return p;
}

static void avanzar(void *e, Rejilla *g, float dt, double t) {
    Panel *p = e;
    unsigned hay = 0;
    (void)t;
    p->g = g;
    p->t += dt;
    if (p->reloj) relojAvanzar(p->reloj, g, dt);
    datosCopiar(&p->d);
    if (p->d.version < 2) return;       /* el uso se mide entre dos lecturas */
    for (int i = 0; i < N_DATOS; i++) if (p->d.d[i].hay) hay |= 1u << i;
    if (hay != p->hay) colocar(p);
    for (int z = 0; z < N_ZONAS; z++) for (int i = 0; i < p->n[z]; i++) if (p->p[z][i].puesta) pintarPieza(p, &p->p[z][i], dt);
}

const Fondo COLUMNA = {"columna", L"Reloj con datos: columna", AJUSTES_COLUMNA, &columna.fps, &columna.filas, &columna.fondo, NULL, crearColumna, avanzar, soltar};
const Fondo CABINA = {"cabina", L"Reloj con datos: cabina", AJUSTES_CABINA, &cabina.fps, &cabina.filas, &cabina.fondo, NULL, crearCabina, avanzar, soltar};

void diagnosticar(void) { datosUsar(&cfgDatos); datosDiagnostico(); }
