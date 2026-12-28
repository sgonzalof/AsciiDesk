/* Spinning 3D donut with light and shadow */
#include "core.h"

static struct {
    float fps, size, centerX, centerY, rows, spinX, spinZ;
    char letters[MAX_TEXT + 1];
    int background, color[3];
} cfg;

static const Setting SETTINGS[] = {
    {"fps", 'f', &cfg.fps, "24", 1, 60},
    {"size", 'f', &cfg.size, "0.40", 0.05f, 2},
    {"centerX", 'f', &cfg.centerX, "0.5", -0.5f, 1.5f},
    {"centerY", 'f', &cfg.centerY, "0.5", -0.5f, 1.5f},
    {"rows", 'f', &cfg.rows, "76", 10, 200},
    {"spinX", 'f', &cfg.spinX, "0.55", -10, 10},
    {"spinZ", 'f', &cfg.spinZ, "0.28", -10, 10},
    {"characters", 'l', cfg.letters, ".,-~:;=!*#$@", 0, 0},
    {"background", 'c', &cfg.background, "#0b0d12", 0, 0},
    {"colorShadow", 'c', &cfg.color[0], "#3a2c4a", 0, 0},
    {"colorMid", 'c', &cfg.color[1], "#c4585c", 0, 0},
    {"colorLight", 'c', &cfg.color[2], "#ffce8c", 0, 0},
    {0}
};

typedef struct {
    float K, *z, *tube, *ring;
    int nTube, nRing, N;
    float *px, *py, *inv;               /* one turn of the ring */
    int16_t glyphs[MAX_TEXT];
} Donut;

static float side(const Grid *r) { return (float)(r->W < r->H ? r->W : r->H); }

/* Box it can ever cover, clipped to the screen */
static void region(Grid *r) {
    float radius = cfg.size * side(r) + r->ch, ox = r->W * cfg.centerX, oy = r->H * cfg.centerY;
    int c1 = (int)clampf(ceilf((ox + radius) / r->cw), 0, (float)r->cols), f1 = (int)clampf(ceilf((oy + radius) / r->ch), 0, (float)r->rows);
    r->c0 = (int)clampf(floorf((ox - radius) / r->cw), 0, (float)r->cols);
    r->f0 = (int)clampf(floorf((oy - radius) / r->ch), 0, (float)r->rows);
    r->cols = c1 > r->c0 ? c1 - r->c0 : 1;
    r->rows = f1 > r->f0 ? f1 - r->f0 : 1;
}

/* Cosines and sines: computed once, not on every frame. Two turns, so that any arc is in one piece */
static float *circleTable(float step, int *n) {
    *n = (int)ceilf(FULL_TURN / step);
    float *t = malloc(sizeof(float) * 4 * *n);
    if (t) for (int i = 0; i < *n * 2; i++) {
        t[i * 2] = cosf(FULL_TURN * (i % *n) / *n);
        t[i * 2 + 1] = sinf(FULL_TURN * (i % *n) / *n);
    }
    return t;
}

static void destroy(void *e) {
    Donut *d = e;
    if (!d) return;
    free(d->z); free(d->tube); free(d->ring); free(d->px); free(d);
}

static void *create(const Grid *r) {
    Donut *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    d->N = (int)strlen(cfg.letters);
    for (int i = 0; i < d->N; i++)
        d->glyphs[i] = (int16_t)glyph((wchar_t)cfg.letters[i], gradient(cfg.color, 3, d->N > 1 ? (float)i / (d->N - 1) : 1));
    d->K = cfg.size * side(r) * sqrtf(5 * 5 - 3 * 3) / 3;  /* so that its widest point measures "size" */
    float nearScale = d->K / 2;                            /* pixels per unit, in the worst case */
    d->tube = circleTable(r->cw * 0.9f / nearScale, &d->nTube);
    d->ring = circleTable(r->cw * 0.9f / (nearScale * 3), &d->nRing);
    d->z = malloc(sizeof(float) * r->cols * r->rows);
    d->px = malloc(sizeof(float) * 3 * d->nRing);
    if (!d->tube || !d->ring || !d->z || !d->px) { destroy(d); return NULL; }
    d->py = d->px + d->nRing;
    d->inv = d->py + d->nRing;
    return d;
}

static void advance(void *e, Grid *r, float dt, double t) {
    Donut *d = e;
    (void)dt;
    const float A = (float)fmod(1 + t * cfg.spinX, FULL_TURN), B = (float)fmod(t * cfg.spinZ, FULL_TURN);
    const float cA = cosf(A), sA = sinf(A), cB = cosf(B), sB = sinf(B);
    const float icw = 1.0f / r->cw, ich = 1.0f / r->ch, K = d->K;
    const float ox = r->W * cfg.centerX - (float)r->c0 * r->cw, oy = r->H * cfg.centerY - (float)r->f0 * r->ch;
    const int N = d->N, cols = r->cols, rows = r->rows;
    memset(d->z, 0, sizeof(float) * cols * rows);

    for (int j = 0; j < d->nTube; j++) {
        const float ct = d->tube[j * 2], st = d->tube[j * 2 + 1], cx = 2 + ct;
        /* Only the arc that faces the camera: the rest is always behind it. The margin keeps the points on the edge */
        float turn = 5 * ct * cA;
        if (fabsf(turn) < 0.001f) turn = 0.001f;
        const float edge = asinf(clampf(-(2 * ct + 5 * st * sA) / turn, -1, 1)) / FULL_TURN;
        const float *arc = d->ring + 2 * (int)((turn > 0 ? 0.5f - edge : 1 + edge) * d->nRing);
        int n = (int)((0.5f + (turn > 0 ? 2 : -2) * edge) * d->nRing) + 2;
        if (n > d->nRing) n = d->nRing;
        /* Apart from the rest so that the compiler can work out several points at once */
        for (int i = 0; i < n; i++) {
            const float cp = arc[i * 2], sp = arc[i * 2 + 1];
            /* Point on the torus: rotated around X (A), then around Z (B) */
            const float x0 = cx * cp, z0 = cx * sp;
            const float y1 = st * cA - z0 * sA, z1 = st * sA + z0 * cA;
            const float inv = 1 / (5 + z1);
            d->px[i] = (ox + K * inv * (x0 * cB - y1 * sB)) * icw;
            d->py[i] = (oy - K * inv * (x0 * sB + y1 * cB)) * ich;
            d->inv[i] = inv;
        }
        for (int i = 0; i < n; i++) {
            const float cp = arc[i * 2], sp = arc[i * 2 + 1], px = d->px[i], py = d->py[i], inv = d->inv[i];
            if (px < 0 || py < 0) continue;
            const int c = (int)px, f = (int)py;
            if (c >= cols || f >= rows) continue;
            const size_t p = (size_t)f * cols + c;
            if (inv <= d->z[p]) continue;
            d->z[p] = inv;
            /* Normal with the same rotations; light from above and from the camera */
            const float nz0 = ct * sp;
            const float n1 = st * cA - nz0 * sA, nz = st * sA + nz0 * cA, ny = ct * cp * sB + n1 * cB;
            const float L = (ny - nz) * 0.70710678f;
            const int l = L > 0 ? (int)(L * N) : 0;
            r->cells[p] = d->glyphs[l < N ? l : N - 1];
        }
    }
}

const Wallpaper DONUT = {"donut", L"Donut", SETTINGS, &cfg.fps, &cfg.rows, &cfg.background, region, create, advance, destroy};
