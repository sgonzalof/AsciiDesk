/* Donut 3D giratorio con luces y sombras */
#include "nucleo.h"

static struct {
    float fps, tamano, centroX, centroY, filas, giroX, giroZ;
    char letras[MAX_LETRAS + 1];
    int fondo, color[3];
} cfg;

static const Ajuste AJUSTES[] = {
    {"fps", 'f', &cfg.fps, "24", 1, 60},
    {"tamano", 'f', &cfg.tamano, "0.40", 0.05f, 2},
    {"centroX", 'f', &cfg.centroX, "0.5", -0.5f, 1.5f},
    {"centroY", 'f', &cfg.centroY, "0.5", -0.5f, 1.5f},
    {"filas", 'f', &cfg.filas, "76", 10, 200},
    {"giroX", 'f', &cfg.giroX, "0.55", -10, 10},
    {"giroZ", 'f', &cfg.giroZ, "0.28", -10, 10},
    {"caracteres", 'l', cfg.letras, ".,-~:;=!*#$@", 0, 0},
    {"fondo", 'c', &cfg.fondo, "#0b0d12", 0, 0},
    {"colorSombra", 'c', &cfg.color[0], "#3a2c4a", 0, 0},
    {"colorMedio", 'c', &cfg.color[1], "#c4585c", 0, 0},
    {"colorLuz", 'c', &cfg.color[2], "#ffce8c", 0, 0},
    {0}
};

typedef struct {
    float K, *z, *tubo, *anillo;
    int nTubo, nAnillo, N;
    int16_t glifos[MAX_LETRAS];
} Donut;

static float lado(const Rejilla *r) { return (float)(r->W < r->H ? r->W : r->H); }

/* Recuadro que puede llegar a ocupar, recortado a la pantalla */
static void region(Rejilla *r) {
    float ra = cfg.tamano * lado(r) + r->ch, ox = r->W * cfg.centroX, oy = r->H * cfg.centroY;
    int c1 = (int)limitar(ceilf((ox + ra) / r->cw), 0, (float)r->cols), f1 = (int)limitar(ceilf((oy + ra) / r->ch), 0, (float)r->filas);
    r->c0 = (int)limitar(floorf((ox - ra) / r->cw), 0, (float)r->cols);
    r->f0 = (int)limitar(floorf((oy - ra) / r->ch), 0, (float)r->filas);
    r->cols = c1 > r->c0 ? c1 - r->c0 : 1;
    r->filas = f1 > r->f0 ? f1 - r->f0 : 1;
}

/* Cosenos y senos: se calculan una vez, no en cada fotograma */
static float *tabla(float paso, int *n) {
    *n = (int)ceilf(VUELTA / paso);
    float *t = malloc(sizeof(float) * 2 * *n);
    if (t) for (int i = 0; i < *n; i++) {
        t[i * 2] = cosf(VUELTA * i / *n);
        t[i * 2 + 1] = sinf(VUELTA * i / *n);
    }
    return t;
}

static void soltar(void *e) {
    Donut *d = e;
    if (!d) return;
    free(d->z); free(d->tubo); free(d->anillo); free(d);
}

static void *crear(const Rejilla *r) {
    Donut *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    d->N = (int)strlen(cfg.letras);
    for (int i = 0; i < d->N; i++)
        d->glifos[i] = (int16_t)glifo((wchar_t)cfg.letras[i], degradado(cfg.color, 3, d->N > 1 ? (float)i / (d->N - 1) : 1));
    d->K = cfg.tamano * lado(r) * sqrtf(5 * 5 - 3 * 3) / 3;  /* para que en su punto más ancho mida "tamano" */
    float cerca = d->K / 2;                                   /* píxeles por unidad, en el peor caso */
    d->tubo = tabla(r->cw * 0.9f / cerca, &d->nTubo);
    d->anillo = tabla(r->cw * 0.9f / (cerca * 3), &d->nAnillo);
    d->z = malloc(sizeof(float) * r->cols * r->filas);
    if (!d->tubo || !d->anillo || !d->z) { soltar(d); return NULL; }
    return d;
}

static void avanzar(void *e, Rejilla *r, float dt, double t) {
    Donut *d = e;
    (void)dt;
    const float A = (float)fmod(1 + t * cfg.giroX, VUELTA), B = (float)fmod(t * cfg.giroZ, VUELTA);
    const float cA = cosf(A), sA = sinf(A), cB = cosf(B), sB = sinf(B);
    const float icw = 1.0f / r->cw, ich = 1.0f / r->ch, K = d->K;
    const float ox = r->W * cfg.centroX - (float)r->c0 * r->cw, oy = r->H * cfg.centroY - (float)r->f0 * r->ch;
    const int N = d->N, cols = r->cols, filas = r->filas;
    memset(d->z, 0, sizeof(float) * cols * filas);

    for (int j = 0; j < d->nTubo; j++) {
        const float ct = d->tubo[j * 2], st = d->tubo[j * 2 + 1], cx = 2 + ct;
        for (int i = 0; i < d->nAnillo; i++) {
            const float cp = d->anillo[i * 2], sp = d->anillo[i * 2 + 1];
            /* Punto del toro: giro sobre X (A) y después sobre Z (B) */
            const float x0 = cx * cp, z0 = cx * sp;
            const float y1 = st * cA - z0 * sA, z1 = st * sA + z0 * cA;
            const float inv = 1 / (5 + z1);
            const float px = (ox + K * inv * (x0 * cB - y1 * sB)) * icw;
            const float py = (oy - K * inv * (x0 * sB + y1 * cB)) * ich;
            if (px < 0 || py < 0) continue;
            const int c = (int)px, f = (int)py;
            if (c >= cols || f >= filas) continue;
            const size_t p = (size_t)f * cols + c;
            if (inv <= d->z[p]) continue;
            d->z[p] = inv;
            /* Normal con los mismos giros; luz desde arriba y desde la cámara */
            const float nz0 = ct * sp;
            const float n1 = st * cA - nz0 * sA, nz = st * sA + nz0 * cA, ny = ct * cp * sB + n1 * cB;
            const float L = (ny - nz) * 0.70710678f;
            const int l = L > 0 ? (int)(L * N) : 0;
            r->celdas[p] = d->glifos[l < N ? l : N - 1];
        }
    }
}

const Fondo DONUT = {"donut", L"Donut", AJUSTES, &cfg.fps, &cfg.filas, &cfg.fondo, region, crear, avanzar, soltar};
