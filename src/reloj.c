/* Reloj de dígitos hechos de granos, que el viento deshace y recompone cada minuto */
#include "nucleo.h"

#define ANCHO 0.6f                      /* una columna mide 0.6 filas */
#define NC 24                           /* niveles de color */
static const char LLENO[] = "#%@&8$";   /* granos del interior de los números */
static const char BORDE[] = ".:-=+*";   /* bordes, según lo cubierta que esté la celda */
static const char VUELO[] = ".,:*o";    /* granos sueltos, según su velocidad */
#define NL 6
#define NV 5
enum { QUIETO, ESPERA, SUELTO, VUELVE, CAE };

CfgReloj cfgReloj;

static const Ajuste AJUSTES[] = {
    {"fps", 'f', &cfgReloj.fps, "24", 1, 60},
    {"filas", 'f', &cfgReloj.filas, "90", 20, 200},
    {"tamano", 'f', &cfgReloj.tamano, "0.4", 0.05f, 0.9f},
    {"centroX", 'f', &cfgReloj.centroX, "0.5", 0, 1},
    {"centroY", 'f', &cfgReloj.centroY, "0.46", 0, 1},
    {"formato24", 'b', &cfgReloj.h24, "1", 0, 0},
    {"fecha", 'b', &cfgReloj.fecha, "1", 0, 0},
    {"segundos", 'b', &cfgReloj.segundos, "1", 0, 0},
    {"viento", 'f', &cfgReloj.viento, "1", 0, 5},
    {"granosSueltos", 'f', &cfgReloj.sueltos, "5", 0, 200},
    {"idioma", 't', cfgReloj.idioma, "es-ES", 0, 0},
    {"letra", 't', cfgReloj.letra, "Segoe UI", 0, 0},
    {"fondo", 'c', &cfgReloj.fondo, "#070b0c", 0, 0},
    {"color1", 'c', &cfgReloj.color[0], "#163a3a", 0, 0},
    {"color2", 'c', &cfgReloj.color[1], "#2a8a7e", 0, 0},
    {"color3", 'c', &cfgReloj.color[2], "#92debe", 0, 0},
    {"color4", 'c', &cfgReloj.color[3], "#fafae6", 0, 0},
    {0}
};

typedef struct { float x, y, vx, vy, luz, t, libre, k, tx, ty, v; uint8_t e, l, sobra; } Grano;
typedef struct { int16_t c, f; float v; } Punto;
typedef struct { Punto *p; int n; } Forma;
typedef struct { int col, fila, signo, n, cabe; Grano *g; } Hueco;
typedef struct { float x, y, v, f; } Mota;

typedef struct {
    CfgReloj cfg;
    Forma formas[11];                   /* 0-9 y los dos puntos */
    Hueco huecos[5];                    /* H H : M M */
    Mota *polvo;
    int nPolvo, ultimoSegundo;
    float reloj, brisa, chispa, altoD, y0;
    int16_t gLleno[NL][NC], gBorde[NL][NC], gVuelo[NV][NC], gMarca[3];
    wchar_t texto[96];                  /* fecha ya escrita: se rehace una vez por segundo */
    int16_t gTexto[128];
    wchar_t abecedario[128];
    int nTexto;
} Reloj;

static int alAzar(int n) { int i = (int)azar(0, (float)n); return i < n ? i : n - 1; }

void relojSoltar(void *e) {
    Reloj *r = e;
    if (!r) return;
    for (int i = 0; i < 11; i++) free(r->formas[i].p);
    for (int i = 0; i < 5; i++) free(r->huecos[i].g);
    free(r->polvo);
    free(r);
}

/* Dibuja cada dígito con una fuente normal y mira cuánto tapa de cada celda */
static int crearFormas(Reloj *r, const Rejilla *g) {
    const int S = 8;
    const float ancho = g->cols * ANCHO;
    float letra = r->cfg.tamano * g->filas / 0.72f;
    if (letra > ancho * 0.92f / 2.86f) letra = ancho * 0.92f / 2.86f;
    r->altoD = letra * 0.72f;
    r->y0 = g->filas * r->cfg.centroY - r->altoD / 2;
    const int ac = (int)ceilf(letra * 0.66f / ANCHO), af = (int)ceilf(r->altoD) + 2;
    const int w = (int)(ac * ANCHO * S + 0.5f), h = af * S;

    BITMAPINFO b = {0};
    b.bmiHeader.biSize = sizeof b.bmiHeader;
    b.bmiHeader.biWidth = w;
    b.bmiHeader.biHeight = -h;
    b.bmiHeader.biPlanes = 1;
    b.bmiHeader.biBitCount = 32;
    uint32_t *px = NULL;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bm = CreateDIBSection(dc, &b, DIB_RGB_COLORS, (void **)&px, NULL, 0);
    int bien = bm != NULL;
    if (bien) {
        HGDIOBJ viejo = SelectObject(dc, bm);
        HFONT f = CreateFontW(-(int)(letra * S + 0.5f), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                              CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, VARIABLE_PITCH | FF_SWISS, r->cfg.letra);
        HGDIOBJ fv = SelectObject(dc, f);
        SetTextAlign(dc, TA_CENTER | TA_BASELINE);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        for (int d = 0; d < 11 && bien; d++) {
            wchar_t signo = d == 10 ? L':' : (wchar_t)(L'0' + d);
            memset(px, 0, sizeof *px * w * h);
            TextOutW(dc, w / 2, (int)((r->altoD + 1) * S), &signo, 1);
            GdiFlush();
            Punto *p = malloc(sizeof *p * ac * af);
            int n = 0;
            if (!p) { bien = 0; break; }
            for (int fi = 0; fi < af; fi++)
                for (int c = 0; c < ac; c++) {
                    int suma = 0, m = 0;
                    for (int y = fi * S; y < (fi + 1) * S; y += 2)
                        for (int x = (int)(c * ANCHO * S); x < (c + 1) * ANCHO * S && x < w; x++, m++)
                            suma += px[y * w + x] & 255;
                    float v = m ? suma / (m * 255.0f) : 0;
                    if (v > 0.12f) p[n++] = (Punto){(int16_t)c, (int16_t)fi, v};
                }
            r->formas[d] = (Forma){p, n};
        }
        SelectObject(dc, fv);
        SelectObject(dc, viejo);
        DeleteObject(f);
        DeleteObject(bm);
    }
    DeleteDC(dc);

    /* Posición de los cinco huecos */
    const float paso = letra * 0.62f, dos = letra * 0.36f, total = paso * 4 + dos, ajuste = (letra * 0.66f - paso) / 2;
    const float tope = ancho - total - 1, x0 = limitar(ancho * r->cfg.centroX - total / 2, 1, tope > 1 ? tope : 1);
    const float xs[5] = {0, paso, paso * 2 - (paso - dos) / 2, paso * 2 + dos, paso * 3 + dos};
    for (int i = 0; i < 5; i++) {
        r->huecos[i].col = (int)floorf((x0 + xs[i] - ajuste) / ANCHO + 0.5f);
        r->huecos[i].fila = (int)floorf(r->y0 + 0.5f);
        r->huecos[i].signo = -1;
    }
    return bien;
}

/* ------------------------------ Los granos ------------------------------ */

static void transformar(Reloj *r, const Rejilla *g, Hueco *h, int signo, int inicio) {
    const Forma *F = &r->formas[signo];
    int vivos = 0;
    h->signo = signo;
    if (h->n + F->n > h->cabe) {
        int cabe = (h->n + F->n) * 3 / 2 + 16;
        Grano *nuevo = realloc(h->g, sizeof *nuevo * cabe);
        if (!nuevo) return;
        h->g = nuevo;
        h->cabe = cabe;
    }
    /* Delante los vivos, detrás los que ya estaban cayendo */
    for (int i = 0; i < h->n; i++)
        if (h->g[i].e != CAE) { Grano t = h->g[vivos]; h->g[vivos] = h->g[i]; h->g[i] = t; vivos++; }
    /* Si faltan granos, salen de otros; si sobran, caen */
    while (vivos < F->n) {
        Grano n = {0};
        if (!inicio && vivos) { const Grano *o = &h->g[alAzar(vivos)]; n.x = o->x; n.y = o->y; }
        else { n.x = azar(0, g->cols * ANCHO); n.y = azar(-0.3f, 1.1f) * g->filas; }
        n.luz = 1;
        n.v = 1;
        n.l = (uint8_t)alAzar(NL);
        h->g[h->n++] = h->g[vivos];
        h->g[vivos++] = n;
    }
    /* Se barajan para que cada grano vaya a un sitio nuevo */
    for (int i = vivos - 1; i > 0; i--) { int j = alAzar(i + 1); Grano t = h->g[i]; h->g[i] = h->g[j]; h->g[j] = t; }
    for (int i = 0; i < vivos; i++) {
        Grano *a = &h->g[i];
        /* Se deshace como arena: empieza por el lado del que sopla el viento */
        float dentro = limitar((a->x / ANCHO - h->col) / (r->altoD * 0.9f), 0, 1);
        a->t = inicio ? 0 : (r->brisa > 0 ? dentro : 1 - dentro) * 0.7f + azar(0, 0.35f);
        a->e = inicio ? VUELVE : ESPERA;
        a->libre = azar(0.7f, 1.3f);
        a->k = azar(16, 34);
        a->sobra = i >= F->n;
        if (!a->sobra) {
            a->tx = (h->col + F->p[i].c + 0.5f) * ANCHO;
            a->ty = h->fila + F->p[i].f + 0.5f;
            a->v = F->p[i].v;
        }
    }
}

static void poner(Reloj *r, const Rejilla *g, const SYSTEMTIME *s, int inicio) {
    int h = s->wHour, cambia = 0;
    if (!r->cfg.h24) { h %= 12; if (!h) h = 12; }
    const int texto[5] = {h / 10, h % 10, 10, s->wMinute / 10, s->wMinute % 10};
    for (int i = 0; i < 5; i++) {
        if (r->huecos[i].signo == texto[i]) continue;
        if (!cambia) { cambia = 1; r->brisa = azar(0, 1) < 0.5f ? -1.0f : 1.0f; }
        transformar(r, g, &r->huecos[i], texto[i], inicio);
    }
}

/* Devuelve 0 cuando el grano desaparece */
static int mover(const Reloj *r, const Rejilla *c, Grano *g, float dt) {
    if (g->e == QUIETO) return 1;
    g->t -= dt;
    if (g->e == ESPERA) {
        if (g->t > 0) return 1;
        g->e = g->sobra ? CAE : SUELTO;
        g->t = g->libre;
        g->vx = r->brisa * azar(2, 9) * r->cfg.viento;
        g->vy = azar(-7, 3) * r->cfg.viento;
    }
    if (g->e == SUELTO || g->e == CAE) {
        /* Remolinos: el viento cambia de un sitio a otro */
        float a = sinf(g->x * 0.13f + r->reloj * 1.1f) + cosf(g->y * 0.17f - r->reloj * 0.8f);
        g->vx += (r->brisa * 13 + 15 * cosf(a * 2.4f)) * r->cfg.viento * dt;
        g->vy += (15 * sinf(a * 2.4f) * r->cfg.viento + (g->e == CAE ? 14 : 1)) * dt;
        if (g->e == CAE) { g->luz -= dt * 0.55f; if (g->luz <= 0 || g->y > c->filas) return 0; }
        else if (g->t <= 0) g->e = VUELVE;
    } else {
        /* Muelle amortiguado hacia su sitio nuevo */
        float z = 2 * sqrtf(g->k) * 0.82f, dx = g->tx - g->x, dy = g->ty - g->y;
        g->vx += (dx * g->k - g->vx * z) * dt;
        g->vy += (dy * g->k - g->vy * z) * dt;
        if (fabsf(dx) < 0.25f && fabsf(dy) < 0.35f && g->vx * g->vx + g->vy * g->vy < 2.25f) {
            g->x = g->tx; g->y = g->ty; g->vx = g->vy = 0;
            g->e = QUIETO;
        }
    }
    g->x += g->vx * dt;
    g->y += g->vy * dt;
    return 1;
}

/* -------------------------------- Dibujo -------------------------------- */

static void pon(Rejilla *g, float x, float y, int que) {
    int c = (int)floorf(x / ANCHO), f = (int)floorf(y);
    if (c >= 0 && c < g->cols && f >= 0 && f < g->filas) g->celdas[f * g->cols + c] = (int16_t)que;
}

static void escribirFecha(Reloj *r, const SYSTEMTIME *s) {
    wchar_t dia[48] = L"", mes[48] = L"";
    const wchar_t *loc = IsValidLocaleName(r->cfg.idioma) ? r->cfg.idioma : LOCALE_NAME_USER_DEFAULT;
    GetDateFormatEx(loc, 0, s, L"dddd", dia, 48, NULL);
    if (!GetDateFormatEx(loc, DATE_MONTHDAY, s, NULL, mes, 48, NULL)) GetDateFormatEx(loc, 0, s, L"d MMMM", mes, 48, NULL);
    swprintf(r->texto, 96, L"%ls, %ls", dia, mes);
    CharUpperW(r->texto);
}

static void dibujarSegundos(Reloj *r, Rejilla *g, int f, int medio, int seg, float dt) {
    int paso = (int)((r->cfg.anchoTexto ? r->cfg.anchoTexto : g->cols * 0.6f) / 60);
    paso = paso < 1 ? 1 : paso > 3 ? 3 : paso;
    const int x = medio - (int)(paso * 59 / 2.0f + 0.5f);
    if (f < 0 || f >= g->filas) return;
    for (int i = 0; i < 60; i++) {
        int c = x + i * paso;
        if (c >= 0 && c < g->cols) g->celdas[f * g->cols + c] = r->gMarca[i < seg ? 1 : i == seg ? 2 : 0];
    }
    /* Cada segundo salta una chispa de su marca */
    if ((r->chispa += dt) < 0.45f)
        pon(g, (x + seg * paso + 0.5f) * ANCHO, f - 0.5f - r->chispa * 7, r->gVuelo[r->chispa < 0.2f ? 3 : 0][NC - 1 - (int)(r->chispa * 28)]);
}

void *relojCrear(const Rejilla *g, const CfgReloj *cfg) {
    static const wchar_t ABC[] = L"ABCDEFGHIJKLMNOPQRSTUVWXYZ"
        L"\u00C1\u00C0\u00C2\u00C4\u00C3\u00C7\u00C9\u00C8\u00CA\u00CB\u00CD\u00CC\u00CE\u00CF\u00D1"
        L"\u00D3\u00D2\u00D4\u00D6\u00D5\u00DA\u00D9\u00DB\u00DC\u00B7" L"0123456789.,'-";
    Reloj *r = calloc(1, sizeof *r);
    SYSTEMTIME s;
    if (!r) return NULL;
    r->cfg = *cfg;
    for (int n = 0; n < NC; n++) {
        int c = degradado(r->cfg.color, 4, (float)n / (NC - 1));
        for (int i = 0; i < NL; i++) {
            r->gLleno[i][n] = (int16_t)glifo((wchar_t)LLENO[i], c);
            r->gBorde[i][n] = (int16_t)glifo((wchar_t)BORDE[i], c);
        }
        for (int i = 0; i < NV; i++) r->gVuelo[i][n] = (int16_t)glifo((wchar_t)VUELO[i], c);
    }
    const int apagado = degradado(r->cfg.color, 4, 4.0f / (NC - 1)), medio = degradado(r->cfg.color, 4, 13.0f / (NC - 1));
    r->gMarca[0] = (int16_t)glifo(L'.', apagado);
    r->gMarca[1] = (int16_t)glifo(L'|', medio);
    r->gMarca[2] = (int16_t)glifo(L'|', r->cfg.color[3]);
    for (const wchar_t *l = ABC; *l; l++) {
        r->abecedario[r->nTexto] = *l;
        r->gTexto[r->nTexto++] = (int16_t)glifo(*l, medio);
    }

    r->nPolvo = (int)(g->cols * g->filas / 420.0f + 0.5f);
    r->polvo = malloc(sizeof(Mota) * (r->nPolvo + 1));
    if (!r->polvo || !crearFormas(r, g)) { relojSoltar(r); return NULL; }
    for (int i = 0; i < r->nPolvo; i++)
        r->polvo[i] = (Mota){azar(0, g->cols * ANCHO), azar(0, (float)g->filas), azar(0.3f, 1.2f), azar(0, VUELTA)};
    r->brisa = 1;
    r->ultimoSegundo = -1;
    r->chispa = 9;
    GetLocalTime(&s);
    poner(r, g, &s, 1);
    return r;
}

void relojAvanzar(void *e, Rejilla *g, float dt) {
    Reloj *r = e;
    SYSTEMTIME s;
    if (dt > 0.1f) dt = 0.1f;           /* evita saltos tras una pausa */
    r->reloj += dt;
    GetLocalTime(&s);
    const int seg = s.wSecond > 59 ? 59 : s.wSecond;
    if (seg != r->ultimoSegundo) {
        r->ultimoSegundo = seg;
        poner(r, g, &s, 0);
        r->chispa = 0;
        if (r->cfg.fecha) escribirFecha(r, &s);
    }

    const float ancho = g->cols * ANCHO;
    for (int i = 0; i < r->nPolvo; i++) {
        Mota *p = &r->polvo[i];
        p->x += p->v * dt * r->brisa;
        if (p->x < 0) p->x += ancho; else if (p->x > ancho) p->x -= ancho;
        pon(g, p->x, p->y + sinf(r->reloj * 0.3f + p->f) * 1.5f, r->gVuelo[0][2]);
    }

    /* De vez en cuando se desprende algún grano */
    if (azar(0, 1) < r->cfg.sueltos * dt) {
        Hueco *h = &r->huecos[alAzar(5)];
        Grano *a = h->n ? &h->g[alAzar(h->n)] : NULL;
        if (a && a->e == QUIETO) { a->e = SUELTO; a->t = azar(0.3f, 0.8f); a->vx = r->brisa * azar(1, 6); a->vy = azar(-4, 0); }
    }

    const float barrido = (fmodf(r->reloj * 0.11f, 1.5f) - 0.25f) * ancho;
    for (int i = 0; i < 5; i++) {
        Hueco *h = &r->huecos[i];
        const float late = h->signo == 10 && seg % 2 ? 0.55f : 1;
        int n = 0;
        for (int j = 0; j < h->n; j++) {
            Grano *a = &h->g[j];
            /* Dos pasadas por fotograma: los muelles van más finos */
            if (!mover(r, g, a, dt / 2) || !mover(r, g, a, dt / 2)) continue;
            if (n != j) h->g[n] = *a;
            a = &h->g[n++];
            if (a->e == QUIETO || a->e == ESPERA) {
                /* Más luz arriba, y un reflejo que cruza los números */
                float alto = limitar((a->y - r->y0) / r->altoD, 0, 1), b = (a->x + a->y * 0.5f - barrido) / 5;
                int c = (int)limitar((0.86f - 0.42f * alto + (b * b < 20 ? 0.3f * expf(-b * b) : 0)) * late * NC, 0, NC - 1);
                if (azar(0, 1) < dt * 0.12f) a->l = (uint8_t)alAzar(NL);
                int q = (int)(a->v / 0.85f * NL);
                pon(g, a->x, a->y, a->v > 0.85f ? r->gLleno[a->l][c] : r->gBorde[q < NL ? q : NL - 1][c]);
            } else {
                float v = sqrtf(a->vx * a->vx + a->vy * a->vy);
                int c = (int)limitar((0.5f + v * 0.012f) * (a->luz > 0.2f ? a->luz : 0.2f) * NC, 0, NC - 1);
                pon(g, a->x, a->y, r->gVuelo[(int)limitar(4.6f - v * 0.09f, 0, NV - 1)][c]);
            }
        }
        h->n = n;
    }

    const int sf = r->cfg.sepFecha ? r->cfg.sepFecha : 5;
    const int base = (int)floorf(r->y0 + r->altoD + (r->cfg.sepSegundos > 0 ? r->cfg.sepSegundos : g->filas * 0.075f) + 0.5f), medio = (int)(g->cols * r->cfg.centroX + 0.5f);
    if (r->cfg.segundos) dibujarSegundos(r, g, base, medio, seg, dt);
    if (r->cfg.fecha && base + sf >= 0 && base + sf < g->filas) {
        const int n = (int)wcslen(r->texto), paso = r->cfg.anchoTexto && n * 2 > r->cfg.anchoTexto ? 1 : 2;
        int c = medio - n * paso / 2 + (paso == 2);         /* letras espaciadas, si caben */
        for (const wchar_t *l = r->texto; *l; l++, c += paso) {
            if (c < 0 || c >= g->cols) continue;
            for (int i = 0; i < r->nTexto; i++)
                if (r->abecedario[i] == *l) { g->celdas[(base + sf) * g->cols + c] = r->gTexto[i]; break; }
        }
    }
}

static void *crear(const Rejilla *g) { return relojCrear(g, &cfgReloj); }
static void avanzar(void *e, Rejilla *g, float dt, double t) { (void)t; relojAvanzar(e, g, dt); }

const Fondo RELOJ = {"reloj", L"Reloj", AJUSTES, &cfgReloj.fps, &cfgReloj.filas, &cfgReloj.fondo, NULL, crear, avanzar, relojSoltar};
